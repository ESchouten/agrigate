"""Offline tests: the driver as a source of the farm, against the simulated robot (fake_robot.py).
Run: python3 drivers/discovery/tests/test_discovery.py"""
import contextlib, os, sys, tempfile, threading, time
from datetime import datetime, timedelta
from decimal import Decimal
from pathlib import Path

os.environ["APPDATA"] = os.environ["XDG_CONFIG_HOME"] = tempfile.mkdtemp()
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from farm_test import Bench, Farm, FarmError, drivers, ms, run, until
from agrigate import farm as its_farm, links
from agrigate.core import lib
from fake_robot import FakeRobot

KNOWN = {"lasting": {"images": b"DIS0018T4".hex()}}   # its pictures: the first connection is short
ADDRESS = "00:12:FF:A0:80:01"


class Air:
    """Bluetooth, with one simulated robot in it: a link (agrigate.links.Bluetooth) that goes straight to it."""
    robot, tries, refuse = None, 0, 0

    def __init__(self, source):
        self._source, self._open = source, False

    def open(self, line):
        Air.tries, Air.line = Air.tries + 1, line
        if Air.refuse:
            Air.refuse -= 1
            return self._source.closed("connection failed")
        self._open, Air.robot.on, Air.link = True, lambda data: self._open and self._source.received(data), self
        self._source.opened()

    def send(self, data):
        Air.robot.write(data)

    def drop(self):
        self._open = False
        self._source.closed("the connection dropped")

    def close(self):
        self._open = False


links.LINES["bluetooth"] = Air


def barn(memory=KNOWN, pin="4321", refuse=0, refresh=0, **robot):
    """A farm with a (simulated) robot, not read by itself unless [refresh]: not connected until it is told something."""
    Air.robot, Air.tries, Air.refuse = FakeRobot(**robot), 0, refuse
    return Farm([{"driver": "discovery", "address": ADDRESS, "password": pin, "name": "Barn", "memory": memory, "routes": {"A": "Feed alley"}}], refresh=refresh)


class Clock:
    """The farm's, that a test puts forward."""
    ahead, sleep = 0, time.sleep

    @staticmethod
    def time():
        return time.time() + Clock.ahead


@contextlib.contextmanager
def by_itself(**robot):
    """A farm that reads its robot by itself, and later(seconds, tries): so much later, it was tried that often to connect."""
    def later(seconds, tries):
        before, Clock.ahead = Air.tries, Clock.ahead + seconds
        until(lambda: Air.tries == before + tries)
        time.sleep(0.6)   # and no more than that
        until(lambda: not connected() and not farm.machine("Barn")["running"])
        assert Air.tries == before + tries, Air.tries - before
        return farm.machine("Barn")
    its_farm.time = Clock
    try:
        with barn(refresh=300, **robot) as farm:
            until(lambda: not connected())
            yield farm, later
    finally:
        Clock.ahead, its_farm.time = 0, time


def refused(call, *args, **kw):
    try:
        call(*args, **kw)
    except FarmError as e:
        return e.error
    raise AssertionError("not refused")


def connected():
    return Air.link._open


def panel(farm):
    return farm.call("GET", "/api/machines/Barn/panel")


def test_what_it_shows():
    with barn() as farm:
        before = farm.machine("Barn")
        assert before["id"] == "discovery" and before["kind"] == "manureRobot" and not before["online"] and before["updated"] is None and Air.tries == 0
        assert before["driving"]["schedule"] is None and before["driving"]["routes"][0] == {"id": "A", "name": "Feed alley", "runs": None}
        m = farm.command("Barn", "refresh")
        assert m["online"] and m["updated"] and m["state"] == "idle" and "start" in m["can"] and m["running"] is None
        assert m["driving"]["schedule"] is True and m["driving"]["nextRun"] == "21:00" and m["batteryVolt"] == 13.5
        assert m["lastCommand"] == {"what": "refresh", "done": "read", "error": None, "message": None, "at": m["updated"]} or m["lastCommand"]["at"] > m["updated"]
        wait = datetime.fromisoformat(m["driving"]["nextRunAt"]) - datetime.fromisoformat(m["updated"])
        assert wait == timedelta(minutes=38, seconds=41)   # its clock says 20:21:19
        assert m["driving"]["route"] is None and m["asks"] is None
        until(lambda: not connected())   # let go at once: it takes one connection at a time
        assert Air.robot.pressed == [] and farm.events()["events"] == []   # what it does was not known before
    d = next(d for d in drivers() if d["id"] == "discovery")
    assert d["over"] == "bluetooth" and d["bluetooth"]["prefix"] == "00:12:ff" and d["bluetooth"]["ble"]["rx"] and Air.line["ble"] == d["bluetooth"]["ble"]


def test_a_route_and_the_schedule_is_put_back():
    with barn(schedule=True) as farm:
        m = farm.start("Barn", "C")
        assert m["state"] == "working" and m["driving"]["schedule"] is True and m["driving"]["route"]   # it comes back on after the route
        until(lambda: not connected())
        assert Air.robot.mode == "driving" and Air.robot.sel == 2 and Air.robot.answer == "ja"
    with barn(schedule=False) as farm:
        assert farm.start("Barn", "b")["driving"]["schedule"] is False
        assert Air.robot.sel == 1 and Air.robot.answer == "nee" and "start_stop" not in Air.robot.pressed[:1]


def test_what_became_of_the_last_command():
    with barn(schedule=True) as farm:
        assert farm.machine("Barn")["lastCommand"] is None
        farm.call("POST", "/api/machines/Barn/schedule/off?wait=0")   # whoever does not wait for it finds it there
        last = until(lambda: farm.machine("Barn")["lastCommand"])
        assert last["what"] == "schedule/off" and last["done"] == "scheduleOff" and last["error"] is None and last["message"] is None and last["at"]
        until(lambda: not connected())
        Air.robot.drive(1, Air.robot.now())
        assert refused(farm.start, "Barn", "A") == "busy"
        last = farm.machine("Barn")["lastCommand"]
        assert last["what"] == "routes/A/start" and last["done"] is None and last["error"] == "busy" and last["message"].endswith("Nothing was pressed.")


def test_a_check_starts_nothing():
    with barn(schedule=True) as farm:
        assert farm.start("Barn", "D", check=True)["state"] == "idle"
        assert Air.robot.mode == "home" and Air.robot.schedule is True and Air.robot.answer is None


def test_its_routes():
    with barn(schedule=True) as farm:
        m = farm.command("Barn", "routes/read")
        assert [r["runs"] for r in m["driving"]["routes"]] == ["1", "2 3", "1 2 3", "4"] and m["driving"]["schedule"] is True
        until(lambda: not connected())
    kept = links.kept("discovery " + ADDRESS)["memory"]   # for the next time, with what it showed last
    with barn(memory=kept) as farm:
        m = farm.machine("Barn")
        assert m["driving"]["routes"][2]["runs"] == "1 2 3" and m["driving"]["schedule"] is True and m["driving"]["nextRun"] == "21:00" and m["updated"] and not m["online"]


def test_what_the_farm_calls_its_routes():
    names = lambda m: [r["name"] for r in m["driving"]["routes"]]
    with barn() as farm:
        assert "names" in farm.machine("Barn")["can"]
        tag = farm.machine("Barn")["tag"]
        assert names(farm.name_route("Barn", "A", "Wachtruimte")) == ["Wachtruimte", None, None, None]   # instead of that of the settings
        assert names(farm.name_route("Barn", "C", "Boxen \"één\"")) == ["Wachtruimte", None, "Boxen \"één\"", None]
        m = farm.machine("Barn")
        assert m["tag"] != tag and m["running"] is None and m["lastCommand"] is None and Air.tries == 0   # the robot is not told
        for wrong in ({}, {"name": 1}, {"name": "x" * 41}, {"name": "two\nlines"}):
            assert refused(farm.command, "Barn", "routes/A/name", wrong) == "badRequest"
        assert refused(farm.name_route, "Barn", "E", "Yard") == "notFound" and farm.machine("Barn")["driving"] == m["driving"]
    kept = links.kept("discovery " + ADDRESS)["memory"]
    with barn(memory=kept) as farm:
        assert names(farm.command("Barn", "routes/read")) == ["Wachtruimte", None, "Boxen \"één\"", None]
        farm.name_route("Barn", "C", "")
        assert names(farm.name_route("Barn", "a", "")) == ["Feed alley", None, None, None]


def test_the_schedule():
    with barn(schedule=True) as farm:
        assert farm.schedule("Barn", False)["driving"]["schedule"] is False
        until(lambda: not connected())
        assert Air.robot.schedule is False   # stays as it was asked
        assert farm.schedule("Barn", True)["driving"]["schedule"] is True and Air.robot.schedule is True


def test_while_it_drives_a_start_presses_nothing():
    with barn(mode="driving") as farm:
        assert refused(farm.start, "Barn", "A") == "busy" and Air.robot.pressed == [] and Air.robot.mode == "driving"
        assert farm.machine("Barn")["state"] == "working"


def test_a_stop_and_the_robots_question():
    with barn(mode="driving") as farm:
        m = farm.stop("Barn")
        assert m["state"] == "assistance" and m["asks"] == "finishRoute" and Air.robot.pressed == ["start_stop"]   # never Yes: that drives on
        tries = Air.tries
        assert connected() and farm.answer("Barn", True)["state"] == "working" and Air.tries == tries   # it waited for the answer
        farm.stop("Barn")
        m = farm.answer("Barn", False)
        assert m["asks"] is None and Air.robot.mode != "driving"
        assert refused(farm.answer, "Barn", True) == "busy" and refused(farm.stop, "Barn") == "busy"
        assert [e["state"] for e in farm.events()["events"]][:2] == ["assistance", "working"]


def test_a_routes_button_stops_a_route():
    with barn(mode="driving") as farm:
        said = farm.call("POST", "/api/machines/Barn/routes/B/button")
        assert said["done"] == "stopped" and said["machine"]["asks"] == "finishRoute" and Air.robot.pressed == ["start_stop"]
        assert farm.call("POST", "/api/machines/Barn/routes/B/button")["done"] == "stopped" and Air.robot.pressed == ["start_stop"]   # the question is the user's
    with barn() as farm:
        assert farm.call("POST", "/api/machines/Barn/routes/B/button")["done"] == "started"


def test_a_route_that_is_cancelled():
    with barn(schedule=True, slow=True) as farm:
        threading.Timer(0.5, farm.command, ("Barn", "cancel")).start()
        assert refused(farm.start, "Barn", "B") == "cancelled" and Air.robot.mode == "home" and Air.robot.schedule is True
        assert refused(farm.command, "Barn", "cancel") == "busy"
        threading.Timer(0.5, farm.command, ("Barn", "stop")).start()   # a stop calls off what did not start yet
        assert refused(farm.start, "Barn", "B") == "cancelled" and Air.robot.mode == "home"


def goes(farm, what):
    """What runs, each time that it is another step further, until it is over."""
    m = farm.call("POST", f"/api/machines/Barn/{what}?wait=0")
    assert m["done"] is None   # it did not wait
    seen, m = [], m["machine"]
    while not (m["lastCommand"] and m["lastCommand"]["what"] == what):
        if m["running"]:
            seen.append(m["running"])
        m = farm.call("GET", f"/api/machines/Barn?wait=10&tag={m['tag']}")
    assert m["running"] is None and m["lastCommand"]["error"] is None
    return seen


def test_a_command_as_it_goes():
    to = ["connect", "logIn", "read"]
    with barn(schedule=True, slow=True) as farm:
        seen = goes(farm, "routes/C/start")
        assert {s["what"] for s in seen} == {"routes/C/start"} and [s["done"] for s in seen] == sorted(s["done"] for s in seen)
        assert all(s["steps"] == to + ["scheduleOff", "menu", "select", "start", "answer"] for s in seen)   # known from the start
        assert {s["done"] for s in seen} >= {3, 4, 5, 6, 7} and seen[0]["cancellable"] and not seen[-1]["cancellable"]
    for robot, what, steps in ((dict(schedule=True), "routes/B/check", ["scheduleOff", "menu", "select", "home", "scheduleOn"]),
                               (dict(schedule=False), "routes/read", ["menu", "home"]),
                               (dict(schedule=False), "schedule/on", ["scheduleOn"]),
                               (dict(schedule=True), "schedule/on", []),
                               (dict(mode="driving"), "routes/B/button", ["stop"]),
                               (dict(schedule=True), "manual/charger", ["scheduleOff", "menu", "manual", "charger"]),
                               (dict(schedule=True), "refresh", [])):
        with barn(**robot) as farm:
            farm.command("Barn", "refresh")   # it is known how the robot is
            until(lambda: not connected())
            seen = goes(farm, what)
            assert all(s["steps"] == to + steps for s in seen), (what, seen)


def test_the_first_connection_takes_its_pictures():
    with barn(memory=None, version=b"DIS0020T1") as farm:
        assert farm.command("Barn", "refresh")["online"] and Air.robot.images_sent == 52
        until(lambda: not connected())
        Air.robot.images_sent = 0
        farm.command("Barn", "refresh")
        assert Air.robot.images_sent == 0


def test_a_wrong_pin():
    with barn(pin="0000") as farm:
        assert refused(farm.start, "Barn", "A") == "loginRejected" and Air.tries == 1   # not again: it would lock
        s, = farm.sources()
        assert s["error"] == "loginRejected" and not s["online"] and not farm.machine("Barn")["online"]


def test_bluetooth_that_fails_is_tried_again():
    with barn(refuse=2) as farm:
        assert farm.command("Barn", "refresh")["online"] and Air.tries == 3
    for silence in ({"silent_pins": 1}, {"mute_after_pin": 1}):   # a line on which it says nothing
        with barn(**silence) as farm:
            assert farm.command("Barn", "refresh")["online"] and Air.tries == 2
    with barn(refuse=9) as farm:
        assert refused(farm.command, "Barn", "refresh") == "unreachable" and Air.tries == 3
        assert farm.sources()[0]["message"] == "Connection failed."


def test_a_lost_connection_is_made_good():
    with barn(schedule=True, slow=True) as farm:
        robot, start = Air.robot, threading.Thread(target=refused, args=(farm.start, "Barn", "A"))
        start.start()
        until(lambda: not robot.schedule)   # off for the start
        Air.link.drop()
        start.join()
        until(lambda: robot.schedule)       # another connection, without being asked
        until(lambda: not connected())
        assert robot.mode == "home" and Air.tries == 2


def test_what_the_robot_is_owed_is_paid_back():
    with barn(schedule=True) as farm:
        farm.command("Barn", "panel/open")
        farm.command("Barn", "panel/startStop")   # the schedule off by hand on the panel
        assert not Air.robot.schedule
        robot = Air.robot
        Air.refuse = 99
        Air.link.drop()   # before it could be put back
        until(lambda: links.kept("discovery " + ADDRESS)["memory"]["owed"])
    kept = links.kept("discovery " + ADDRESS)["memory"]
    assert kept["owed"]["schedule"] is True
    for memory, paid in (({**kept, "owed": {"schedule": True, "at": kept["owed"]["at"] - 7 * 3600 * 1000}}, False), (kept, True)):
        with barn(memory=memory) as farm:   # 7 hours later it is forgotten: someone may have meant it
            Air.robot = robot
            assert farm.command("Barn", "refresh")["driving"]["schedule"] is paid and robot.schedule is paid
    assert links.kept("discovery " + ADDRESS)["memory"]["owed"] is None


def test_the_panel():
    with barn(mode="manual", schedule=False) as farm:
        p = panel(farm)
        assert p["state"] == "closed" and p["screen"] is None and "startStop" in p["keys"]
        assert refused(farm.command, "Barn", "panel/up") == "busy" and Air.tries == 0   # a look opens nothing, nor does a key
        assert farm.call("POST", "/api/machines/Barn/panel/open?wait=0")["done"] is None
        while p["state"] != "open":
            p = farm.call("GET", f"/api/machines/Barn/panel?wait=10&tag={p['tag']}")   # as soon as it shows something else
        assert "HANDBEDIENING" in p["screen"] and p["manual"] == {"left": False, "right": False, "forward": True} and p["charger"] is None
        farm.command("Barn", "panel/soft1")
        until(lambda: panel(farm)["manual"]["left"])
        # a key that is held drives, as long as it is said to be
        for _ in range(4):
            farm.command("Barn", "panel/startStop/down")
            time.sleep(0.2)
        assert Air.robot.drive_events[0] == 0 and 7 not in Air.robot.drive_events
        farm.command("Barn", "panel/startStop/up")
        until(lambda: Air.robot.drive_events[-1] == 7)
        Air.robot.drive_events.clear()
        t = time.monotonic()
        farm.command("Barn", "panel/startStop/down")   # and not said again: whoever held it is gone
        until(lambda: 7 in Air.robot.drive_events)
        assert 0.8 < time.monotonic() - t < 2
        assert refused(farm.command, "Barn", "panel/nothing") == "notFound"
        until(lambda: not connected(), 8)   # nobody looks any more
        assert panel(farm)["state"] == "closed" and Air.tries == 1
        farm.command("Barn", "panel/open")
        assert panel(farm)["state"] == "open" and farm.machine("Barn")["lastCommand"]["done"] == "opened"
        Air.link.drop()
        assert panel(farm)["state"] == "opening"   # it is still looked at: another connection
        until(lambda: panel(farm)["state"] == "open")
        assert farm.call("POST", "/api/machines/Barn/panel/close")["done"] == "closed"
        until(lambda: not connected(), 1)   # at once
        assert farm.call("POST", "/api/machines/Barn/panel/open?wait=0")["done"] is None
        assert farm.call("POST", "/api/machines/Barn/panel/close")["done"] == "closed"   # it was not even open
        until(lambda: farm.machine("Barn")["lastCommand"]["error"] == "cancelled")
        until(lambda: not connected(), 1)
        Air.refuse = 9
        assert refused(farm.command, "Barn", "panel/open") == "unreachable" and panel(farm)["state"] == "closed"


def test_the_panel_as_it_is_drawn():
    with barn(schedule=False) as farm:
        assert panel(farm)["display"] is None
        farm.command("Barn", "panel/open")
        farm.command("Barn", "panel/enter")
        for key in ("soft3", "up"):
            farm.command("Barn", "panel/" + key)
        until(lambda: {"x": 25, "y": 16, "text": "A ->  2  -  -"} in panel(farm)["display"]["texts"])
        d = panel(farm)["display"]
        assert (d["width"], d["height"]) == (128, 64) and {"x": 0, "y": 0, "width": 127, "height": 12} in d["frames"]
        assert d["inverted"] == [{"x": 19, "y": 16, "width": 36, "height": 8}, {"x": 67, "y": 16, "width": 42, "height": 8}], d["inverted"]   # but for the field
        assert d["pictures"] == [{"x": 123, "y": 15, "number": 71}]


def test_its_own_routes():
    def steps(farm, query=""):
        return farm.call("GET", "/api/machines/Barn/routes/steps" + query)

    def pressed():
        return Air.robot.pages.entered + [k for k in Air.robot.pressed if k.startswith("soft")]

    with barn(schedule=True) as farm:
        assert "steps" in farm.machine("Barn")["can"] and steps(farm)["routes"] == [] and Air.tries == 0   # a look reads nothing
        assert farm.call("POST", "/api/machines/Barn/routes/steps/read?wait=0", {"routes": [2]})["done"] is None
        first = steps(farm, f"?wait=60&tag={steps(farm)['tag']}")   # as soon as it was read
        assert [r["number"] for r in first["routes"]] == [2]
        until(lambda: not farm.machine("Barn")["running"], 20)
        m = farm.machine("Barn")
        assert m["lastCommand"]["done"] == "read" and m["driving"]["schedule"] is True, m["lastCommand"]
        two = first["routes"][0]["steps"]
        assert [s["kind"] for s in two] == ["water", "alongWall", "corner", "straight", "corner", "charger"], two
        assert two[1] == {"type": "ULTRA_L_DST", "kind": "alongWall", "side": "left", "distance": 12.0, "untilBump": False, "angle": None, "radius": None, "wall": 1.0, "gyro": None, "back": None}
        assert two[2]["angle"] == 180 and two[2]["back"] == 0 and two[3]["distance"] is None and two[0]["back"] == 0.5   # "Rit : e": it does not tell
        until(lambda: not connected())
        assert Air.robot.mode == "home" and Air.robot.schedule and pressed() == [], pressed()   # nothing was changed
        assert refused(farm.call, "POST", "/api/machines/Barn/routes/steps/read", {"routes": [0]}) == "badRequest"
    memory = links.kept("discovery " + ADDRESS)["memory"]
    with barn(memory=memory, schedule=False) as farm:   # all of them, with one that it does not have any more
        assert [r["number"] for r in steps(farm)["routes"]] == [2]
        Air.robot.pages.steps = {route: Air.robot.pages.steps[4] for route in (3, 4)}
        farm.call("POST", "/api/machines/Barn/routes/steps/read?wait=0")
        until(lambda: farm.machine("Barn")["lastCommand"], 58)
        assert farm.machine("Barn")["lastCommand"]["done"] == "read", farm.machine("Barn")["lastCommand"]
        assert [(r["number"], len(r["steps"])) for r in steps(farm)["routes"]] == [(3, 2), (4, 2)] and pressed() == []
        assert Air.robot.mode == "home" and not Air.robot.schedule
        assert Air.robot.pressed.count("enter") == 3 + 2 * (2 + 1) + 1, Air.robot.pressed   # through the menus once: from a route back to the list of them


def test_its_own_routes_in_every_language():
    water, wall = dict(kind="water", side="left", distance=0.0, back=0.5), dict(kind="followWall", side="left", distance=20.0)
    corner, straight, charger = dict(kind="corner", angle=90.0, radius=0.0, back=0.0), dict(kind="straight", distance=3.0, gyro=0.0), dict(kind="charger")
    one = [water, wall, corner, straight, corner, {**wall, "untilBump": True}, corner, straight, corner, charger]
    two = [water, dict(kind="alongWall", side="left", distance=12.0, wall=1.0), {**corner, "angle": 180.0}, dict(kind="straight"), {**corner, "angle": 180.0}, charger]
    none = dict(side=None, distance=None, untilBump=False, angle=None, radius=None, wall=None, gyro=None, back=None)
    for lang, route, steps in ("en", 2, two), ("xx", 1, [{**step, "side": None} for step in one]):   # nobody knows left from right in xx
        with barn(lang=lang, schedule=True, slow=lang == "en") as farm:
            farm.call("POST", "/api/machines/Barn/routes/steps/read?wait=0", {"routes": [route]})
            until(lambda: farm.machine("Barn")["lastCommand"], 58)
            assert farm.machine("Barn")["lastCommand"]["done"] == "read", farm.machine("Barn")["lastCommand"]
            read, = farm.call("GET", "/api/machines/Barn/routes/steps")["routes"]
            names = [name for name, _ in Air.robot.pages.steps[route]]
            assert read == {"number": route, "steps": [{"type": name, **none, **step} for name, step in zip(names, steps, strict=True)]}, (lang, read)
            until(lambda: not connected())
            assert Air.robot.mode == "home" and Air.robot.schedule and Air.robot.pages.entered == []


def test_the_sides_of_its_own_routes():
    with barn(schedule=True) as farm:
        left, right = ("Links", "Left", "Gauche", "Sinistra", "Izquierda"), ("Rechts", "Right", "Droite", "Destra", "Derecha")
        Air.robot.pages.steps = {1: [("WANDVOLG_DST", dict(side=side, run="15.25")) for side in left + right] + [("WACHTTIJD", dict(run="5")), ("LADER_DRIVE", {})]}
        farm.call("POST", "/api/machines/Barn/routes/steps/read?wait=0", {"routes": [1]})
        until(lambda: farm.machine("Barn")["lastCommand"], 58)
        assert farm.machine("Barn")["lastCommand"]["done"] == "read", farm.machine("Barn")["lastCommand"]
        route, = farm.call("GET", "/api/machines/Barn/routes/steps")["routes"]
        assert [(s["kind"], s["side"], s["distance"]) for s in route["steps"]] == [
            *[("followWall", "left", 15.25)] * 5, *[("followWall", "right", 15.25)] * 5, ("other", None, None), ("charger", None, None)], route


def test_its_own_routes_are_not_read():
    with barn(next_run="20:24:00") as farm:
        assert refused(farm.command, "Barn", "routes/steps/read") == "busy" and Air.robot.pressed == []
    with barn(next_run="20:27:23", schedule=True) as farm:   # a run begins soon once the first of them was read: the rest is for later
        assert refused(farm.command, "Barn", "routes/steps/read", {"routes": [4, 1]}) == "busy"
        assert [r["number"] for r in farm.call("GET", "/api/machines/Barn/routes/steps")["routes"]] == [4] and Air.robot.mode == "home" and Air.robot.schedule
    with barn(schedule=True) as farm:   # a menu that is not as it should be: whatever that row is, nothing is done there
        Air.robot.pages.t["items"] = Air.robot.pages.t["items"][1:]
        assert refused(farm.command, "Barn", "routes/steps/read") == "unexpected"
        until(lambda: not connected())
        assert Air.robot.mode == "home" and Air.robot.schedule and Air.robot.pages.entered == [] and not [k for k in Air.robot.pressed if k.startswith("soft")]
    with barn(schedule=True) as farm:   # called off halfway: as it was found
        farm.call("POST", "/api/machines/Barn/routes/steps/read?wait=0", {"routes": [4]})
        until(lambda: Air.robot.pages.at == "step", 20)
        farm.command("Barn", "cancel")
        until(lambda: farm.machine("Barn")["lastCommand"], 20)
        assert farm.machine("Barn")["lastCommand"]["error"] == "cancelled" and Air.robot.mode == "home" and Air.robot.schedule
        farm.call("POST", "/api/machines/Barn/routes/steps/read?wait=0", {"routes": [4]})
        until(lambda: Air.robot.mode == "pages" and Air.robot.pages.at == "steps", 20)
        Air.link.drop()   # the line is gone in the middle of it: the next connection puts it back
        until(lambda: Air.robot.mode == "home" and Air.robot.schedule, 30)
        assert Air.robot.pages.entered == []


def change(farm, route, step, before, to, wait=False):
    """Another distance for that step. What became of it, and what the simulated robot has for that step then."""
    farm.call("POST", "/api/machines/Barn/routes/steps/change?wait=0", {"route": route, "step": step, "from": before, "distance": to})
    if wait:
        return None
    last = until(lambda: not farm.machine("Barn")["running"] and farm.machine("Barn")["lastCommand"], 58)
    until(lambda: not connected())
    assert Air.robot.mode == "home" and Air.robot.schedule, Air.robot.mode   # as it was found, however it went
    return last["done"] or last["error"], Air.robot.pages.steps[route][step - 1][1]


def changed(route, step, before, to, becomes, pressed, **robot):
    """[pressed]: the keys on the page of the step."""
    pages = robot.pop("pages", {})
    with barn(schedule=True, **robot) as farm:
        vars(Air.robot.pages).update(pages)
        others = {**Air.robot.pages.steps, route: [s for i, s in enumerate(Air.robot.pages.steps[route]) if i != step - 1]}
        values = Air.robot.pages.steps[route][step - 1][1]
        assert change(farm, route, step, before, to) == ("changed", {**values, "run": becomes}), Air.robot.pages.steps[route][step - 1]
        assert Air.robot.pages.entered == pressed, Air.robot.pages.entered
        assert {**Air.robot.pages.steps, route: [s for i, s in enumerate(Air.robot.pages.steps[route]) if i != step - 1]} == others
        read, = farm.call("GET", "/api/machines/Barn/routes/steps")["routes"]   # the route was read after it
        assert read["number"] == route and len(read["steps"]) == len(others[route]) + 1 and read["steps"][step - 1]["distance"] == float(becomes)
        m = farm.machine("Barn")
        assert m["driving"]["schedule"] is True and "change" in m["can"]


def test_a_step_is_changed():
    changed(1, 4, 3, 2.95, "2.95", ["down"] * 5)


def test_a_step_is_changed_where_the_robot_asks_at_once():   # with three answers, and after a key that it missed
    changed(2, 2, 12, 12.1, "12.10", ["soft3", "soft3", "up", "up"], lang="xx", slow=True, pages=dict(asks="step", answers=3, press_by=Decimal("0.05"), missed=1))


def test_a_step_is_changed_as_near_as_it_goes():   # by a robot that does not ask, and with a list of steps that looks like a question
    changed(1, 2, 20, 19.88, "19.90", ["down"] * 2, lang="en", pages=dict(asks=None, press_by=Decimal("0.05"), inserts="+"))


def test_another_step_is_not_changed():
    with barn(schedule=True) as farm:
        steps = Air.robot.pages.steps
        assert change(farm, 1, 4, 3.5, 3.4)[0] == "unexpected"      # it goes 3 meters
        assert change(farm, 1, 3, 3, 2.9)[0] == "unexpected"        # a corner
        assert change(farm, 4, 2, 3, 2.9)[0] == "unexpected"        # the charger, that is never opened
        assert Air.robot.pages.steps is steps and Air.robot.pages.entered == [] and not [k for k in Air.robot.pressed if k.startswith("soft")]


def test_what_is_no_change():
    with barn(schedule=True) as farm:
        for body in {}, {"route": 1, "step": 4, "distance": 2.9}, {"route": 1, "step": 4, "from": 3, "distance": 3}, {"route": 1, "step": 0, "from": 3, "distance": 2.9}, \
                {"route": 1.5, "step": 4, "from": 3, "distance": 2.9}, {"route": 1, "step": 4, "from": 3, "distance": 1.9}, {"route": 1, "step": 4, "from": 0.5, "distance": -0.1}:
            assert refused(farm.call, "POST", "/api/machines/Barn/routes/steps/change", body) == "badRequest", body
        assert Air.tries == 0
    for robot in dict(next_run="20:24:00"), dict(mode="driving", step=3):
        with barn(**robot) as farm:
            assert refused(farm.command, "Barn", "routes/steps/change", {"route": 1, "step": 4, "from": 3, "distance": 2.9}) == "busy" and Air.robot.pressed == []


def test_a_change_that_does_not_go():
    for pages, error in (dict(press_by=Decimal("0.25")), "unexpected"), (dict(missed=99), "unexpected"), (dict(forgets=True), "unexpected"):   # too large a press; no key does anything; it did not keep it
        with barn(schedule=True) as farm:
            vars(Air.robot.pages).update(pages)
            assert change(farm, 4, 1, 8, 7.9) == (error, {"side": "right", "run": "8.00"}), pages


def test_a_change_that_breaks_off():
    with barn(schedule=True) as farm:
        change(farm, 4, 1, 8, 7.2, wait=True)
        until(lambda: Air.robot.pages.entered.count("down") > 3, 30)
        assert refused(farm.command, "Barn", "cancel") == "busy"   # too late for that
        Air.link.drop()   # the next connection finds the page of that step, and answers no
        until(lambda: Air.robot.mode == "home" and Air.robot.schedule, 30)
        assert Air.robot.pages.steps[4][0][1]["run"] == "8.00" and Air.robot.pressed.count("soft3") == 1 and "soft1" not in Air.robot.pressed
    with barn(schedule=True) as farm:
        change(farm, 4, 1, 8, 7.9, wait=True)
        until(lambda: Air.robot.mode == "pages", 20)
        farm.command("Barn", "cancel")
        until(lambda: farm.machine("Barn")["lastCommand"], 20)
        assert farm.machine("Barn")["lastCommand"]["error"] == "cancelled" and Air.robot.mode == "home" and Air.robot.schedule and Air.robot.pages.entered == []


def test_the_step_it_is_at():
    for lang in "nl", "en", "xx":
        with barn(mode="driving", step=3, lang=lang) as farm:
            m = farm.command("Barn", "refresh")
            assert m["state"] == "working" and m["driving"]["route"] == "1" and m["driving"]["step"] == 3 and m["stateRaw"] == Air.robot.pages.steps[1][2][0], m


def test_how_long_a_step_takes():
    def driving(step):
        until(lambda: farm.machine("Barn")["driving"]["step"] == step, 20)
        return farm.machine("Barn")["driving"]

    def look():   # somebody looks at the panel: as long as that is so it is seen where it is
        while not over.wait(1):
            panel(farm)

    over = threading.Event()
    with barn(schedule=False, step_s=1, clock=time.time) as farm:
        farm.command("Barn", "panel/open")
        threading.Thread(target=look, daemon=True).start()
        farm.call("POST", "/api/machines/Barn/routes/steps/read?wait=0", {"routes": [1]})
        until(lambda: farm.machine("Barn")["lastCommand"]["what"] == "routes/steps/read", 58)
        farm.start("Barn", "A")
        d = driving(5)
        assert d["stepTakes"] == 1 + 90 / 20, d   # a corner, by what is known of any robot
        since = datetime.fromisoformat(d["stepSince"])
        d = driving(6)
        assert 0.6 < (datetime.fromisoformat(d["stepSince"]) - since).total_seconds() < 1.6, d
        until(lambda: farm.machine("Barn")["state"] == "idle", 20)
        assert farm.machine("Barn")["driving"]["stepSince"] is None and farm.machine("Barn")["driving"]["stepTakes"] is None
        over.set()
    memory = links.kept("discovery " + ADDRESS)["memory"]
    its, = memory["took"]
    assert its["number"] == 1 and [s["times"] for s in its["steps"]][4:9] == [1] * 5, its   # each that was seen to begin and to end
    assert all(600 < s["ms"] < 1600 for s in its["steps"][4:9]), its
    with barn(memory=memory, mode="driving", step=5) as farm:   # the next time it is known, but not how long it is at it already
        d = farm.command("Barn", "refresh")["driving"]
        assert 0.6 < d["stepTakes"] < 1.6 and d["stepSince"] is None, d
    memory["steps"][0]["steps"] = memory["steps"][0]["steps"][:4]
    with barn(memory=memory, mode="driving", step=5) as farm:   # a step that its route does not have
        assert farm.command("Barn", "refresh")["driving"]["stepTakes"] is None


def test_a_step_that_was_not_seen_to_end():
    with barn(memory={**KNOWN, "steps": [{"number": 1, "steps": [{"kind": "straight", "distance": 4}] * 6}]}, mode="driving", step=3) as farm:
        def driving(step):   # it is there now, and somebody looks at the panel
            Air.robot.step = step
            Air.robot.draw()
            until(lambda: panel(farm) and farm.machine("Barn")["driving"]["step"] == step)
            return farm.machine("Barn")["driving"]
        farm.command("Barn", "panel/open")
        assert driving(3)["stepSince"] is None and driving(4)["stepSince"]
        until(lambda: not connected(), 20)   # nobody looks any more
        d = farm.machine("Barn")["driving"]
        assert d["step"] == 4 and d["stepSince"] is None, d
        Air.robot.step = 5
        d = farm.command("Barn", "refresh")["driving"]
        assert d["step"] == 5 and d["stepSince"] is None and d["stepTakes"] == 1 + 4 / 0.2, d
        until(lambda: not connected())
        assert "took" not in links.kept("discovery " + ADDRESS)["memory"]


def test_a_robot_that_was_started_again():
    def notes(farm):
        return [e["message"] for e in farm.call("GET", "/api/sources/discovery/log")["entries"] if e["kind"] == "note"]

    seen = {"lasting": KNOWN["lasting"], "seen": {"number": 10}}
    with barn(memory=seen) as farm:   # it is at 10
        farm.command("Barn", "refresh")
        assert notes(farm) == []
    with barn(memory={**seen, "seen": {"number": 63}}) as farm:
        farm.command("Barn", "refresh")
        farm.command("Barn", "refresh")
        assert len(notes(farm)) == 1 and "began anew" in notes(farm)[0], notes(farm)
    with barn(mode="gyro") as farm:   # it is starting: only Esc, as on any page that is not known
        farm.command("Barn", "panel/open")
        assert "Calibrate Gyro" in panel(farm)["screen"] and panel(farm)["display"]["pictures"] == [{"x": 54, "y": 38, "number": 93}]
        assert farm.machine("Barn")["state"] == "unknown" and set(Air.robot.pressed) <= {"back"}


def test_a_run_of_its_schedule():
    with barn(step=4) as farm:   # it stays on its home screen, where the same keys would do something else
        m = farm.command("Barn", "refresh")
        assert m["state"] == "working" and (m["driving"]["route"], m["driving"]["step"]) == ("1", 4), m
        for what in "routes/A/start", "routes/A/button", "routes/read", "routes/steps/read", "schedule/off", "manual/on", "stop":
            assert refused(farm.command, "Barn", what) == "busy", what
        until(lambda: not connected())
        assert Air.robot.pressed == [] and Air.robot.schedule
    with barn(step=4, schedule=False) as farm:   # one that was broken off: that may be left of it
        assert farm.command("Barn", "refresh")["state"] == "idle" and farm.start("Barn", "A")["state"] == "working"


def test_by_hand():
    with barn(schedule=True) as farm:
        assert "manual" in farm.machine("Barn")["can"]
        assert farm.command("Barn", "manual/on") and Air.robot.mode == "manual" and not Air.robot.schedule
        before = panel(farm)["manual"]
        assert before and panel(farm)["charger"] is None
        farm.command("Barn", "panel/soft1")
        until(lambda: panel(farm)["manual"]["left"] is not before["left"])
        farm.command("Barn", "panel/startStop/down")
        until(lambda: Air.robot.drive_events)
        farm.command("Barn", "panel/startStop/up")
        farm.command("Barn", "manual/charger")
        until(lambda: panel(farm)["charger"] and not panel(farm)["manual"])
        t = time.monotonic()
        farm.command("Barn", "manual/off")   # and not: when nobody asks for the panel any more
        assert time.monotonic() - t < 2 and panel(farm)["state"] == "closed"   # screen by screen, without a wait for one that does not come
        until(lambda: not connected())
        assert Air.robot.mode == "home" and Air.robot.schedule
    with barn(mode="driving") as farm:
        assert refused(farm.command, "Barn", "manual/on") == "busy" and Air.robot.pressed == []


def test_a_look_leaves_whoever_stands_there_alone():
    with barn(mode="menu") as farm:
        farm.command("Barn", "refresh")
        until(lambda: not connected())
        assert Air.robot.pressed == [] and Air.robot.mode == "menu"


def test_leaving_puts_it_back():
    farm = barn(schedule=True)
    farm.command("Barn", "panel/open")
    farm.command("Barn", "panel/startStop")
    assert not Air.robot.schedule
    farm.close()   # the program ends with the panel open
    assert Air.robot.schedule and not Air.link._open


def test_read_by_itself():
    Air.robot, Air.tries, Air.refuse = FakeRobot(), 0, 0
    with Farm([{"driver": "discovery", "password": "4321", "memory": KNOWN}]) as farm:   # any robot in reach, every quarter
        m, = farm.machines()
        assert (m["id"], m["name"]) == ("discovery", "Lely Discovery") and m["state"] == "idle" and Air.tries == 1 and Air.line["address"] is None
        assert farm.sources()[0]["reads"]["machines"]["updated"]
    with Farm([{"driver": "discovery", "id": "r1"}], refresh=0) as farm:
        assert refused(farm.command, "r1", "routes/E/start") == refused(farm.command, "r1", "fly") == "notFound" and Air.tries == 1


def test_a_run_is_followed():
    path = [[20, 25, 1, True, True], [22, 0, 2, True, False], [23, 0, 2, True, True]]   # that of 22:00 is off
    with by_itself(clock=Clock.time, path=path, step_s=36) as (farm, later):
        assert farm.machine("Barn")["driving"]["nextRun"] == "20:25"
        m = later(3 * 60 + 42, 0)
        assert m["driving"] == {**m["driving"], "schedule": True, "nextRun": None, "nextRunAt": None}   # that is over
        m = later(60, 1)
        assert m["state"] == "working" and m["driving"]["route"] == "1" and m["driving"]["step"] >= 2   # a minute after it was due
        later(110, 0)
        assert later(11, 1)["state"] == "working"   # every two minutes while it drives
        Air.refuse = 3
        assert later(121, 3)["state"] == "working"   # also when it was out of reach
        m = later(121, 1)
        assert m["state"] == "idle" and m["driving"]["schedule"] and m["driving"]["nextRun"] == "23:00"
        assert [(run.route, run.end - run.begin) for run in Air.robot.driven] == [(1, 360)]
        later(121, 0)
        later(780, 1)   # every quarter again
        farm.start("Barn", "A")
        until(lambda: not connected())
        later(121, 1)   # one that was started here, too
        Air.refuse = 99
        later(1801, 3)   # and not for ever
        later(121, 0)


def test_what_is_not_followed():
    with by_itself(next_run="20:25:00", schedule=False) as (farm, later):   # it will not drive
        assert later(3 * 60 + 42, 0)["driving"]["nextRun"] is None
        later(121, 0)
    with by_itself(pin="0000", mode="driving") as (farm, later):   # again and again would lock it
        later(121, 0)
        later(780, 1)


class Day:
    """A robot with a clock, and an Agrigate next to it that reads it by itself: its hours pass in seconds."""

    def __init__(self, *path, at=1_798_000_000, source={}, **settings):
        self.at, self.off, self.away = at, 0, False   # off: so far is Agrigate's clock from the right time
        self.robot = FakeRobot(lambda data: self.line and self.farm.received(self.now(), data), clock=lambda: self.at, path=path)
        self.begin, self.settings, self.source, self.line = at - self.robot.now(), settings, {"driver": "discovery", "password": "4321", "name": "Barn", "memory": KNOWN, **source}, False
        self.start()

    def start(self):
        """Its program starts, again."""
        self.farm, self.line, self.told = Bench(self.source, refreshSeconds=300, **self.settings), False, []

    def now(self):
        return round((self.at + self.off) * 1000)

    def until(self, hour, minute):
        while self.robot.now() < hour * 3600 + minute * 60:
            for task in self.farm.tasks(self.now()):
                what = task.pop("do")
                if what == "open" and self.away:
                    self.farm.closed(self.now(), "no connection")
                elif what == "open":
                    self.line = True
                    lib().agrigate_opened(self.farm.farm, 0, self.now())
                elif what == "close":
                    self.line = False
                elif what == "send":
                    self.robot.write(bytes.fromhex(task["hex"]))
                elif what == "run":
                    self.told.append(task["run"])
                else:   # to keep, or to store
                    self.source.update(task)
            time.sleep(0.01 if self.line else 0)
            self.at += 0.01 if self.line else 10

    def runs(self, period=""):
        return self.farm.get("/api/machines/Barn/runs" + period)["runs"]

    def log(self, runs):
        """[runs] against what it drove: (the number, how far off its begin and its duration are, in seconds, how far they may be)."""
        drove = {d.number: d for d in self.robot.driven}
        for r in runs:
            d, begin, end = drove[r["number"]], ms(r["begin"]) / 1000 - self.begin, r["end"] and ms(r["end"]) / 1000 - self.begin
            assert r["route"] == str(d.route)
            yield r["number"], round(begin - d.begin), end and round(end - begin - (d.end - d.begin)), r["margin"]


def test_the_log_of_its_runs():
    day = Day([20, 40, 1, True, True], [22, 0, 2, True, True], [23, 15, 1, True, True])   # of 20, 12 and 20 minutes
    day.until(20, 50)
    assert day.runs() == []   # it is not over yet
    day.until(21, 20)
    day.robot.answer = "ja"
    day.robot.drive(4, day.robot.now())   # started at the robot itself, and over before the next look: only its number tells
    day.until(21, 59)
    day.away = True
    day.until(22, 13)
    day.away = False
    day.until(23, 20)
    day.farm.stop()   # and it is started again
    day.start()
    day.until(23, 45)
    (one, begin, off, margin), (two, late, wrong, unsure), (three, again, short, little) = day.log(day.runs())
    assert (one, two, three) == (11, 13, 14) and abs(begin) <= 2 and abs(late) <= 2, (begin, late)
    assert abs(off) <= margin <= 70 and abs(short) <= little <= 70, (off, margin, short, little)   # a look every two minutes
    assert abs(wrong) <= 120 and unsure > 600, (wrong, unsure)   # it was out of reach all the time: nobody saw it drive
    first, last = day.runs()[0], day.runs()[-1]
    assert day.runs("?from=" + last["begin"]) == [last] and day.runs(f"?from={first['begin']}&to={last['begin']}") == day.runs()[:-1]
    assert day.source["stored"]["runs"] == day.runs()


def test_a_log_without_the_time():
    """The buttons do not know the time after a power cut, until they are on a wifi: then it is known when the runs were."""
    day = Day([20, 40, 1, True, True], [22, 0, 2, True, True], device=True, source={"id": "robot"})
    day.off = 5000 - day.at
    day.until(22, 5)
    assert day.told == []
    day.off = 0   # while it drives, and ten seconds go by
    day.until(22, 30)
    (one, begin, off, margin), (two, late, wrong, unsure) = day.log(day.told)
    assert (one, two) == (11, 12) and max(map(abs, (begin, late))) <= 12 and abs(off) <= margin <= 70 and abs(wrong) <= unsure <= 70, (begin, off, margin, late, wrong, unsure)


if __name__ == "__main__":
    run(globals())
