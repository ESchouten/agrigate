"""Offline tests of the farm service (python/agrigate/server.py): the farm over HTTP, with two robots and
a farm server made up on this computer.
Run: python3 tests/test_farm_server.py"""
import json, os, socket, struct, sys, threading, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "drivers"), str(ROOT / "drivers" / "t4c" / "tests")]
from farm_test import Farm, FarmError, run, until
from test_t4c_cow import KEY, server as t4c_server
from agrigate.server import Server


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


class Service:
    """The service on two robots and, with `herd`, a T4C server that knows robots and a herd."""

    def __init__(self, herd=True, token="", more=(), **settings):
        self.robots = [Robot(), Robot()]
        sources = [{"name": f"Robot {i}", "driver": "astronaut", "address": r.address} for i, r in enumerate(self.robots, 1)]
        if herd:
            self.t4c = t4c_server()
            sources.append({"driver": "t4c", "address": self.t4c.address, "password": KEY, "read": ["machines", "animals"]})
        sources += more
        self.server = Server({"name": "De Hoeve", "version": "1.2.3", "listen": "127.0.0.1:0", "token": token, "sources": sources, **settings})
        self.url, self.token = f"http://127.0.0.1:{self.server.server_port}", token
        if herd:
            until(lambda: self.get("/api/animals")["animals"])

    def request(self, path, headers=None, method="GET"):
        headers = {"Authorization": "Bearer " + self.token} if self.token and headers is None else headers or {}
        return urllib.request.urlopen(urllib.request.Request(self.url + path, headers=headers, method=method), timeout=30)

    def get(self, path, status=200, **more):
        try:
            with self.request(path, **more) as answer:
                assert answer.status == status, (answer.status, path)
                return json.loads(answer.read())
        except urllib.error.HTTPError as e:
            assert e.code == status, (e.code, path)
            return json.loads(e.read())

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.server.close()


def test_the_farm_over_http():
    with Service() as s:
        about = s.get("/api")
        assert (about["service"], about["api"], about["name"], about["version"], about["lastEvent"]) == ("agrigate", 3, "De Hoeve", "1.2.3", 0)
        assert [(m["name"], m["kind"], m["identifies"], bool(m["milking"])) for m in s.get("/api/machines")["machines"]] == [
            ("Robot 1", "milkingRobot", True, False), ("Robot 2", "milkingRobot", True, False), ("Melkrobot 1", "milkingRobot", False, True)]
        s.robots[1].cow(15, "DINA 1", 1000015)
        event, = s.get("/api/events?wait=5")["events"]
        assert (event["kind"], event["machine"]["name"], event["animal"]["number"], event["animal"]["reproduction"]) == ("identified", "Robot 2", "15", "pregnant")
        assert s.get("/api/machines/Robot%202")["animal"]["lifeNumber"] == "NL 100000001"
        assert s.get("/api/animals/1000015")["at"] == {**event["machine"], "since": event["time"]}
        assert s.get("/api/events?after=" + str(event["seq"])) == {"events": [], "last": event["seq"]}
        for path in ("/api/nope", "/api/machines/9", "/api/animals/999", "/nope"):
            assert s.get(path, 404)["error"] == "notFound"
        assert s.get("/api/refresh?wait=10", method="POST")["sources"][2]["error"] is None


def test_a_servers_user_is_not_made_over_http():
    with Service(herd=False) as s:
        assert s.get("/api/sources/astronaut/setup", 403, method="POST")["error"] == "forbidden"


def test_the_same_in_python():
    with Service(token="geheim") as s:
        with Farm.at(s.url, "geheim") as farm:
            assert farm.animal("15")["name"] == "DINA 1" and len(farm.machines()) == 3 and farm.machine("Robot 1")["animal"] is None
            news = []
            follower = threading.Thread(target=lambda: news.append(next(farm.follow(0))), daemon=True)
            follower.start()
            s.robots[0].cow(41, "JANNA 2", 1000041)
            follower.join(10)
            assert news[0]["animal"]["name"] == "JANNA 2" and farm.animal("41")["at"]["name"] == "Robot 1"
            for call, status, error in ((lambda: farm.animal("999"), 404, "notFound"), (Farm.at(s.url, "fout").machines, 401, "unauthorized"),
                                        (Farm.at("http://127.0.0.1:9").machines, 0, "unreachable")):
                try:
                    call()
                except FarmError as e:
                    assert (e.status, e.error) == (status, error), e
                else:
                    raise AssertionError(f"not refused: {error}")


def test_a_request_that_is_none():
    with Service() as s:
        for path in ("/api/events?after=x", "/api/machines?wait=1.5", "/api/machines?wait=-1&tag=1"):
            assert s.get(path, 400)["error"] == "badRequest", path
        assert s.get("/api/refresh", 400, headers={"Content-Length": "x"}, method="POST")["error"] == "badRequest"
        assert s.get("/api/machines", 501, method="PUT")["error"] == "badRequest"


def test_with_a_token_every_request_carries_it():
    with Service(herd=False, token="geheim") as s:
        assert len(s.get("/api/sources")["sources"]) == 2
        for wrong in ({}, {"Authorization": "Bearer fout"}, {"Authorization": "Bearer geheim2"}):
            for path in ("/api/machines", "/api/animals", "/api/events"):
                assert s.get(path, 401, headers=wrong or {"X": "y"}) == {"error": "unauthorized", "message": "Authorization: Bearer <token> needed"}


def test_without_a_token_only_this_computer_is_answered():
    with Service(herd=False) as s:
        assert s.get("/api")["api"] == 3   # the test is this computer
        assert not s.server.allows({"Host": "localhost"}, "192.168.1.20") and not s.server.allows({"Authorization": "Bearer x", "Host": "localhost"}, "10.4.1.50")
        for page in ({"Origin": "https://example.com"}, {"Host": "example.com"}):   # a web page that is open on it
            assert s.get("/api/refresh", 401, headers=page, method="POST")["error"] == "unauthorized"
        assert s.get("/api", headers={"Host": f"localhost:{s.server.server_port}", "Origin": f"http://localhost:{s.server.server_port}"})


def test_token_and_password_from_the_environment():
    os.environ.update(FARM_SERVER_TOKEN="uit-de-omgeving", FARM_SERVER_PASSWORD=KEY)
    try:
        t4c = t4c_server()
        server = Server({"listen": "127.0.0.1:0", "sources": [{"driver": "t4c", "address": t4c.address}]})
        with Farm.at(f"http://127.0.0.1:{server.server_port}", "uit-de-omgeving") as farm:
            until(farm.animals)
        server.close()
    finally:
        del os.environ["FARM_SERVER_TOKEN"], os.environ["FARM_SERVER_PASSWORD"]


def test_settings_that_are_not_right():
    for settings, why in (({"sources": [{"driver": "nope"}]}, "no driver 'nope'"), ({"sources": [], "listen": "127.0.0.1:x"}, "invalid literal")):
        try:
            Server(settings)
        except ValueError as e:
            assert why in str(e)
        else:
            raise AssertionError(f"not refused: {why}")


if __name__ == "__main__":
    run(globals())
