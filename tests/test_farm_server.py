"""Offline tests of the farm service (python/agrigate/server.py): the farm over HTTP, and the addresses
of before (v2.py), with two robots and a farm server made up on this computer.
Run: python3 tests/test_farm_server.py"""
import json, os, socket, struct, sys, threading, time, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "drivers"), str(ROOT / "drivers" / "t4c" / "tests")]
from farm_test import Farm, FarmError, ms, run, until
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
            sources.append({"driver": "t4c", "address": self.t4c.address, "password": KEY, "contracts": ["milk", "cow"]})   # as the settings of before have it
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
                    assert False
                except FarmError as e:
                    assert (e.status, e.error) == (status, error), e


def test_events_as_a_stream():
    with Service() as s:
        s.robots[0].cow(15, "DINA 1", 1000015)
        first = s.get("/api/events?wait=5")["last"]
        with s.request("/api/events", headers={"Accept": "text/event-stream", "Last-Event-ID": str(first - 1)}) as stream:
            assert stream.headers["Content-Type"].startswith("text/event-stream")
            s.robots[1].cow(41, "JANNA 2", 1000041)
            lines = []
            while sum(line.startswith("data:") for line in lines) < 2:
                lines.append(stream.readline().decode())
            told = [json.loads(line[5:]) for line in lines if line.startswith("data:")]
            assert [(e["machine"]["name"], e["animal"]["number"]) for e in told] == [("Robot 1", "15"), ("Robot 2", "41")]
            assert lines[0] == f"id: {first}\n"


def test_with_a_token_every_request_carries_it():
    with Service(herd=False, token="geheim") as s:
        assert len(s.get("/api/sources")["sources"]) == 2
        for wrong in ({}, {"Authorization": "Bearer fout"}, {"Authorization": "Bearer geheim2"}):
            for path in ("/api/machines", "/api/cow/animals", "/api/events"):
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
            assert False
        except ValueError as e:
            assert why in str(e)


# ---- the addresses of before

def test_before_status():
    with Service() as s:
        st = s.get("/api/status")
        assert (st["service"], st["version"], st["lastEvent"]) == ("agrigate farm", 2, 0)
        assert [(x["name"], x["driver"], x["address"]) for x in st["sources"]] == [
            ("Robot 1", "astronaut", s.robots[0].address), ("Robot 2", "astronaut", s.robots[1].address), ("", "t4c", s.t4c.address)]
        assert st["sources"][0]["contracts"] == {"identity": {"updated": None, "error": "no message from " + s.robots[0].address}}
        server = st["sources"][2]["contracts"]
        assert list(server) == ["milk", "cow"] and all(abs(c["updated"] - time.time() * 1000) < 60_000 and c["error"] == "" for c in server.values())


def test_before_places():
    with Service() as s:
        assert [p["animal"] for p in s.get("/api/identity/places")["places"]] == [None, None]   # only the sources that say which animal is where
        s.robots[1].cow(15, "DINA 1", 1000015)
        event, = s.get("/api/identity/events?wait=5")["events"]
        place = s.get("/api/identity/places")["places"][1]
        since = place["animal"]["since"]
        assert place == {"id": s.robots[1].address, "name": "Robot 2", "kind": "milkingRobot", "driver": "astronaut", "connected": True, "updated": since,
                         "visitSince": None, "animal": {"number": "15", "name": "DINA 1", "responder": "1000015", "since": since,
                                                        "lifeNumber": "NL 100000001", "workNumber": "", "production": "milking", "reproduction": "pregnant", "lactation": 6,
                                                        "daysInMilk": 162, "pregnantDays": 67, "expectedCalving": "2027-06-24", "daysSinceInsemination": 67, "daysSinceHeat": 88}}
        assert event["time"] == since and event["place"] == {"id": s.robots[1].address, "name": "Robot 2", "kind": "milkingRobot"}
        assert {**event["animal"], "since": since} == place["animal"]


def test_before_events():
    with Service() as s:
        s.robots[0].cow(15, "DINA 1", 1000015)
        until(lambda: s.get("/api/identity/events")["last"])
        s.robots[1].cow(999, "NIEUW", 1234)
        events = until(lambda: len(s.get("/api/identity/events")["events"]) == 2 and s.get("/api/identity/events?after=0"))
        assert [(e["kind"], e["place"]["name"], e["animal"]["number"], e["animal"]["lifeNumber"], e["animal"]["reproduction"]) for e in events["events"]] == [
            ("identified", "Robot 1", "15", "NL 100000001", "pregnant"), ("identified", "Robot 2", "999", None, None)]   # one the herd does not know
        assert events["last"] == events["events"][1]["seq"] and s.get(f"/api/identity/events?after={events['last']}") == {"events": [], "last": events["last"]}
        t = time.time()
        threading.Timer(0.5, lambda: s.robots[0].cow(41, "JANNA 2", 1000041)).start()
        assert s.get(f"/api/identity/events?after={events['last']}&wait=20")["events"][0]["animal"]["number"] == "41" and time.time() - t < 5
        s.robots[1].say(0x402, b"\1\0\0\0")   # a visit's end of nobody: her fields are there, empty
        nobody = until(lambda: s.get("/api/identity/events")["events"][3:])[0]
        assert (nobody["kind"], nobody["animal"]["number"], nobody["animal"]["lifeNumber"]) == ("visitEnded", "", None)


def test_before_animals():
    with Service() as s:
        s.robots[0].cow(41, "JANNA 2", 1000041)
        until(lambda: s.get("/api/identity/events")["last"])
        animals = s.get("/api/cow/animals")["animals"]
        assert [(a["number"], a["at"] and a["at"]["place"]) for a in animals] == [("15", None), ("41", "Robot 1"), ("3055", None)] and animals[1]["at"]["since"]
        assert (animals[2]["responder"], animals[2]["expectedCalving"], animals[2]["daysInMilk"]) == ("", "", None)
        for key in ("15", "1000015", "NL%20100000001"):
            assert s.get("/api/cow/animals/" + key)["name"] == "DINA 1"
        assert s.get("/api/cow/animals/999", 404)["error"]


def test_before_milking_robots():
    with Service() as s:
        robot, = s.get("/api/milk/robots")["robots"]
        assert robot == {"id": "101", "name": "Melkrobot 1", "group": "Melkveestal", "state": "unknown", "raw": "0", "since": "", "lastVisit": "2026-11-23T13:24:59",
                         "alarms": [], "milkKg": 790, "milkings": 103, "failedMilkings": 1, "driver": "t4c", "updated": robot["updated"]}


def test_before_without_a_herd():
    with Service(herd=False) as s:
        s.robots[0].cow(15, "DINA 1", 1000015)
        until(lambda: s.get("/api/identity/events")["last"])
        assert s.get("/api/cow/animals") == {"animals": []} and s.get("/api/milk/robots") == {"robots": []}
        a = s.get("/api/identity/places")["places"][0]["animal"]
        assert a["name"] == "DINA 1" and a["lifeNumber"] is None


if __name__ == "__main__":
    run(globals())
