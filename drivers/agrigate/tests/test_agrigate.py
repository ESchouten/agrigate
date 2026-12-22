"""Offline tests: another Agrigate as a source of the farm, with a real farm service on this computer
that knows a T4C server, a milking robot and a manure robot (all made up).
Run: python3 drivers/agrigate/tests/test_agrigate.py"""
import sys, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent.parent
sys.path[:0] = [str(ROOT / p) for p in ("drivers", "drivers/discovery/tests", "tests")]
from farm_test import Bench, FakeFarm, Farm, FarmError, closed_address, run, until
from fake_robot import FakeRobot
from test_discovery import ADDRESS, KNOWN, Air, refused
from test_farm_server import Server, Service

TOKEN = "geheim"
MACHINE = ("group", "state", "stateRaw", "stateSince", "alarms", "identifies", "animal", "visitSince", "lastVisit", "milking", "cleaning", "can", "running", "lastCommand", "online", "updated")


def barn():
    """The service on the barn's computer, its manure robot not connected until it is told something."""
    Air.robot, Air.tries, Air.refuse = FakeRobot(), 0, 0
    service = Service(token=TOKEN, more=[{"driver": "discovery", "address": ADDRESS, "password": "4321", "name": "Barn", "memory": KNOWN, "refreshSeconds": 0}])
    return service, {"driver": "agrigate", "address": service.url, "password": TOKEN}


def same(there, here):
    """Every machine as it is there, but for who knows it."""
    theirs, ours = there.get("/api/machines")["machines"], here.machines()
    return [m["id"] for m in theirs] == [m["id"] for m in ours] and all(a[k] == b[k] for a, b in zip(theirs, ours) for k in ("name", "kind", *MACHINE))


def test_everything_it_knows():
    service, source = barn()
    with service, Farm([source]) as farm:
        assert same(service, farm) and len(farm.machines()) == 4
        there = service.get("/api/animals")["animals"]
        assert there and [{**a, "source": ""} for a in farm.animals()] == [{**a, "source": ""} for a in there]
        s, = farm.sources()
        assert s["online"] and s["error"] is None and s["make"] == "Agrigate"


def test_what_happens_there():
    service, source = barn()
    with service, Farm([source]) as farm:
        news = []
        listening = threading.Thread(target=lambda: news.extend(e for _, e in zip(range(2), farm.follow(0))), daemon=True)
        listening.start()
        started = time.monotonic()
        service.robots[0].cow(15, "DINA 1", 1000015)
        until(lambda: news)
        assert farm.machine("Robot 1")["animal"]["number"] == "15" and farm.animal("15")["at"]["name"] == "Robot 1"
        assert time.monotonic() - started < 2   # told, not asked every now and then
        service.robots[1].cow(41, "JANNA 2", 1000041)
        listening.join(5)
        there = service.get("/api/events")["events"]
        assert [{**e, "seq": 0} for e in news] == [{**e, "seq": 0} for e in there] and news[1]["animal"]["name"] == "JANNA 2"
        until(lambda: same(service, farm), 3)


def test_what_its_machines_are_told():
    service, source = barn()
    with service, Farm([source]) as farm:
        m = farm.start("Barn", "B")
        assert m["state"] == "working" and Air.robot.mode == "driving" and Air.robot.sel == 1
        until(lambda: same(service, farm))
        assert refused(farm.start, "Barn", "A") == "busy"   # as it says it there
        assert farm.stop("Barn")["cleaning"]["asks"] == "finishRoute" and farm.answer("Barn", False)["cleaning"]["asks"] is None
        assert refused(farm.command, "Barn", "routes/E/start") == "notFound" and refused(farm.command, "Melkrobot 1", "refresh") == "unsupported"
        # as it goes, and its panel
        Air.robot.slow = True
        assert farm.call("POST", "/api/machines/Barn/routes/C/start?wait=0")["done"] is None
        running = until(lambda: (r := farm.machine("Barn")["running"]) and r["steps"][r["done"]] == "select" and r)
        assert running["what"] == "routes/C/start" and running["steps"][-1] == "answer"
        farm.command("Barn", "cancel")
        until(lambda: farm.machine("Barn")["lastCommand"]["error"] == "cancelled")
        assert farm.call("GET", "/api/machines/Barn/panel")["state"] == "closed"
        farm.command("Barn", "panel/open")
        p = farm.call("GET", "/api/machines/Barn/panel")
        assert p["state"] == "open" and p["screen"] and "startStop" in p["keys"]
        Air.robot.pressed.clear()
        keys = [threading.Thread(target=farm.command, args=("Barn", "panel/" + k)) for k in ("up", "down", "up")]
        for k in keys:
            k.start()
            time.sleep(0.02)
        for k in keys:
            k.join()
        assert Air.robot.pressed == ["up", "down", "up"]   # in the order they were pressed
        assert farm.command("Barn", "panel/close") and farm.call("GET", "/api/machines/Barn/panel")["state"] == "closed"


def test_a_button_on_the_wall():
    """One machine there: the settings here name it, and its routes."""
    service, source = barn()
    with service:
        with Farm([{**source, "name": "Office", "routes": {"A": "Feed alley"}}]) as farm:
            assert farm.sources()[0]["name"] == "Office" and "Office" not in [m["name"] for m in farm.machines()]
    Air.robot, Air.tries, Air.refuse = FakeRobot(), 0, 0
    alone = {"driver": "discovery", "address": ADDRESS, "password": "4321", "memory": KNOWN, "refreshSeconds": 0, "routes": {"B": "Barn"}}
    server = Server({"listen": "127.0.0.1:0", "sources": [alone]})
    with Farm([{"driver": "agrigate", "address": f"http://127.0.0.1:{server.server_port}", "name": "Alley", "routes": {"A": "Feed alley"}}]) as farm:
        m, = farm.machines()
        assert m["name"] == "Alley" and [r["name"] for r in m["cleaning"]["routes"]] == ["Feed alley", "Barn", None, None]
        assert farm.start("Alley", "A")["name"] == "Alley" and farm.machine(ADDRESS)["state"] == "working"
    server.close()


def test_where_it_is():
    """The QR code of the buttons names no port: they are where any web page is."""
    for address, asked in {"agrigate-clean-1a2b.local": "http://agrigate-clean-1a2b.local:80/api", "barn.local:8080": "http://barn.local:8080/api"}.items():
        assert Bench({"driver": "agrigate", "address": address}).tasks(0)[0]["url"] == asked


def test_what_is_wrong():
    service, source = barn()
    with service:
        with Farm([{**source, "password": "fout"}]) as farm:
            assert farm.sources()[0]["error"] == "loginRejected" and farm.machines() == []
        with Farm([source]) as farm:
            assert len(farm.machines()) == 4
            service.server.shutdown()
            service.server.server_close()
            farm.refresh()
            s, = farm.sources()
            assert s["error"] == "unreachable" and not s["online"] and not any(m["online"] for m in farm.machines())   # what it knew stays
            assert refused(farm.start, "Barn", "A") == "unreachable"
        service.server.shutdown = lambda: None   # it was
    old = FakeFarm("none", {"GET /api": {"service": "agrigate", "api": 2}})
    old.token = TOKEN
    with Farm([{"driver": "agrigate", "address": old.address, "password": TOKEN}, {"driver": "agrigate", "address": closed_address()}]) as farm:
        old_, away = farm.sources()
        assert old_["error"] == "unexpected" and "update" in old_["message"] and away["error"] == "unreachable"


if __name__ == "__main__":
    run(globals())
