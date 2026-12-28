"""Offline tests: another Agrigate as a source of the farm, or asked by a program (Farm.at): one on this
computer that knows milking robots, a T4C server and a manure robot (all made up).
Run: python3 drivers/agrigate/tests/test_agrigate.py"""
import contextlib, sys, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent.parent
sys.path[:0] = [str(ROOT / p) for p in ("drivers", "drivers/discovery/tests")]
from farm_test import Bench, FakeFarm, Farm, FarmError, closed_address, run, until
from another import Another, Barn
from fake_robot import FakeRobot
from test_discovery import ADDRESS, KNOWN, Air, refused

MACHINE = ("group", "state", "stateRaw", "stateSince", "language", "alarms", "asks", "batteryVolt", "identifies", "animal", "visitSince", "lastVisit", "milking", "driving", "can", "running",
           "lastCommand", "online", "updated")


def barn():
    """The one on the barn's computer, its manure robot not connected until it is told something."""
    Air.robot, Air.tries, Air.refuse = FakeRobot(), 0, 0
    there = Barn({"driver": "discovery", "address": ADDRESS, "password": "4321", "name": "Barn", "memory": KNOWN, "refreshSeconds": 0})
    return there, {"driver": "agrigate", "address": there.url, "password": there.token}


def same(there, here):
    """Every machine as it is there, but for who knows it: its id says so too."""
    theirs, ours = there.get("/api/machines")["machines"], here.machines()
    return ["agrigate." + m["id"] for m in theirs] == [m["id"] for m in ours] and all(a[k] == b[k] for a, b in zip(theirs, ours) for k in ("name", "kind", *MACHINE))


def test_everything_it_knows():
    there, source = barn()
    with there, Farm([source]) as farm:
        assert same(there, farm) and len(farm.machines()) == 4
        herd = there.get("/api/animals")["animals"]
        assert herd and [{**a, "source": ""} for a in farm.animals()] == [{**a, "source": ""} for a in herd]
        s, = farm.sources()
        assert s["online"] and s["error"] is None and s["make"] == "Agrigate" and not s["device"]


def test_what_happens_there():
    there, source = barn()
    with there, Farm([source]) as farm:
        news = []
        listening = threading.Thread(target=lambda: news.extend(e for _, e in zip(range(2), farm.follow(0))), daemon=True)
        listening.start()
        started = time.monotonic()
        there.robots[0].cow(15, "DINA 1", 1000015)
        until(lambda: news)
        assert farm.machine("Robot 1")["animal"]["number"] == "15" and farm.animal("15")["at"]["name"] == "Robot 1"
        assert time.monotonic() - started < 2   # told, not asked every now and then
        there.robots[1].cow(41, "JANNA 2", 1000041)
        listening.join(5)
        events = there.get("/api/events")["events"]
        assert [{**e, "seq": 0, "machine": e["machine"]["name"]} for e in news] == [{**e, "seq": 0, "machine": e["machine"]["name"]} for e in events] and news[1]["animal"]["name"] == "JANNA 2"
        until(lambda: same(there, farm), 3)


def test_what_its_machines_are_told():
    there, source = barn()
    with there, Farm([source]) as farm:
        m = farm.start("Barn", "B")
        assert m["state"] == "working" and Air.robot.mode == "driving" and Air.robot.sel == 1
        until(lambda: same(there, farm))
        assert refused(farm.start, "Barn", "A") == "busy"   # as it says it there
        assert farm.stop("Barn")["asks"] == "finishRoute" and farm.answer("Barn", False)["asks"] is None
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
    there, source = barn()
    with there:
        with Farm([{**source, "name": "Office", "routes": {"A": "Feed alley"}}]) as farm:
            assert farm.sources()[0]["name"] == "Office" and "Office" not in [m["name"] for m in farm.machines()]
    Air.robot, Air.tries, Air.refuse = FakeRobot(), 0, 0
    alone = {"driver": "discovery", "address": ADDRESS, "password": "4321", "memory": KNOWN, "refreshSeconds": 0, "routes": {"B": "Barn"}}
    with Another([alone]) as there, Farm([{"driver": "agrigate", "address": there.url, "name": "Alley", "routes": {"A": "Feed alley"}}]) as farm:
        m, = farm.machines()
        assert m["name"] == "Alley" and [r["name"] for r in m["driving"]["routes"]] == ["Feed alley", "Barn", None, None]
        m = farm.name_route("Alley", "A", "Wachtruimte")   # kept there, for everyone
        assert m["driving"]["routes"][0]["name"] == there.get("/api/machines")["machines"][0]["driving"]["routes"][0]["name"] == "Wachtruimte"
        Farm.at(there.url, there.token).name_route("discovery", "B", "Yard")   # by another phone
        until(lambda: farm.machine("Alley")["driving"]["routes"][1]["name"] == "Yard")
        assert farm.start("Alley", "A")["name"] == "Alley" and farm.machine("agrigate.discovery")["state"] == "working"


def test_how_long_a_step_takes_through_buttons():
    """They have no room for the robot's routes: what is known of the steps is kept here. They say when they saw one begin."""
    straight = dict(type="RECHTUIT_DST", kind="straight", distance=4.0)
    at = dict(route=None, step=None, stepSince=None)

    def answer(key):
        path, tag = key.split("?")[0], str(at["step"])
        if path == "GET /api/machines":
            return {"tag": tag, "machines": [{"id": "robot", "name": "Barn", "kind": "manureRobot", "state": "working", "online": True, "driving": {"routes": [], **at}}]}
        if path == "GET /api/animals":
            return {"animals": []}
        if f"tag={tag}&" in key:   # it waits for news
            with contextlib.suppress(AssertionError):
                until(lambda: str(at["step"]) != tag, 2)
        tag = str(at["step"])
        return {"service": "agrigate", "api": 3, "device": True, "tag": tag, "tags": {"machines": tag}, "lastEvent": 0}

    server = FakeFarm("")
    server.route = answer
    memory = {"steps": [{"number": 1, "steps": [straight] * 4}]}
    with Farm([{"driver": "agrigate", "address": server.address, "password": server.token, "memory": memory}]) as farm:
        def driving(step):
            until(lambda: farm.machine("Barn")["driving"]["step"] == step, 10)
            return farm.machine("Barn")["driving"]
        assert driving(None)["stepTakes"] is None
        for step, since in (1, None), (2, "10:00:00"), (3, "10:00:12"), (4, None):   # it was let go at 3, and looked at again at 4
            at.update(route="1", step=step, stepSince=since and f"2026-12-28T{since}.000Z")
            d = driving(step)
            assert d["stepSince"] == at["stepSince"] and d["stepTakes"] == 1 + 4 / 0.2, d
        at.update(step=2)
        assert driving(2)["stepTakes"] == 12, driving(2)
        at.update(step=3)
        assert driving(3)["stepTakes"] == 1 + 4 / 0.2, driving(3)


def test_its_logs():
    """What became of the sources there, asked through this farm, and of the one here."""
    there, source = barn()
    with there, Farm([source]) as farm:
        assert [s["id"] for s in farm.call("GET", "/api/sources/agrigate/sources")["sources"]] == ["robot-1", "robot-2", "t4c", "discovery"]
        path = "/api/sources/agrigate/sources/robot-1/log"
        before = farm.call("GET", path)["last"]
        news = []
        waiting = threading.Thread(target=lambda: news.append(farm.call("GET", f"{path}?after={before}&wait=20")), daemon=True)
        waiting.start()
        there.robots[0].cow(15, "DINA 1", 1000015)
        waiting.join(5)
        assert news[0]["entries"][0]["kind"] == "online"
        until(lambda: [e["animal"]["name"] for e in farm.call("GET", path)["entries"] if e["animal"]] == ["DINA 1"])
        here = until(lambda: (e := farm.log("agrigate")["entries"]) and e[-1]["animal"] and e)
        assert [e["kind"] for e in here[:1] + here[-1:]] == ["online", "identified"] and here[-1]["machine"]["name"] == "Robot 1"
        for wrong in ("agrigate/sources/nothing/log", "nothing/log", "nothing/sources", "agrigate/device", "agrigate/sources/robot-1/device"):   # it is no small device
            assert refused(farm.call, "GET", "/api/sources/" + wrong) == "notFound"


def test_the_same_in_a_program():
    there, _ = barn()
    with there, Farm.at(there.url, there.token) as farm:
        assert farm.animal("15")["name"] == "DINA 1" and len(farm.machines()) == 4 and farm.machine("Robot 1")["animal"] is None
        news = []
        follower = threading.Thread(target=lambda: news.append(next(farm.follow(0))), daemon=True)
        follower.start()
        there.robots[0].cow(41, "JANNA 2", 1000041)
        follower.join(10)
        assert news[0]["animal"]["name"] == "JANNA 2" and farm.animal("41")["at"]["name"] == "Robot 1"
        for call, status, error in ((lambda: farm.animal("999"), 404, "notFound"), (Farm.at(there.url, "fout").machines, 401, "unauthorized"),
                                    (Farm.at("http://127.0.0.1:9").machines, 0, "unreachable")):
            try:
                call()
            except FarmError as e:
                assert (e.status, e.error) == (status, error), e
            else:
                raise AssertionError(f"not refused: {error}")


def test_where_it_is():
    """The QR code of the buttons names no port: they are where any web page is."""
    for address, asked in {"agrigate-1a2b.local": "http://agrigate-1a2b.local:80/api", "barn.local:8080": "http://barn.local:8080/api"}.items():
        assert Bench({"driver": "agrigate", "address": address}).tasks(0)[0]["url"] == asked


def test_what_is_wrong():
    there, source = barn()
    with there:
        with Farm([{**source, "password": "fout"}]) as farm:
            assert farm.sources()[0]["error"] == "loginRejected" and farm.machines() == []
        with Farm([source]) as farm:
            assert len(farm.machines()) == 4
            there.away()
            farm.refresh()
            s, = farm.sources()
            assert s["error"] == "unreachable" and not s["online"] and not any(m["online"] for m in farm.machines())   # what it knew stays
            assert refused(farm.start, "Barn", "A") == "unreachable"
        there.away = lambda: None   # it is
    old = FakeFarm("none", {"GET /api": {"service": "agrigate", "api": 2}})
    with Farm([{"driver": "agrigate", "address": old.address, "password": old.token}, {"driver": "agrigate", "address": closed_address()}]) as farm:
        old_, away = farm.sources()
        assert old_["error"] == "unexpected" and "update" in old_["message"] and away["error"] == "unreachable"


if __name__ == "__main__":
    run(globals())
