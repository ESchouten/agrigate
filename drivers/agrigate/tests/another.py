"""For the tests: another Agrigate on this computer, a farm over HTTP as the app gives it, with milking
robots and a T4C server that are made up."""
import json, socket, struct, sys, threading, urllib.error, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

DRIVERS = Path(__file__).resolve().parent.parent.parent
sys.path[:0] = [str(DRIVERS), str(DRIVERS / "t4c" / "tests")]
from farm_test import Farm, until
from test_t4c_cow import KEY, server as t4c_server


class Robot:
    """A milking robot that tells which cow is in its box."""

    def __init__(self):
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.bind(("127.0.0.1", 0))
        self.socket.settimeout(5)
        self.address = "127.0.0.1:%d" % self.socket.getsockname()[1]
        self.listener = None

    def say(self, message, data):
        if not self.listener:
            _, self.listener = self.socket.recvfrom(100)   # its registration
        self.socket.sendto(struct.pack("<IHHHH", 0xD156, message, 3, 1, len(data)) + data, self.listener)

    def cow(self, number, name, responder):
        self.say(0x116, struct.pack("<II", responder, number) + name.encode("utf-16-le") + b"\0\0")


class Another:
    """An Agrigate with these sources, for who has its token."""

    def __init__(self, sources, token=""):
        self.farm, self.token = Farm(sources, name="De Hoeve"), token
        another = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()
                if token and self.headers.get("Authorization") != "Bearer " + token:
                    status, answer = 401, '{"error": "unauthorized", "message": "wrong token"}'
                else:
                    status, answer = another.farm.ask(self.command, self.path, body)
                self.send_response(status)
                self.send_header("Content-Length", str(len(answer.encode())))
                self.end_headers()
                self.wfile.write(answer.encode())

            do_POST = do_GET

            def log_message(self, *a):
                pass

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.daemon_threads = True
        self.url = f"http://127.0.0.1:{self.server.server_port}"
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def away(self):
        """It no longer answers."""
        self.server.shutdown()
        self.server.server_close()

    def get(self, path):
        with urllib.request.urlopen(urllib.request.Request(self.url + path, headers={"Authorization": "Bearer " + self.token}), timeout=30) as answer:
            return json.loads(answer.read())

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.farm.close()
        self.away()


class Barn(Another):
    """Another with two milking robots, the T4C server that knows a herd and a robot of its own, and [more]."""

    def __init__(self, *more, token="geheim"):
        self.robots = [Robot(), Robot()]
        robots = [{"driver": "astronaut", "id": f"robot-{i}", "address": r.address, "name": f"Robot {i}"} for i, r in enumerate(self.robots, 1)]
        super().__init__([*robots, {"driver": "t4c", "address": t4c_server().address, "password": KEY, "read": ["machines", "animals"]}, *more], token)
        until(lambda: self.get("/api/animals")["animals"])
