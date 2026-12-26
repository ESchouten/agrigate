"""The machines and animals of a farm, whatever make they are and however they are reached:

    from agrigate import Farm

    with Farm([{"driver": "t4c", "address": "10.4.1.1", "password": "<the farm's licence key>"},
               {"driver": "astronaut", "address": "10.4.1.101", "name": "Robot 1"}]) as farm:
        for machine in farm.machines():
            print(machine["name"], machine["state"], machine["animal"])
        print(farm.animal("15")["reproduction"])
        for event in farm.follow():        # as it happens: an animal identified, a visit, an alarm
            print(event["kind"], event["machine"]["name"], event["animal"])

    with Farm([{"driver": "discovery", "password": "<the robot's PIN>", "name": "Barn robot"}]) as farm:
        farm.start("Barn robot", "A")

    farm = Farm.at("http://192.168.1.5:8099", token="...")   # the same, of an Agrigate elsewhere on the network

api/openapi.yaml describes everything it gives, field by field. What a source says, when it is read
and what is wrong when it does not answer is all decided in the core (core/, C++), the same code
as in the apps; this module only gives it a program's hands (links.py).
"""
from __future__ import annotations

import ctypes
import json
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from collections.abc import Iterator

from . import links
from .core import lib, taken

WAIT = 30   # seconds a call waits for news before it asks again (the API: at most 60)


class FarmError(Exception):
    """The API refused, or could not be reached. error: its word for it ("notFound", "unauthorized",
    "unreachable", ...); status: the HTTP status, 0 for no answer."""

    def __init__(self, status: int, error: str, message: str):
        super().__init__(message or error)
        self.status, self.error = status, error


class Api:
    """What a program asks of a farm, here or elsewhere."""

    def ask(self, method: str, path: str, body: str = "") -> tuple[int, str]:
        """One call of the API: its HTTP status and its JSON."""
        raise NotImplementedError

    def call(self, method: str, path: str, body: dict | None = None) -> dict:
        """One call of the API, by its path; FarmError when it refuses."""
        status, answer = self.ask(method, path, json.dumps(body) if body else "")
        try:
            said = json.loads(answer)
        except ValueError:
            raise FarmError(status, "unexpected", "not an answer of Agrigate") from None
        if status >= 400:
            raise FarmError(status, said.get("error", ""), said.get("message", ""))
        return said

    def machines(self) -> list[dict]:
        return self.call("GET", "/api/machines")["machines"]

    def machine(self, key: str) -> dict:
        """One machine, by its id, or its name when no other has that."""
        return self.call("GET", "/api/machines/" + urllib.parse.quote(key, safe=""))

    # what a machine that drives can be told; each is done when the call returns, and gives the machine as it is then

    def command(self, machine: str, what: str, body: dict | None = None) -> dict:
        """What the machine `can` do (api/openapi.yaml), by its path: "refresh", "routes/A/start", ..."""
        return self.call("POST", f"/api/machines/{urllib.parse.quote(machine, safe='')}/{what}", body).get("machine")

    def start(self, machine: str, route: str, check: bool = False) -> dict:
        """Starts a route ("A"); check: everything but that, and the machine is put back."""
        return self.command(machine, f"routes/{route}/" + ("check" if check else "start"))

    def stop(self, machine: str) -> dict:
        """A safety stop of the route that runs. The machine may then ask whether to finish it ("asks")."""
        return self.command(machine, "stop")

    def answer(self, machine: str, finish: bool) -> dict:
        """The user's answer to that: True drives on, False ends the route."""
        return self.command(machine, "answer/" + ("yes" if finish else "no"))

    def schedule(self, machine: str, on: bool) -> dict:
        """Whether it runs its routes by itself, on its own times."""
        return self.command(machine, "schedule/" + ("on" if on else "off"))

    def name_route(self, machine: str, route: str, name: str) -> dict:
        """What the farm calls a route, for everyone who asks here from then on; "": it has no name."""
        return self.command(machine, f"routes/{route}/name", {"name": name})

    def panel(self, machine: str, tag: str = "", wait: int = 0) -> dict:
        """The machine's own panel, after command(machine, "panel/open"): its display ("screen") and the "keys"
        that command(machine, "panel/<key>") presses. It stays open for as long as this is asked again, or
        until "panel/close". With the last one's tag: when it shows something else, or after `wait` seconds."""
        return self.call("GET", f"/api/machines/{urllib.parse.quote(machine, safe='')}/panel?tag={tag}&wait={wait}")

    def animals(self) -> list[dict]:
        return self.call("GET", "/api/animals")["animals"]

    def animal(self, key: str) -> dict:
        """One animal, by her number, responder or life number."""
        return self.call("GET", "/api/animals/" + urllib.parse.quote(key, safe=""))

    def sources(self) -> list[dict]:
        """Where the farm's knowledge comes from, and what is wrong with it ("error", "message")."""
        return self.call("GET", "/api/sources")["sources"]

    def log(self, source: str, after: int = 0, wait: int = 0) -> dict:
        """What became of a source, oldest first: {"entries": those after entry `after`, "last": the last one's number}."""
        return self.call("GET", f"/api/sources/{urllib.parse.quote(source, safe='')}/log?after={after}&wait={wait}")

    def refresh(self) -> list[dict]:
        """Has everything read again now, and waits until it is: the sources."""
        return self.call("POST", f"/api/refresh?wait={WAIT}")["sources"]

    def events(self, after: int = 0, wait: int = 0) -> dict:
        """{"events": those after event `after`, "last": the last one's number}. wait: seconds, until there is one."""
        return self.call("GET", f"/api/events?after={after}&wait={wait}")

    def follow(self, after: int | None = None) -> Iterator[dict]:
        """Every event as it happens, from now or after event `after`, until the farm is closed. An
        Agrigate elsewhere that is away for a moment is asked again."""
        last = self.call("GET", "/api")["lastEvent"] if after is None else after
        while not self.closed:
            try:
                news = self.events(last, WAIT)
            except FarmError as e:
                if self.closed:
                    return
                if e.status:
                    raise
                time.sleep(5)
                continue
            yield from news["events"]
            last = news["last"]

    closed = False

    def close(self) -> None:
        self.closed = True

    def __enter__(self):
        return self

    def __exit__(self, *exc) -> None:
        self.close()


class Farm(Api):
    """A farm read by this program. sources: [{"driver", "address", "user", "password", "name", "read", "farm"}],
    as in the settings core/agrigate.h describes; drivers() lists the drivers. same: {"robot-1": "t4c.101"},
    the machines that two of them know, also as there. refresh: seconds between reads of what a source
    does not tell by itself. recording: a list that gets every answer, logins and
    passwords left out (to see what a real server says).

    `with Farm(...) as farm:` waits until every source was read, or failed (sources() says which).
    Farm(...) by itself does not: it is read meanwhile, until close()."""

    def __init__(self, sources: list[dict], name: str = "", version: str = "", refresh: int = 300, recording: list | None = None,
                 same: dict[str, str] | None = None):
        names = [f"{s['driver']} {s.get('address') or s.get('user') or ''}".strip() for s in sources]
        of = [s["driver"] for s in sources]   # crv/herd.json, and crv/herd-2.json of a second one
        files = [f"{d}/herd{f'-{n}' if (n := of[:i + 1].count(d)) > 1 else ''}.json" for i, d in enumerate(of)]
        sources = [{"memory": (kept := links.kept(n)).get("memory"), "login": kept.get("login"), "stored": links.stored(f), **s} for n, f, s in zip(names, files, sources)]
        settings = {"name": name, "version": version, "refreshSeconds": refresh, "sources": sources, "same": same or {}}
        error = ctypes.c_void_p()
        self._core = lib().agrigate_open(json.dumps(settings).encode(), ctypes.byref(error))
        if not self._core:
            raise ValueError(taken(error.value))
        self._calls, self._quiet = 0, threading.Condition()   # those in the core now
        self._carriers = [links.Carrier(self._tell(i), n, recording, f) for i, (n, f) in enumerate(zip(names, files))]

    @staticmethod
    def at(url: str, token: str = "") -> Api:
        """A farm that is read elsewhere, by the app on a computer say, at `url` (http://host:port)."""
        return Elsewhere(url, token)

    def _tell(self, source: int):
        """How a source's carrier speaks to the core: tell("received", data, size)."""
        def tell(what: str, *args):
            return self._in_core(getattr(lib(), "agrigate_" + what), source, int(time.time() * 1000), *args)
        return tell

    def _in_core(self, function, *args):
        """A call into the core, None once it is closed."""
        with self._quiet:
            if not self._core:
                return None
            self._calls += 1
        try:
            return function(self._core, *args)
        finally:
            with self._quiet:
                self._calls -= 1
                self._quiet.notify_all()

    def ask(self, method: str, path: str, body: str = "") -> tuple[int, str]:
        status = ctypes.c_int32()
        answer = taken(self._in_core(lib().agrigate_call, method.encode(), path.encode(), body.encode(), ctypes.byref(status)))
        return (status.value, answer) if answer else (503, '{"error": "closed", "message": "the farm is closed"}')

    def ready(self) -> list[dict]:
        """Waits until every source was read, or failed: the sources. A service on the internet takes its time."""
        for _ in range(3):
            sources = self.call("GET", "/api/sources?wait=60")["sources"]
            if all(s["online"] or s["error"] for s in sources):
                break
        return sources

    def __enter__(self):
        self.ready()
        return self

    def setup(self, source: str, user: str, password: str) -> None:
        """Makes a source's own user for Agrigate (drivers() says which take one), logged in as a user
        who may make users. The one call that writes to a source."""
        self.call("POST", f"/api/sources/{source}/setup", {"user": user, "password": password})

    def close(self) -> None:
        if self.closed:
            return
        self.closed = True
        self._in_core(lib().agrigate_stop)
        for carrier in self._carriers:   # each says goodbye
            carrier.join()
        with self._quiet:
            self._quiet.wait_for(lambda: not self._calls)
            core, self._core = self._core, None
        lib().agrigate_close(core)


class Elsewhere(Api):
    """An Agrigate on the network."""

    def __init__(self, url: str, token: str):
        self._url, self._headers = url.rstrip("/"), {"Authorization": "Bearer " + token} if token else {}

    def ask(self, method: str, path: str, body: str = "") -> tuple[int, str]:
        request = urllib.request.Request(self._url + path, body.encode() or None, self._headers, method=method)
        try:
            with urllib.request.urlopen(request, timeout=75 if method == "GET" else 330) as answer:
                return answer.status, answer.read().decode()
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode(errors="replace")
        except OSError as e:
            raise FarmError(0, "unreachable", f"no answer from {self._url}: {getattr(e, 'reason', e)}") from None


def drivers() -> list[dict]:
    """The drivers there are: [{"id", "name", "reads", "over", "address", "login", ...}, ...] (api/openapi.yaml, Driver)."""
    with Farm([]) as farm:
        return farm.call("GET", "/api/drivers")["drivers"]
