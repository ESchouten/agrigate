"""Offline tests: the driver as a source of the farm, against the simulated robot (fake_robot.py).
Run: python3 drivers/discovery/tests/test_discovery.py"""
import json, os, sys, tempfile, threading, time
from datetime import datetime, timedelta
from pathlib import Path

os.environ["APPDATA"] = os.environ["XDG_CONFIG_HOME"] = tempfile.mkdtemp()
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from farm_test import Farm, FarmError, drivers, run, until
from agrigate import links
from fake_robot import FakeRobot

IMAGES = {"image": "444953303031385434"}   # its images are known: the first connection is short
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
        try:
            Air.robot.write(data).send(None)
        except StopIteration:
            pass

    def drop(self):
        self._open = False
        self._source.closed("the connection dropped")

    def close(self):
        self._open = False


links.LINES["bluetooth"] = Air


def barn(memory=IMAGES, pin="4321", refuse=0, **robot):
    """A farm with a (simulated) robot, not read by itself: not connected until it is told something."""
    Air.robot, Air.tries, Air.refuse = FakeRobot(**robot), 0, refuse
    return Farm([{"driver": "discovery", "address": ADDRESS, "password": pin, "name": "Barn", "memory": memory, "routes": {"A": "Feed alley"}}], refresh=0)


def refused(call, *args, **kw):
    try:
        call(*args, **kw)
    except FarmError as e:
        return e.error
    raise AssertionError("not refused")


def connected(farm):
    return Air.link._open


def test_what_it_shows():
    with barn() as farm:
        before = farm.machine("Barn")
        assert before["id"] == ADDRESS and before["kind"] == "manureRobot" and not before["online"] and before["updated"] is None and Air.tries == 0
        assert before["cleaning"]["schedule"] is None and before["cleaning"]["routes"][0] == {"id": "A", "name": "Feed alley", "runs": None}
        m = farm.command("Barn", "refresh")
        assert m["online"] and m["updated"] and m["state"] == "idle" and "start" in m["can"] and m["running"] is None
        assert m["cleaning"]["schedule"] is True and m["cleaning"]["nextRun"] == "21:00" and m["cleaning"]["batteryVolt"] == 13.5
        wait = datetime.fromisoformat(m["cleaning"]["nextRunAt"]) - datetime.fromisoformat(m["updated"])
        assert wait == timedelta(minutes=38, seconds=41)   # its clock says 20:21:19
        assert m["cleaning"]["route"] is None and m["cleaning"]["asks"] is None
        until(lambda: not connected(farm))   # let go at once: it takes one connection at a time
        assert Air.robot.pressed == [] and farm.events()["events"] == []   # what it does was not known before
    d = next(d for d in drivers() if d["id"] == "discovery")
    assert d["over"] == "bluetooth" and d["bluetooth"]["prefix"] == "00:12:ff" and d["bluetooth"]["ble"]["rx"] and Air.line["ble"] == d["bluetooth"]["ble"]


def test_a_route_and_the_schedule_is_put_back():
    with barn(planning=True) as farm:
        m = farm.start("Barn", "C")
        assert m["state"] == "working" and m["cleaning"]["schedule"] is True and m["cleaning"]["route"]   # it comes back on after the route
        until(lambda: not connected(farm))
        assert Air.robot.mode == "driving" and Air.robot.sel == 2 and Air.robot.answer == "ja"
    with barn(planning=False) as farm:
        assert farm.start("Barn", "b")["cleaning"]["schedule"] is False
        assert Air.robot.sel == 1 and Air.robot.answer == "nee" and "start_stop" not in Air.robot.pressed[:1]


def test_a_check_starts_nothing():
    with barn(planning=True) as farm:
        assert farm.start("Barn", "D", check=True)["state"] == "idle"
        assert Air.robot.mode == "home" and Air.robot.planning is True and Air.robot.answer is None


def test_its_routes():
    with barn(planning=True) as farm:
        m = farm.command("Barn", "routes/read")
        assert [r["runs"] for r in m["cleaning"]["routes"]] == ["1", "2 3", "1 2 3", "4"] and m["cleaning"]["schedule"] is True
        until(lambda: not connected(farm))
    kept = links.kept("discovery " + ADDRESS)["memory"]   # for the next time, with what it showed last
    with barn(memory=kept) as farm:
        m = farm.machine("Barn")
        assert m["cleaning"]["routes"][2]["runs"] == "1 2 3" and m["cleaning"]["schedule"] is True and m["cleaning"]["nextRun"] == "21:00" and m["updated"] and not m["online"]


def test_the_schedule():
    with barn(planning=True) as farm:
        assert farm.schedule("Barn", False)["cleaning"]["schedule"] is False
        until(lambda: not connected(farm))
        assert Air.robot.planning is False   # stays as it was asked
        assert farm.schedule("Barn", True)["cleaning"]["schedule"] is True and Air.robot.planning is True


def test_while_it_drives_a_start_presses_nothing():
    with barn(mode="driving") as farm:
        assert refused(farm.start, "Barn", "A") == "busy" and Air.robot.pressed == [] and Air.robot.mode == "driving"
        assert farm.machine("Barn")["state"] == "working"


def test_a_stop_and_the_robots_question():
    with barn(mode="driving") as farm:
        m = farm.stop("Barn")
        assert m["state"] == "assistance" and m["cleaning"]["asks"] == "finishRoute" and Air.robot.pressed == ["start_stop"]   # never Yes: that drives on
        tries = Air.tries
        assert connected(farm) and farm.answer("Barn", True)["state"] == "working" and Air.tries == tries   # it waited for the answer
        farm.stop("Barn")
        m = farm.answer("Barn", False)
        assert m["cleaning"]["asks"] is None and Air.robot.mode != "driving"
        assert refused(farm.answer, "Barn", True) == "busy" and refused(farm.stop, "Barn") == "busy"
        assert [e["state"] for e in farm.events()["events"]][:2] == ["assistance", "working"]


def test_a_routes_button_stops_a_route():
    with barn(mode="driving") as farm:
        said = farm.call("POST", "/api/machines/Barn/routes/B/button")
        assert said["done"] == "stopped" and said["machine"]["cleaning"]["asks"] == "finishRoute" and Air.robot.pressed == ["start_stop"]
        assert farm.call("POST", "/api/machines/Barn/routes/B/button")["done"] == "stopped" and Air.robot.pressed == ["start_stop"]   # the question is the user's
    with barn() as farm:
        assert farm.call("POST", "/api/machines/Barn/routes/B/button")["done"] == "started"


def test_a_route_that_is_cancelled():
    with barn(planning=True, slow=True) as farm:
        threading.Timer(0.5, farm.command, ("Barn", "cancel")).start()
        assert refused(farm.start, "Barn", "B") == "cancelled" and Air.robot.mode == "home" and Air.robot.planning is True
        assert refused(farm.command, "Barn", "cancel") == "busy"
        threading.Timer(0.5, farm.command, ("Barn", "stop")).start()   # a stop calls off what did not start yet
        assert refused(farm.start, "Barn", "B") == "cancelled" and Air.robot.mode == "home"


def test_a_command_as_it_goes():
    with barn(planning=True, slow=True) as farm:
        said = farm.call("POST", "/api/machines/Barn/routes/C/start?wait=0")   # does not wait
        assert said["done"] is None
        steps, m = [], said["machine"]
        until(lambda: farm.machine("Barn")["running"])
        while (m := farm.call("GET", f"/api/machines/Barn?wait=10&tag={m['tag']}"))["running"]:
            assert m["running"]["what"] == "routes/C/start"
            steps = m["running"]["steps"]
        assert steps[:7] == ["linked", "loggedIn", "ready", "scheduleOff", "menu", "selected", "startPressed"], steps   # "answered", and it is done
        assert m["state"] == "working"


def test_the_first_connection_takes_its_images():
    with barn(memory=None, version=b"DIS0020T1") as farm:
        assert farm.command("Barn", "refresh")["online"] and Air.robot.images_sent == 52
        until(lambda: not connected(farm))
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
    with barn(refuse=9) as farm:
        assert refused(farm.command, "Barn", "refresh") == "unreachable" and Air.tries == 3
        assert farm.sources()[0]["message"] == "Connection failed."


def test_a_lost_connection_is_made_good():
    with barn(planning=True, slow=True) as farm:
        robot, start = Air.robot, threading.Thread(target=refused, args=(farm.start, "Barn", "A"))
        start.start()
        until(lambda: not robot.planning)   # off for the start
        Air.link.drop()
        start.join()
        until(lambda: robot.planning)       # another connection, without being asked
        until(lambda: not connected(farm))
        assert robot.mode == "home" and Air.tries == 2


def test_what_the_robot_is_owed_is_paid_back():
    with barn(planning=True) as farm:
        farm.call("GET", "/api/machines/Barn/panel")
        until(lambda: farm.call("GET", "/api/machines/Barn/panel")["connected"])
        farm.command("Barn", "panel/startStop")   # the schedule off by hand on the panel
        assert not Air.robot.planning
        robot = Air.robot
        Air.refuse = 99
        Air.link.drop()   # before it could be put back
        until(lambda: links.kept("discovery " + ADDRESS)["memory"].get("owedPlanning"))
    owed = links.kept("discovery " + ADDRESS)["memory"]
    for memory, paid in (({**owed, "owedAt": owed["owedAt"] - 7 * 3600 * 1000}, False), (owed, True)):
        with barn(memory=memory) as farm:   # 7 hours later it is forgotten: someone may have meant it
            Air.robot = robot
            assert farm.command("Barn", "refresh")["cleaning"]["schedule"] is paid and robot.planning is paid
    assert "owedPlanning" not in links.kept("discovery " + ADDRESS)["memory"]


def test_the_panel():
    with barn(mode="manual", planning=False) as farm:
        assert refused(farm.command, "Barn", "panel/up") == "busy"   # not open
        p = farm.call("GET", "/api/machines/Barn/panel")
        assert not p["connected"] and p["screen"] is None and "startStop" in p["keys"]
        while not p["connected"]:
            p = farm.call("GET", f"/api/machines/Barn/panel?wait=10&tag={p['tag']}")   # as soon as it shows something else
        assert "HANDBEDIENING" in p["screen"] and p["manual"] == {"left": False, "right": False, "forward": True} and p["charger"] is None
        farm.command("Barn", "panel/soft1")
        p = until(lambda: (q := farm.call("GET", "/api/machines/Barn/panel"))["manual"]["left"] and q)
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
        until(lambda: not connected(farm))   # nobody looks any more


def test_by_hand():
    with barn(planning=True) as farm:
        assert "manual" in farm.machine("Barn")["can"]
        panel = lambda: farm.call("GET", "/api/machines/Barn/panel")
        assert farm.command("Barn", "manual/on") and Air.robot.mode == "manual" and not Air.robot.planning
        before = panel()["manual"]
        assert before and panel()["charger"] is None
        farm.command("Barn", "panel/soft1")
        until(lambda: panel()["manual"]["left"] is not before["left"])
        farm.command("Barn", "panel/startStop/down")
        until(lambda: Air.robot.drive_events)
        farm.command("Barn", "panel/startStop/up")
        farm.command("Barn", "manual/charger")
        until(lambda: panel()["charger"] and not panel()["manual"])
        t = time.monotonic()
        farm.command("Barn", "manual/off")   # and not: when nobody asks for the panel any more
        assert time.monotonic() - t < 2   # screen by screen, without a wait for one that does not come
        until(lambda: not connected(farm))
        assert Air.robot.mode == "home" and Air.robot.planning
    with barn(mode="driving") as farm:
        assert refused(farm.command, "Barn", "manual/on") == "busy" and Air.robot.pressed == []


def test_a_look_leaves_whoever_stands_there_alone():
    with barn(mode="menu") as farm:
        farm.command("Barn", "refresh")
        until(lambda: not connected(farm))
        assert Air.robot.pressed == [] and Air.robot.mode == "menu"


def test_leaving_puts_it_back():
    farm = barn(planning=True)
    farm.call("GET", "/api/machines/Barn/panel")
    until(lambda: farm.call("GET", "/api/machines/Barn/panel")["connected"])
    farm.command("Barn", "panel/startStop")
    assert not Air.robot.planning
    farm.close()   # the program ends with the panel open
    assert Air.robot.planning and not Air.link._open


def test_read_by_itself():
    Air.robot, Air.tries, Air.refuse = FakeRobot(), 0, 0
    with Farm([{"driver": "discovery", "password": "4321", "memory": IMAGES}]) as farm:   # any robot in reach, every quarter
        m, = farm.machines()
        assert m["id"] == m["name"] == "discovery" and m["state"] == "idle" and Air.tries == 1 and Air.line["address"] is None
        assert farm.sources()[0]["reads"]["machines"]["updated"]
    with Farm([{"driver": "discovery", "id": "r1"}], refresh=0) as farm:
        assert refused(farm.command, "r1", "routes/E/start") == refused(farm.command, "r1", "fly") == "notFound" and Air.tries == 1


if __name__ == "__main__":
    run(globals())
