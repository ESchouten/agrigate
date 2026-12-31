"""The M5Stack buttons as a whole, on a computer: the firmware with a simulated robot in the air
(firmware/test_host/m5.py). A finger on the buttons, an eye on the screen, and an app on its wifi.
Run: python3 tests/test_buttons.py [part of a test's name] [--pictures FOLDER]"""
import argparse, concurrent.futures, contextlib, http.server, json, os, sys, tempfile, threading, time, traceback, urllib.error, urllib.request
from datetime import datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [os.path.join(ROOT, *p) for p in (("firmware", "test_host"), ("api",), ("python",))]
import build  # noqa: E402
from agrigate import Farm, links  # noqa: E402
from check import check  # noqa: E402
from m5 import M5, Barn, until  # noqa: E402

LEFT, MIDDLE, RIGHT = 0, 1, 2
READY = {"pin": "4321", "lang": "nl", "addr": "00:12:ff:a0:80:01", "name": "Barn"}   # set up, as after its first day
WIFI = {**READY, "wssid": "Stal", "wpass": "geheim"}


def rested(m):
    """The keys of the routes are red again: just after another screen they start nothing."""
    time.sleep(2.4)


def ready(m):
    """The robot was read, and nothing goes on."""
    m.shows("Tijdpad", "zojuist")
    until(lambda: not m.barn.line)
    rested(m)


# ---- the robot

def asked(m, *texts):
    """The question, and a second later: a press before that was still meant for the stop."""
    m.shows(*texts)
    time.sleep(1)


def test_the_home_screen():
    with M5(**READY) as m:
        m.shows("Agrigate", "Tijdpad aan", "13,5 V", "21:00 Volgende rit over 38 min", "zojuist", "A", "B", "C")   # read by itself
        until(lambda: not m.barn.line)
        assert m.barn.robot.pressed == [] and m.tell("look")["light"] > 100


def test_a_run_that_was_due():
    with M5(**READY, barn=Barn(next_run="20:21:23")) as m:   # in 4 seconds
        m.shows("20:21 Volgende rit over 0 min")
        m.shows("Tijdpad aan", "--:-- Volgende rit")   # not known until the robot is read again
        assert "over" not in " ".join(m.look())


def test_a_route():
    with M5(**READY) as m:
        robot = m.barn.robot
        ready(m)
        m.press(MIDDLE)
        m.shows("Rijdt", "Route B gestart in", "STOP")
        assert robot.mode == "driving" and robot.sel == 1 and robot.answer == "ja"
        m.press(LEFT)   # by who was still pressing to start it
        time.sleep(1)
        assert robot.mode == "driving" and m.barn.connections == 2
        m.tell(f"down {LEFT}")   # from now on any of the three stops it, before it is let go
        m.shows("Route afmaken?")
        m.tell(f"up {LEFT}")
        assert robot.stopped and robot.mode == "abort"


def test_a_route_that_was_started_elsewhere():
    with M5(**READY, barn=Barn(mode="driving", schedule=False)) as m:
        robot = m.barn.robot
        m.shows("Rijdt", "zojuist", "STOP")   # read by itself
        time.sleep(1)
        m.press(RIGHT)
        asked(m, "Route afmaken?", "Ja rijdt verder", "Later", "Nee route stopt")
        assert robot.stopped and robot.mode == "abort"
        m.press(LEFT)
        m.shows("Rijdt", "Route gaat verder", "STOP")
        assert robot.mode == "driving"
        time.sleep(1)
        m.press(LEFT)
        asked(m, "Later")
        m.press(MIDDLE)
        m.shows("Route afmaken?", "De robot wacht op antwoord", "Antwoord geven")   # it stays the person's to answer
        assert robot.mode == "abort"
        m.press(LEFT)
        asked(m, "Ja", "Nee")   # again, without a stop
        m.press(RIGHT)
        m.shows("Tijdpad uit", "Rijdt niet vanzelf", "Route afgebroken", "A")
        assert robot.mode == "home" and not robot.schedule


def test_back_pressed_once_too_often():
    with M5(**READY) as m:
        robot = m.barn.robot
        ready(m)
        m.hold(RIGHT)
        m.shows("Instellingen", "Terug")
        m.press(LEFT)
        m.press(LEFT, 0.05)   # the key of route A, by now
        m.shows("Tijdpad aan", "A", "B", "C")
        m.press(LEFT)
        time.sleep(1)
        assert robot.pressed == [] and m.barn.connections == 1
        m.hold(LEFT)   # that is no slip
        m.shows("Tijdpad uit", "Klaar in")
        m.press(LEFT)
        rested(m)
        assert robot.mode == "home"
        m.press(LEFT)
        m.shows("Route A gestart")


def test_a_stop_pressed_twice():
    with M5(**READY, barn=Barn(slow=True, mode="driving", schedule=False)) as m:
        m.shows("STOP")
        time.sleep(1)
        until(lambda: m.press(LEFT) or "Ja" in m.look())   # again and again, until the question is there, and once more
        m.press(LEFT)
        time.sleep(1)
        assert m.barn.robot.stopped and m.barn.robot.mode == "abort"   # no press took the stop back, or made it drive on
        m.press(LEFT)
        m.shows("Rijdt", "Route gaat verder")


def test_what_the_screen_did_not_know_yet():
    with M5(**READY, barn=Barn(mode="driving", schedule=False)) as m:
        m.shows("STOP")
        time.sleep(1)
        m.barn.robot.mode = "home"   # it was done
        m.press(LEFT)
        m.shows("Tijdpad uit", "Rijdt niet meer", "A")
        assert m.barn.robot.pressed == []   # stop starts nothing
    with M5(**READY, barn=Barn(mode="abort", schedule=False)) as m:
        m.shows("Antwoord geven")
        until(lambda: not m.barn.line)
        m.barn.robot.mode = "driving"   # somebody answered it on the robot itself
        m.press(LEFT)
        m.shows("Rijdt", "STOP")
        assert m.barn.robot.pressed == []


def test_any_button_cancels_before_the_start():
    with M5(**READY, barn=Barn(slow=True)) as m:
        ready(m)
        m.press(LEFT)
        until(lambda: not m.barn.robot.schedule)
        assert "Annuleren" in m.look()
        m.press(RIGHT)
        m.shows("Annuleren...")
        m.shows("Tijdpad aan", "Geannuleerd")
        assert m.barn.robot.mode == "home" and m.barn.robot.schedule


def test_the_schedule():
    with M5(**READY) as m:
        ready(m)
        m.hold(LEFT)
        m.shows("Tijdpad uit", "Rijdt niet vanzelf", "Klaar in")
        assert not m.barn.robot.schedule and "21:00" not in m.look()   # it will not
        m.hold(LEFT)
        m.shows("Tijdpad aan", "21:00", "Klaar in")
        assert m.barn.robot.schedule


def test_driving_by_hand():
    with M5(**READY) as m:
        robot = m.barn.robot
        ready(m)
        m.hold(MIDDLE)
        m.shows("Handbediening", "Zet eerst een motor aan", "Vooruit", "Rijden")
        assert robot.mode == "manual"
        m.press(LEFT)
        until(lambda: robot.left)
        m.shows("Aan motor links", "Uit motor rechts", "vast om te rijden")
        m.press(MIDDLE)
        m.shows("Achteruit")
        m.press(RIGHT)
        until(lambda: robot.right)
        assert robot.drive_events == []   # a tap does not drive
        m.tell(f"down {MIDDLE}")
        m.shows("Rijdt achteruit", "Loslaten om te stoppen")
        until(lambda: robot.drive_events.count(1) > 10)   # told again and again that it is still held
        assert robot.drive_events[0] == 0 and 7 not in robot.drive_events, robot.drive_events
        m.tell(f"up {MIDDLE}")
        until(lambda: robot.drive_events[-1] == 7, 0.3)   # at once
        m.hold(RIGHT)
        m.shows("Naar de lader", "Links lader", "13,5 V")
        assert robot.mode == "charger"
        m.press(RIGHT)
        until(lambda: robot.charger_side == "R")
        m.hold(LEFT)
        m.shows("Tijdpad aan", "Handbediening uit")
        assert robot.mode == "home" and robot.schedule


def test_a_connection_that_is_lost_while_driving():
    with M5(**READY) as m:
        ready(m)
        m.hold(MIDDLE)
        m.shows("Rijden")
        m.tell(f"down {MIDDLE}")
        m.shows("Loslaten")
        m.barn.drop()
        m.shows("Geen verbinding met de robot")
        m.tell(f"up {MIDDLE}")
        until(lambda: m.barn.robot.mode == "home" and m.barn.robot.schedule)   # put back by another connection


def test_a_robot_out_of_reach():
    with M5(**READY) as m:
        ready(m)
        m.barn.away = True
        m.press(LEFT)
        m.shows("Geen verbinding met de robot", "buiten bereik")
        m.barn.away = False
        m.press(LEFT)
        m.shows("Tijdpad aan", "Route A mislukt")
        rested(m)
        m.press(LEFT)
        m.shows("Route A gestart")
        m.barn.away = True
        time.sleep(1)
        m.press(LEFT)
        m.shows("Geen verbinding met de robot", "op de robot zelf")
        m.press(LEFT)
        m.shows("Rijdt", "Route mislukt", "STOP")   # as far as it knows


def test_a_robot_that_speaks_english():
    with M5(**READY, barn=Barn(lang="en")) as m:
        m.shows("Schedule on", "13.5 V", "21:00 Next run in 38 min", "just now")
        rested(m)
        m.press(RIGHT)
        m.shows("Driving", "Route C started in")
        assert m.settings()["lang"] == "en"
        time.sleep(1)
        m.press(RIGHT)
        asked(m, "Finish the route?", "If no, the schedule stays off.", "Later")
        m.press(RIGHT)
        m.shows("Schedule off", "Route cancelled")


# ---- set up on the device itself

def type_pin(m, digits):
    """Each digit starts at 0; the last middle press is on OK."""
    for d in digits:
        for _ in range(int(d)):
            m.press(RIGHT, 0.04)
            time.sleep(0.04)
        m.press(MIDDLE, 0.04)
        time.sleep(0.04)
    m.press(MIDDLE)


def test_the_first_time():
    with M5(lang="nl") as m:
        m.shows("Pincode van de ")
        type_pin(m, "4321")
        m.shows("Tijdpad aan")   # the strongest robot in reach, from now on this one
        kept = m.settings()
        assert kept["pin"] == "4321" and kept["addr"] == "00:12:ff:a0:80:01" and kept["name"] == "Barn"


def test_a_pin_that_is_refused():
    with M5(**{**READY, "pin": "0000"}) as m:
        until(lambda: m.barn.connections == 1 and not m.barn.line)
        rested(m)
        m.press(LEFT)
        m.shows("Geweigerd. Probeer opnieuw:")
        type_pin(m, "4321")
        m.shows("Route A gestart")


def choose(m, *titles, down=0):
    """In the menu with [titles] on it: that many lines further."""
    m.shows(*titles)
    for _ in range(down):
        m.press(RIGHT, 0.04)
        time.sleep(0.04)
    m.press(MIDDLE)


def test_which_robot():
    with M5(**READY) as m:
        ready(m)
        m.hold(RIGHT)
        choose(m, "Instellingen", "Mestrobot Barn", "Pincode ****", "Wifi niet ingesteld")
        choose(m, "De sterkste", "Barn", "Robot 80:02", down=1)   # from the one it has
        m.shows("Robot opgeslagen")
        assert m.settings()["addr"] == "00:12:ff:a0:80:02" and "seen" not in m.settings()["memory"]
        m.press(MIDDLE)
        m.shows("Instellingen", "Robot 80:02")
        m.press(LEFT)   # there is a way back
        m.shows("Tijdpad", "A")


def test_the_language():
    with M5(**READY) as m:
        ready(m)
        m.hold(RIGHT)
        choose(m, "Instellingen", "Taal Als de robot", down=4)
        choose(m, "Taal / Language", "Als de robot Nederlands", "English", down=2)
        m.shows("Settings", "Language English")
        m.press(LEFT)
        m.shows("Schedule on", "21:00 Next run in 38 min", "just now")   # whatever the robot speaks
        m.hold(RIGHT)
        choose(m, "Settings", down=4)
        choose(m, "As the robot Nederlands", down=1)
        m.shows("Instellingen", "Taal Als de robot")


def test_the_wifi_is_typed_with_three_buttons():
    state = tempfile.mkdtemp()
    with open(os.path.join(state, "wifi"), "w") as f:
        f.write("Stal:ab\nThuis:\n")
    with M5(**READY, state=state) as m:
        ready(m)
        m.hold(RIGHT)
        for password, end, down in (("a", "Wifi lukt niet", 2), ("ab", "Verbonden met Stal", 0)):
            choose(m, "Instellingen", down=down)   # it is where it was the last time
            choose(m, "Stal", "Thuis", "WPS-knop van de router")
            m.shows("Wachtwoord voor Stal")
            for letter in password:   # it is on the "a", and stays where it was
                for _ in range(ord(letter) - ord("a")):
                    m.press(RIGHT)
                    time.sleep(0.05)
                m.press(MIDDLE)
                time.sleep(0.05)
            for _ in range(5 + len(password) - 1):   # back to OK
                m.press(LEFT)
                time.sleep(0.05)
            m.press(MIDDLE)
            m.shows(end, seconds=25)
            m.press(MIDDLE)
        assert m.settings()["wssid"] == "Stal" and m.settings()["wpass"] == "ab"
        until(lambda: api(m, "GET", "/api")[0] == 200)
        choose(m, "Wifi Stal", down=1)
        m.shows("Scan dit met je telefoon", "agrigate")


def test_wps():
    state = tempfile.mkdtemp()
    with open(os.path.join(state, "wifi"), "w") as f:
        f.write("Stal:geheim\n")
    with M5(**READY, state=state) as m:
        ready(m)
        m.hold(RIGHT)
        choose(m, "Instellingen", down=2)
        choose(m, "WPS-knop van de router", down=1)
        m.shows("Druk binnen 2 minuten", "Stoppen")
        m.shows("Verbonden met Stal")
        assert m.settings()["wpass"] == "geheim"


# ---- on the wifi

def on_wifi(**more):
    state = tempfile.mkdtemp()
    with open(os.path.join(state, "wifi"), "w") as f:
        f.write("Stal:geheim\n")
    return M5(state=state, **more, **WIFI)


def api(m, method, path, pin="4321", body=None):
    """Any answer of the new API is held against its description."""
    ask = urllib.request.Request(f"http://127.0.0.1:{m.port}{path}", method=method, data=body, headers={"Authorization": "Bearer " + pin} if pin else {})
    try:
        with urllib.request.urlopen(ask, timeout=90) as r:
            status, text = r.status, r.read()
    except urllib.error.HTTPError as e:
        status, text = e.code, e.read()
    except OSError:
        return 0, None
    if path.startswith("/api/log"):
        return status, text.decode()
    answer = json.loads(text)
    if path != "/api/crash" and status != 429:
        check(method, path, status, answer)
    return status, answer


def test_the_api():
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        assert api(m, "GET", "/api")[1]["name"] == "agrigate-1a2b"
        (robot,) = api(m, "GET", "/api/machines")[1]["machines"]
        assert robot["id"] == "robot-1a2b" and robot["name"] == "Barn" and robot["driving"]["schedule"] is True and "manual" in robot["can"]
        at = "/api/machines/robot-1a2b"
        tag = api(m, "GET", at)[1]["tag"]
        # what five phones wait for, all at once, while another one starts a route
        with concurrent.futures.ThreadPoolExecutor() as phones:
            waiting = [phones.submit(api, m, "GET", f"{at}?wait=30&tag={tag}") for _ in range(5)]
            time.sleep(0.5)
            assert not any(w.done() for w in waiting)
            assert api(m, "GET", at + "?wait=30&tag=" + tag)[0] == 503   # there is always a line free for a command
            assert api(m, "GET", at)[0] == 200   # and for who does not wait
            started = phones.submit(api, m, "POST", at + "/routes/A/start")
            m.shows("Route A", "Annuleren")   # on the device too
            assert all(w.result()[1]["running"]["what"] == "routes/A/start" for w in waiting)
            status, answer = started.result()
        assert status == 200 and answer["done"] == "started" and answer["machine"]["state"] == "working"
        m.shows("Route A gestart")
        assert api(m, "POST", at + "/routes/B/start")[1]["error"] == "busy"
        m.shows("De robot is bezig")
        assert api(m, "POST", at + "/stop")[1]["machine"]["asks"] == "finishRoute"
        m.shows("Route afmaken?", "Antwoord geven")
        assert api(m, "POST", at + "/answer/no")[1]["done"] == "ended"
        m.shows("Route afgebroken")
        assert api(m, "POST", at + "/fly")[0] == 404 and api(m, "GET", "/api/nothing")[0] == 404
        log = api(m, "GET", "/api/log")[1]
        assert "robot: routes/A/start: started" in log and api(m, "GET", "/api/crash")[0] == 404
        with urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{m.port}/api/log/live", headers={"Authorization": "Bearer 4321"})) as live:
            assert b"start dev" in live.readline() + live.readline()
            api(m, "POST", at + "/schedule/on")
            until(lambda: b"robot: schedule/on: scheduleOn" in live.readline())


def test_the_app_through_the_buttons():
    """What scanning their QR code gives: a farm of an app that reaches the robot through them."""
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        with Farm([{"driver": "agrigate", "address": f"127.0.0.1:{m.port}", "password": "4321"}]) as app:
            (robot,) = app.machines()
            assert robot["name"] == "Barn" and robot["online"] and robot["driving"]["nextRun"] == "21:00"
            assert app.start(robot["id"], "A")["state"] == "working"
            m.shows("Route A gestart")
            assert app.stop("Barn")["asks"] == "finishRoute"
            m.shows("Antwoord geven")
            assert app.answer("Barn", finish=False)["asks"] is None
            app.command("Barn", "manual/on")
            assert m.barn.robot.mode == "manual" and app.panel("Barn")["state"] == "open"
            app.command("Barn", "panel/startStop/down")
            until(lambda: m.barn.robot.drive_events.count(1) > 2)
            app.command("Barn", "panel/startStop/up")
            until(lambda: m.barn.robot.drive_events[-1] == 7)
            app.command("Barn", "manual/off")
            assert m.barn.robot.mode == "home" and not m.barn.robot.schedule   # as "no" left it


def test_the_routes_for_its_map():
    """The buttons have no room for the robot's own routes: the app takes them step by step, and keeps them."""
    at, read = "/api/machines/robot-1a2b", {"what": "routes/steps/read", "done": "read", "error": None}

    def steps(routes):
        return [(r["number"], [s["kind"] for s in r["steps"]]) for r in routes]

    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        m.barn.robot.pages.steps[4][:1] *= 17   # more steps than the buttons have room for
        through = {"driver": "agrigate", "address": f"127.0.0.1:{m.port}", "password": "4321"}
        both = [(2, ["water", "alongWall", "corner", "straight", "corner", "charger"]), (4, ["followWall"] * 17 + ["charger"])]
        with Farm([{**through, "memory": {}}]) as app, Farm([{**through, "memory": {}}]) as another:
            def last():
                (robot,) = app.machines()
                return not robot["running"] and robot["lastCommand"]

            assert app.call("GET", "/api/machines/Barn/routes/steps")["routes"] == [] and "steps" in app.machine("Barn")["can"]
            app.call("POST", "/api/machines/Barn/routes/steps/read?wait=0", {"routes": [2, 4]})
            m.shows("Routes lezen", "%", "Annuleren")
            assert {k: until(last, 60)[k] for k in read} == read
            for one in app, another:   # who did not ask for it has them too
                until(lambda: steps(one.call("GET", "/api/machines/Barn/routes/steps")["routes"]) == both)
            assert m.barn.robot.mode == "home" and m.barn.robot.schedule and m.barn.robot.pages.entered == []
        with Farm([through]) as app:   # kept by the app, for the next time
            assert steps(app.call("GET", "/api/machines/Barn/routes/steps")["routes"]) == both
            app.call("POST", "/api/machines/Barn/routes/steps/change?wait=0", {"route": 4, "step": 1, "from": 8, "distance": 7.95})
            m.shows("Route aanpassen")
            until(lambda: app.call("GET", "/api/machines/Barn/routes/steps")["routes"][1]["steps"][0]["distance"] == 7.95, 60)
            until(lambda: app.machine("Barn")["lastCommand"]["done"] == "changed", 20)
            assert m.barn.robot.pages.steps[4][0][1]["run"] == "7.95" and m.barn.robot.schedule
        api(m, "POST", at + "/routes/steps/read?wait=0")   # and nobody takes them
        until(lambda: api(m, "GET", at)[1]["lastCommand"]["error"] == "unexpected", 60)
        m.shows("Het lezen is gestopt")
        assert m.barn.robot.mode == "home" and m.barn.robot.schedule


def test_how_long_its_steps_take():
    """The buttons say when they saw the robot begin a step. The app, that keeps its routes, remembers how long each took."""
    with on_wifi(barn=Barn(clock=time.time, step_s=3)) as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        steps = [{"kind": "straight", "distance": 4}] * len(m.barn.robot.pages.steps[1])
        through = {"driver": "agrigate", "address": f"127.0.0.1:{m.port}", "password": "4321", "memory": {"steps": [{"number": 1, "steps": steps}]}}
        with Farm([through]) as app:
            def at(step):
                until(lambda: app.panel("Barn") and app.machine("Barn")["driving"]["step"] >= step, 30)
                return app.machine("Barn")["driving"]

            app.start("Barn", "A")
            app.command("Barn", "panel/open")
            first = at(1)["step"]
            assert at(first + 1)["stepSince"] and at(first + 2)["stepTakes"] == 1 + 4 / 0.2   # not seen before
            until(lambda: not m.barn.line, 20)   # nobody looks any more
            until(lambda: app.machine("Barn")["driving"]["stepSince"] is None)
        its, = links.kept("agrigate " + through["address"])["memory"]["took"]
        assert [s["times"] for s in its["steps"]][first:first + 1] == [1] and all(2000 < s["ms"] < 4000 for s in its["steps"] if s["times"]), its


def test_the_log_of_its_runs():
    """The buttons keep it in their flash, a line for each run, and an app that reaches the robot through them shows it."""
    with on_wifi(barn=Barn(clock=time.time, step_s=2.5)) as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        through = {"driver": "agrigate", "address": f"127.0.0.1:{m.port}", "password": "4321"}
        with Farm([through]) as app:
            def runs(period=""):
                return app.call("GET", "/api/machines/Barn/runs" + period)["runs"]

            assert "runs" in app.machine("Barn")["can"] and runs() == []
            app.start("Barn", "B")
            until(lambda: m.barn.robot.mode == "home", 30)
            assert runs() == []   # nobody looked since
            app.command("Barn", "refresh")
            (run,) = until(runs)
            (drove,) = m.barn.robot.driven
            took = [datetime.fromisoformat(run[at]).timestamp() for at in ("begin", "end")]
            assert run["route"] == str(drove.route) and run["number"] == 11 and abs(took[1] - took[0] - (drove.end - drove.begin)) <= run["margin"] + 2, (run, drove)
            assert runs(f"?from={run['begin']}") == [run] and runs(f"?from={run['end']}") == runs(f"?to={run['begin']}") == []
            assert api(m, "GET", "/api/machines/robot-1a2b/runs?from=today")[0] == 400
        m.cut()
        until(lambda: api(m, "GET", "/api")[0] == 200)
        assert api(m, "GET", "/api/machines/robot-1a2b/runs?from=2026-12-01T00:00:00Z")[1]["runs"] == [run]


def test_their_log_in_an_app():
    """What the buttons did and where they crashed, in an app that reaches the robot through them."""
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        with Farm([{"driver": "agrigate", "address": f"127.0.0.1:{m.port}", "password": "4321"}]) as app:
            last, log = 0, ""

            def more():
                nonlocal last, log
                there = app.call("GET", f"/api/sources/agrigate/device?after={last}")
                last, log = there["last"], log + there["log"]
                return there

            until(lambda: app.sources()[0]["device"])
            until(lambda: not more()["log"])
            assert "---- start dev" in log and log.endswith("\n") and more()["crash"] is None
            m.press(LEFT)
            until(lambda: more() and "robot: routes/A/button: started" in log)
            before = log
            m.crash()
            until(lambda: api(m, "GET", "/api")[0] == 200)
            app.refresh()
            there = until(lambda: (now := more())["crash"] and now)   # it goes on where it was
            until(lambda: not more()["log"])
            assert log.startswith(before) and log.count("---- start dev") == 2 and log.count("in task loopTask at 0x400d1234") == 1
            assert there["crash"]["restarted"] and there["crash"]["text"].endswith("elf 1a2b3c4d5, backtrace: 0x400d1231 0x400d5678") and there["uptimeMs"] < 60000


def test_what_the_farm_calls_its_routes():
    """Named in an app that reaches the robot through the buttons: on their keys, and in every other app."""
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        name = lambda route, to: api(m, "POST", f"/api/machines/robot-1a2b/routes/{route}/name", body=json.dumps({"name": to}).encode())
        assert name("A", "Wachtruimte")[1]["done"] == "named"
        m.shows("A Wachtruimte", "B", "C")
        name("B", "Doorsteek naar achteren bij de melkrobot")   # as long as it can be
        name("C", "Jongvee’s stal 🐄")
        m.shows("A Wachtruimte", "B Doorsteek", "C Jongvee’s")
        assert m.barn.robot.pressed == []
        m.press(MIDDLE)
        m.shows("Doorsteek naar achteren", "Annuleren")
        m.shows("Rijdt", "Doorsteek naar", "... gestart in")
        time.sleep(1)
        m.press(LEFT)
        asked(m, "Nee")
        m.press(RIGHT)
        m.shows("Route afgebroken", "A Wachtruimte")
        m.crash()
        m.shows("A Wachtruimte", "C Jongvee’s")
        rested(m)
        m.barn.away = True
        m.press(MIDDLE)
        m.shows("Geen verbinding met de robot")
        m.barn.away = False
        m.press(LEFT)
        m.shows("Doorsteek", "... mislukt")
        name("B", "")
        name("C", "🐄")   # nothing of it can be written here
        rested(m)
        m.press(RIGHT)
        m.shows("Route C gestart in")
        (robot,) = api(m, "GET", "/api/machines")[1]["machines"]
        assert [r["name"] for r in robot["driving"]["routes"]] == ["Wachtruimte", None, "🐄", None]


def test_the_robot_goes_before_who_looks():
    """With little memory left there is no answer for an app that only looks, and there is one for a command."""
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        m.tell("free 20000")
        assert api(m, "GET", "/api/machines")[0] == 503 and "memory, wifi" in api(m, "GET", "/api/log")[1]
        assert api(m, "POST", "/api/machines/robot-1a2b/routes/A/start")[1]["done"] == "started"
        m.tell("free 60000")
        assert api(m, "GET", "/api/machines")[0] == 200


def test_the_wifi_is_lost_while_apps_wait():
    with on_wifi() as m, concurrent.futures.ThreadPoolExecutor() as phones:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        at = "/api/machines/robot-1a2b"
        tag = api(m, "GET", at)[1]["tag"]
        waiting = [phones.submit(api, m, "GET", f"{at}?wait=30&tag={tag}") for _ in range(5)]
        time.sleep(0.5)
        os.remove(os.path.join(m.folder, "wifi"))
        for w in waiting:
            assert w.result(5) == (0, None)   # hung up, not left hanging
        m.press(LEFT)
        m.shows("Route A gestart")   # the buttons need no wifi


def test_only_with_the_pin():
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        assert api(m, "GET", "/api", pin="")[0] == 401
        for _ in range(9):   # a phone with an old PIN is not a guess
            assert api(m, "GET", "/api", pin="1111")[0] == 401
        assert api(m, "GET", "/api")[0] == 200
        for wrong in range(5):
            assert api(m, "GET", "/api", pin=f"{wrong}{wrong}")[0] == 401
        assert api(m, "GET", "/api")[0] == 429 and m.barn.robot.pressed == []


def test_a_crash_loses_nothing():
    with M5(**READY, barn=Barn(slow=True)) as m:
        ready(m)
        m.press(LEFT)
        until(lambda: not m.barn.robot.schedule)
        m.crash()
        until(lambda: m.barn.robot.schedule)   # the robot gets its schedule back
        assert m.barn.robot.mode == "home"
        with open(os.path.join(m.folder, "rtc"), "rb") as f:
            assert b"robot: routes/A/button" in f.read()   # what led up to it is still in the log


# ---- its own updates

# The one of version 1.6.245, as published: so the key and what is signed stay as they are out there.
RELEASE = """[m5stack-core]
file=agrigate-clean-m5stack-core-1.6.245.bin
version=1.6.245
build=245
size=2155744
sha256=cc91995d82f0803f5d5a08743a5256815bc05055dfbbc0d2418705dd94ff4593
sig=3045022100c44c6925bc2a56f63082a315bfa2a536ef20c18484d2b96429c0a4a8fe49985e0220252b91c6830ce27df9330d231acc1b03559781edee3c589030a18f93a8ace8d2
"""


class Releases(http.server.BaseHTTPRequestHandler):
    """In the place of GitHub, that sends a download on to another server first."""
    def do_GET(self):
        name = self.path.rsplit("/", 1)[-1]
        if not self.path.startswith("/files/"):
            self.send_response(302)
            self.send_header("Location", "https://elsewhere/files/" + name)
            return self.end_headers()
        if self.server.deaf:
            self.server.deaf -= 1
            return None   # hangs up without a word
        body = self.server.files.get(name, b"")
        start = int(self.headers.get("Range", "bytes=0-")[len("bytes="):-1])
        self.send_response(404 if not body else 206 if start else 200)
        self.send_header("Content-Length", str(len(body) - start))
        self.end_headers()
        self.wfile.write(body[start:][:self.server.piece])

    def log_message(self, *_):
        pass


SIZE = int(next(line for line in RELEASE.splitlines() if line.startswith("size=")).partition("=")[2])
NAME = next(line for line in RELEASE.splitlines() if line.startswith("file=")).partition("=")[2]


@contextlib.contextmanager
def with_releases(files, piece=None, deaf=0):
    """Buttons that find those of [files]. With [piece] the connection is lost after so many bytes, and the first
    [deaf] times there is no answer at all."""
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Releases)
    server.files, server.piece, server.deaf = files, piece, deaf
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with on_wifi(env={"M5_RELEASES": "127.0.0.1:%d" % server.server_port}) as m:
        yield m


def test_updates():
    files = {}
    with with_releases(files) as m:
        ready(m)

        def update(down=0):
            choose(m, "Instellingen", "Versie dev", down=down)

        m.hold(RIGHT)
        update(5)
        m.shows("Geen antwoord")
        m.press(LEFT)
        files["update.ini"] = RELEASE.replace("version=1.6.245", "version=1.6.246").encode()
        update()
        m.shows("Update niet vertrouwd")
        assert "update: 1.6.246 is not signed by us" in open(m.log.name).read()
        m.press(LEFT)
        files.update({"update.ini": RELEASE.encode(), NAME: b"x" * SIZE})
        update()
        m.shows("Nieuwe versie 1.6.245", "Updaten")   # signed by us, but the file is another one
        m.press(RIGHT)
        m.shows("Update niet vertrouwd")
        m.press(LEFT)
        until(lambda: api(m, "GET", "/api")[0] == 200)   # and everything is on again


def test_an_update_by_itself():
    with with_releases({"update.ini": RELEASE.encode(), NAME: b"x" * SIZE}) as m:
        ready(m)
        until(lambda: not m.barn.line and api(m, "GET", "/api")[0] == 200)
        before = m.barn.connections
        m.tell("later 120")   # nobody was at the buttons for so long
        m.shows("Nieuwe versie 1.6.245", "wordt geïnstalleerd")
        until(lambda: "downloaded" in open(m.log.name).read())
        assert m.barn.connections == before   # Bluetooth stays off all the while: stopping it is asking for a crash
        until(lambda: m.barn.connections > before and api(m, "GET", "/api")[0] == 200)


def test_an_update_by_itself_is_stopped():
    with with_releases({"update.ini": RELEASE.encode(), NAME: b"x" * SIZE}, piece=SIZE // 9) as m:
        ready(m)
        until(lambda: not m.barn.line and api(m, "GET", "/api")[0] == 200)
        m.tell("later 120")
        m.shows("wordt geïnstalleerd", "Stoppen")
        m.press(MIDDLE, 1.3)   # it is over before the finger is up
        m.shows("Tijdpad aan", "zojuist")
        rested(m)
        assert "robot: routes" not in open(m.log.name).read() and m.barn.robot.pressed == []
        m.press(MIDDLE)
        m.shows("Route B gestart")


def test_an_update_on_a_poor_connection():
    files = {"update.ini": RELEASE.encode(), NAME: b"x" * SIZE}
    with with_releases(files, piece=SIZE // 3, deaf=2) as m:
        ready(m)
        m.hold(RIGHT)

        def install(down=0):
            choose(m, "Instellingen", "Versie dev", down=down)
            m.shows("Nieuwe versie 1.6.245", "Updaten")

        install(5)
        m.press(RIGHT)
        m.shows("Update niet vertrouwd")   # all of it came in, in pieces: this is another file
        with open(m.log.name) as log:
            said = log.read()
        assert "update: %d of %d bytes" % (SIZE // 3 * 2, SIZE) in said and "at -48 dBm" in said
        assert "update: %s is not the file of 1.6.245" % NAME in said
        m.press(LEFT)
        install()
        del files[NAME]
        m.press(RIGHT)
        m.shows("Update mislukt")
        with open(m.log.name) as log:
            assert "answers 404" in log.read()


def test_after_an_update():
    with M5(**READY, updated="1.7.0") as m:
        m.shows("Bijgewerkt naar versie 1.7.0")
        m.shows("Tijdpad aan")
        assert m.settings()["updated"] == ""


def one(name):
    threading.current_thread().name = name[5:]   # its pictures are called after it
    try:
        globals()[name]()
        return name, None
    except BaseException:
        return name, traceback.format_exc()


if __name__ == "__main__":
    options = argparse.ArgumentParser(description=__doc__)
    options.add_argument("part", nargs="?", default="")
    options.add_argument("--pictures", metavar="FOLDER")
    options = options.parse_args()
    if options.pictures:
        M5.pictures = os.path.abspath(options.pictures)
        os.makedirs(M5.pictures, exist_ok=True)
    M5.program = build.buttons(os.path.join(tempfile.mkdtemp(), "m5"))
    names = [n for n in list(globals()) if n.startswith("test_") and options.part in n]
    with concurrent.futures.ThreadPoolExecutor(8) as pool:   # they mostly wait
        wrong = 0
        for name, why in pool.map(one, names):
            print("FAIL" if why else "ok", name, flush=True)
            if why:
                wrong += 1
                print(why)
    os._exit(1 if wrong else 0)
