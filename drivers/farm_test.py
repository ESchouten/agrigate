"""For the tests of the drivers for a farm's sources (drivers/<name>/tests): the Python API on a freshly
built library, a farm's server on this computer that answers what a test gives it, and a source
whose clock and bytes are the test's own (Bench). Every answer of the API that a test sees is held
against its description (api/check.py)."""
import ctypes, json, os, sys, tempfile, threading, time, urllib.parse
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "python"), str(ROOT / "api")]

from agrigate.build_core import LIBNAME, build
if not os.environ.get("AGRIGATE_CORE_LIB"):
    os.environ["AGRIGATE_CORE_LIB"] = str(build(Path(tempfile.mkdtemp()) / LIBNAME))

from agrigate import Farm, FarmError, drivers  # noqa: F401 (for the tests)
from agrigate import farm as _farm
from agrigate import links as _links
from agrigate.core import lib, taken
from check import check


def _checked(ask):
    def ask_and_check(self, method, path, body=""):
        status, answer = ask(self, method, path, body)
        if status != 503:   # closed meanwhile
            check(method, path, status, json.loads(answer))
        return status, answer
    return ask_and_check


for _api in (_farm.Farm, _farm.Elsewhere):
    _api.ask = _checked(_api.ask)


def _here(request):
    """Nothing leaves this computer: a test never asks somebody's real server, also not by a mistake in it."""
    def request_here(task):
        host = urllib.parse.urlsplit(task["url"]).hostname
        return request(task) if host in ("127.0.0.1", "localhost") else (0, f"a test does not ask {host}".encode())
    return request_here


_links.request = _here(_links.request)


class Bench:
    """A farm whose sources are driven by hand (core/agrigate.h, the host's side): what there is to do
    and what comes in, at the moment the test says (ms). A call without `source` is about the first."""

    def __init__(self, *sources, **settings):
        error = ctypes.c_void_p()
        self.farm = lib().agrigate_open(json.dumps({"sources": sources, **settings}).encode(), ctypes.byref(error))
        assert self.farm, taken(error.value)

    def tasks(self, t, source=0):
        """Everything there is to do at t."""
        all_ = []
        while (task := taken(lib().agrigate_next(self.farm, source, t, 0))) and all_[-1:] != [{"do": "end"}]:
            all_.append(json.loads(task))
        return all_

    def sent(self, t, source=0):
        """What it says on its line at t, as bytes."""
        return [task["text"].encode() if "text" in task else bytes.fromhex(task["hex"]) for task in self.tasks(t, source) if task["do"] == "send"]

    def answer(self, t, status, body, source=0, id=0):
        body = body if isinstance(body, bytes) else json.dumps(body).encode()
        lib().agrigate_answer(self.farm, source, t, id, status, body, len(body))

    def opened(self, t, source=0):
        """Its line, open."""
        assert [task["do"] for task in self.tasks(t, source)] == ["open"]
        lib().agrigate_opened(self.farm, source, t)
        return self

    def received(self, t, data, source=0):
        lib().agrigate_received(self.farm, source, t, data, len(data))

    def closed(self, t, why, source=0):
        lib().agrigate_closed(self.farm, source, t, why.encode())

    def stop(self):
        lib().agrigate_stop(self.farm)

    def get(self, path, t=None, method="GET"):
        """The API's answer; at t when it is given."""
        if t is not None:
            self.tasks(t)
        status = ctypes.c_int32()
        answer = json.loads(taken(lib().agrigate_call(self.farm, method.encode(), path.encode(), b"", ctypes.byref(status))))
        check(method, path, status.value, answer)
        assert status.value == 200, answer
        return answer

    def source(self, t=None):
        return self.get("/api/sources", t)["sources"][0]

    def machines(self, t=None):
        return self.get("/api/machines", t)["machines"]

    def events(self):
        """What happened, as (kind, machine's id, the animal's number or responder, ms)."""
        return [(e["kind"], e["machine"]["id"], e["animal"] and (e["animal"]["number"] or e["animal"]["responder"]), ms(e["time"]))
                for e in self.get("/api/events")["events"]]


def ms(time_):
    """A time of the API in ms."""
    return time_ and round(datetime.fromisoformat(time_.replace("Z", "+00:00")).timestamp() * 1000)


def until(what, seconds=10):
    end = time.time() + seconds
    while not (is_ := what()):
        assert time.time() < end, "waited too long"
        time.sleep(0.02)
    return is_


class FakeFarm:
    """routes: {"GET /path?query": answer}; a key ending in "*" answers every request that starts
    with the rest (for a query with the time in it). An answer is given as JSON; (status, text) is given
    as it is; a function gets the request's JSON (or XML, as text) and returns one of those. Every path but
    `login` wants the login the server last handed out (`token`), else 401. With `key` (a server
    that takes a licence key instead, as T4C does) every path wants the header "licensekey" with
    that key, written exactly so: a real T4C fails on "Licensekey". streams: {"GET /path": function},
    for a WebSocket: it gets the request's handler and keeps the connection until it returns."""

    def __init__(self, login: str, routes: dict = None, key: str = None):
        self.login, self.routes, self.token, self.asked, self.key = login, routes or {}, "login-1", [], key
        self.streams = {}
        farm = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                key = f"{self.command} {self.path}"
                body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
                farm.asked.append((key, dict(self.headers)))
                if farm.key is not None:
                    taken = any(k == "licensekey" and v == farm.key for k, v in self.headers.items())
                    answer = farm.route(key) if taken else (500, '{"Data":null,"ServerEror":{"Code":500,"Message":"Object reference not set to an instance of an object."}}')
                elif key != farm.login and self.headers.get("Authorization") != "Bearer " + farm.token:
                    answer = (401, "")
                elif key in farm.streams:
                    self.close_connection = True
                    return farm.streams[key](self)
                else:
                    answer = farm.route(key)
                if callable(answer):
                    answer = answer(body.decode() if "xml" in self.headers["Content-Type"] else json.loads(body))
                status, text = answer if isinstance(answer, tuple) else (200, json.dumps(answer))
                self.send_response(status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(text.encode())))
                self.end_headers()
                self.wfile.write(text.encode())

            do_POST = do_GET

            def log_message(self, *a):
                pass

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.address = "127.0.0.1:%d" % self.server.server_port
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def route(self, key: str):
        if key in self.routes:
            return self.routes[key]
        return next((a for k, a in self.routes.items() if k.endswith("*") and key.startswith(k[:-1])), (404, ""))

    def count(self, key: str) -> int:
        return sum(1 for k, _ in self.asked if k == key)


def closed_address() -> str:
    """An address nothing listens on."""
    server = ThreadingHTTPServer(("127.0.0.1", 0), BaseHTTPRequestHandler)
    server.server_close()
    return "127.0.0.1:%d" % server.server_port


def run(tests: dict) -> None:
    """All of them, or those that the command line names a part of."""
    for name, fn in list(tests.items()):
        if name.startswith("test_") and (not sys.argv[1:] or any(part in name for part in sys.argv[1:])):
            fn(); print("ok", name)
