"""The M5Stack buttons as a whole, on a computer: the firmware with a simulated robot in the air
(firmware/test_host/m5.py). A finger on the buttons, an eye on the screen, and an app on its wifi.
Run: python3 tests/test_buttons.py [part of a test's name] [--pictures FOLDER]"""
import argparse, concurrent.futures, http.server, json, os, sys, tempfile, threading, time, traceback, urllib.error, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [os.path.join(ROOT, *p) for p in (("firmware", "test_host"), ("api",), ("python",))]
import build  # noqa: E402
from agrigate import Farm  # noqa: E402
from check import check  # noqa: E402
from m5 import M5, Barn, until  # noqa: E402

LEFT, MIDDLE, RIGHT = 0, 1, 2
READY = {"pin": "4321", "lang": "nl", "addr": "00:12:ff:a0:80:01", "name": "Barn"}   # set up, as after its first day
WIFI = {**READY, "wssid": "Stal", "wpass": "geheim"}


def ready(m):
    """The robot was read, and nothing goes on."""
    m.shows("Agrigate", "zojuist")
    until(lambda: not m.barn.line)


# ---- the robot

def test_the_home_screen():
    with M5(**READY) as m:
        m.shows("Agrigate", "Tijdpad aan", "13,5 V", "Volgende rit 21:00", "zojuist")   # read by itself
        until(lambda: not m.barn.line)
        assert m.barn.robot.pressed == [] and m.tell("look")["light"] > 100


def test_a_route():
    with M5(**READY) as m:
        ready(m)
        m.press(MIDDLE)
        m.shows("Route B gestart", "Aan", "21:00")
        assert m.barn.robot.mode == "driving" and m.barn.robot.sel == 1 and m.barn.robot.answer == "ja"
        pressed = list(m.barn.robot.pressed)
        m.press(LEFT)   # closes it, and does nothing else
        m.shows("Agrigate")
        time.sleep(0.5)
        assert m.barn.robot.pressed == pressed


def test_a_routes_button_stops_the_route_and_the_robot_asks():
    with M5(**READY, barn=Barn(mode="driving", planning=False)) as m:
        m.shows("Agrigate")
        until(lambda: m.barn.connections == 1 and not m.barn.line)
        m.press(RIGHT)
        m.shows("Route afmaken?", "Ja", "Nee", "Later")
        assert m.barn.robot.stopped and m.barn.robot.mode == "abort"
        m.press(LEFT)
        m.shows("Route gaat verder")
        assert m.barn.robot.mode == "driving"
        m.press(LEFT)
        m.shows("Agrigate")
        m.press(LEFT)
        m.shows("Route afmaken?")
        m.press(MIDDLE)
        m.shows("De vraag staat nog")   # it stays the person's to answer
        assert m.barn.robot.mode == "abort"
        m.press(LEFT)
        m.shows("Agrigate")
        m.press(LEFT)
        m.shows("Route afmaken?")   # again, without a stop
        m.press(RIGHT)
        m.shows("Route afgebroken")
        assert m.barn.robot.mode == "home" and not m.barn.robot.planning


def test_any_button_cancels_before_the_start():
    with M5(**READY, barn=Barn(slow=True)) as m:
        ready(m)
        m.press(LEFT)
        until(lambda: not m.barn.robot.planning)
        assert any("annuleren" in t for t in m.look())
        m.press(RIGHT)
        m.shows("Annuleren...")
        m.shows("Geannuleerd", "De robot staat weer zoals hij was")
        assert m.barn.robot.mode == "home" and m.barn.robot.planning


def test_the_schedule():
    with M5(**READY) as m:
        ready(m)
        m.hold(LEFT)
        m.shows("Tijdpad staat uit")
        assert not m.barn.robot.planning
        m.press(LEFT)
        m.shows("Tijdpad uit")
        m.hold(LEFT)
        m.shows("Tijdpad staat aan")
        assert m.barn.robot.planning


def test_driving_by_hand():
    with M5(**READY) as m:
        robot = m.barn.robot
        ready(m)
        m.hold(MIDDLE)
        m.shows("Handbediening", "Links", "Rechts", "Vooruit", "Rijden")
        assert robot.mode == "manual"
        m.press(LEFT)
        until(lambda: robot.left)
        m.press(MIDDLE)
        m.shows("Achteruit")
        m.press(RIGHT)
        until(lambda: robot.right)
        assert robot.drive_events == []   # a tap does not drive
        m.tell(f"down {MIDDLE}")
        m.shows("Rijdt", "Loslaten om te stoppen")
        time.sleep(1.5)
        assert robot.drive_events[0] == 0 and 10 < robot.drive_events.count(1) and 7 not in robot.drive_events
        m.tell(f"up {MIDDLE}")
        until(lambda: robot.drive_events[-1] == 7, 0.3)   # at once
        m.hold(RIGHT)
        m.shows("Naar de lader", "Lader hier", "13,5 V")
        assert robot.mode == "charger"
        m.press(RIGHT)
        until(lambda: robot.charger_side == "R")
        m.hold(LEFT)
        m.shows("Handbediening klaar")
        assert robot.mode == "home" and robot.planning


def test_a_connection_that_is_lost_while_driving():
    with M5(**READY) as m:
        ready(m)
        m.hold(MIDDLE)
        m.shows("Rijden")
        m.tell(f"down {MIDDLE}")
        m.shows("Rijdt")
        m.barn.drop()
        m.shows("Geen verbinding met de robot")
        m.tell(f"up {MIDDLE}")
        until(lambda: m.barn.robot.mode == "home" and m.barn.robot.planning)   # put back by another connection


def test_a_robot_out_of_reach():
    with M5(**READY) as m:
        ready(m)
        m.barn.away = True
        m.press(LEFT)
        m.shows("Geen verbinding met de robot", "buiten bereik")
        m.barn.away = False
        m.press(LEFT)
        m.shows("Agrigate")
        m.press(LEFT)
        m.shows("Route A gestart")


def test_a_robot_that_speaks_english():
    with M5(**READY, barn=Barn(lang="en")) as m:
        m.shows("Schedule on", "13.5 V", "Next run 21:00", "just now")
        m.press(RIGHT)
        m.shows("Route C started")
        assert m.settings()["lang"] == "en"
        m.press(RIGHT)
        m.shows("Agrigate", "Schedule")
        m.press(RIGHT)
        m.shows("Finish the route?", "Yes: the robot drives the rest of the route.", "Later")
        m.press(RIGHT)
        m.shows("Route cancelled", "Schedule Off")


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
        m.shows("Pincode", "Vul de pincode van de robot in")
        type_pin(m, "4321")
        m.shows("Agrigate", "Tijdpad aan")   # the strongest robot in reach, from now on this one
        kept = m.settings()
        assert kept["pin"] == "4321" and kept["addr"] == "00:12:ff:a0:80:01" and kept["name"] == "Barn"


def test_a_pin_that_is_refused():
    with M5(**{**READY, "pin": "0000"}) as m:
        until(lambda: m.barn.connections == 1 and not m.barn.line)
        m.press(LEFT)
        m.shows("Pincode", "Geweigerd")
        type_pin(m, "4321")
        m.shows("Route A gestart")
        m.press(LEFT)
        m.shows("Agrigate")


def test_which_robot():
    with M5(**READY) as m:
        ready(m)
        m.hold(RIGHT)
        m.shows("Instellingen", "Barn", "niet ingesteld")
        m.press(MIDDLE)
        m.shows("Automatisch: de sterkste", "Barn  -58 dBm", "00:12:ff:a0:80:02  -77 dBm")
        m.press(LEFT)
        time.sleep(0.2)
        m.press(MIDDLE)
        m.shows("Robot opgeslagen")
        assert m.settings()["addr"] == "00:12:ff:a0:80:02" and "seen" not in m.settings()["memory"]


def test_the_wifi_is_typed_with_three_buttons():
    state = tempfile.mkdtemp()
    with open(os.path.join(state, "wifi"), "w") as f:
        f.write("Stal:ab\nThuis:\n")
    with M5(**READY, state=state) as m:
        ready(m)
        for password, end in (("a", "Wifi lukt niet"), ("ab", "Verbonden en opgeslagen")):
            m.hold(RIGHT)
            m.shows("Instellingen")
            m.press(RIGHT)
            m.shows("Netwerk", "WPS")
            m.press(LEFT)
            m.shows("Stal  -48 dBm")
            m.press(MIDDLE)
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
            m.shows("Agrigate")
        assert m.settings()["wssid"] == "Stal" and m.settings()["wpass"] == "ab"
        until(lambda: api(m, "GET", "/api")[0] == 200)
        m.hold(RIGHT)
        m.shows("Stal")
        m.press(RIGHT)
        m.shows("App koppelen", "agrigate-clean-1a2b")


def test_wps():
    state = tempfile.mkdtemp()
    with open(os.path.join(state, "wifi"), "w") as f:
        f.write("Stal:geheim\n")
    with M5(**READY, state=state) as m:
        ready(m)
        m.hold(RIGHT)
        m.shows("Instellingen")
        m.press(RIGHT)
        m.shows("WPS")
        m.press(MIDDLE)
        m.shows("Druk binnen 2 minuten")
        m.shows("Verbonden en opgeslagen", "Stal")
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
    if not path.startswith(("/api/clean", "/api/status", "/api/route/", "/api/crash")) and status != 429:
        check(method, path, status, answer)
    return status, answer


def test_the_api():
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        assert api(m, "GET", "/api")[1]["name"] == "agrigate-clean-1a2b"
        (robot,) = api(m, "GET", "/api/machines")[1]["machines"]
        assert robot["id"] == "robot-1a2b" and robot["name"] == "Barn" and robot["cleaning"]["schedule"] is True and "manual" in robot["can"]
        at = "/api/machines/robot-1a2b"
        tag = api(m, "GET", at)[1]["tag"]
        # what five phones wait for, all at once, while another one starts a route
        with concurrent.futures.ThreadPoolExecutor() as phones:
            waiting = [phones.submit(api, m, "GET", f"{at}?wait=30&tag={tag}") for _ in range(5)]
            time.sleep(0.5)
            assert not any(w.done() for w in waiting)
            assert api(m, "GET", at + "?wait=30&tag=" + tag)[0] == 503   # there is always a line free for a command
            started = phones.submit(api, m, "POST", at + "/routes/A/start")
            m.shows("Route A", "Stap")   # on the device too
            assert all(w.result()[1]["running"]["what"] == "routes/A/start" for w in waiting)
            status, answer = started.result()
        assert status == 200 and answer["done"] == "started" and answer["machine"]["state"] == "working"
        m.shows("Route A gestart")
        assert api(m, "POST", at + "/routes/B/start")[1]["error"] == "busy"
        m.shows("De robot is bezig")
        assert api(m, "POST", at + "/stop")[1]["machine"]["cleaning"]["asks"] == "finishRoute"
        m.shows("Route gestopt", "De vraag staat nog")
        assert api(m, "POST", at + "/answer/no")[1]["done"] == "ended"
        m.shows("Route afgebroken")
        assert api(m, "POST", at + "/fly")[0] == 404 and api(m, "GET", "/api/nothing")[0] == 404
        log = api(m, "GET", "/api/log")[1]
        assert "/routes/A/start: 200 started" in log and api(m, "GET", "/api/crash")[0] == 404
        with urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{m.port}/api/log/live", headers={"Authorization": "Bearer 4321"})) as live:
            assert b"start dev" in live.readline() + live.readline()
            api(m, "POST", at + "/schedule/on")
            until(lambda: b"schedule/on: 200" in live.readline())


def test_the_app_through_the_buttons():
    """What scanning their QR code gives: a farm of an app that reaches the robot through them."""
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api")[0] == 200)
        with Farm([{"driver": "agrigate", "address": f"127.0.0.1:{m.port}", "password": "4321"}]) as app:
            (robot,) = app.machines()
            assert robot["name"] == "Barn" and robot["online"] and robot["cleaning"]["nextRun"] == "21:00"
            assert app.start(robot["id"], "A")["state"] == "working"
            m.shows("Route A gestart")
            assert app.stop("Barn")["cleaning"]["asks"] == "finishRoute"
            m.press(RIGHT)   # on the device: seen
            assert app.answer("Barn", finish=False)["cleaning"]["asks"] is None
            app.command("Barn", "manual/on")
            assert m.barn.robot.mode == "manual" and app.panel("Barn")["connected"]
            app.command("Barn", "panel/startStop/down")
            until(lambda: m.barn.robot.drive_events.count(1) > 2)
            app.command("Barn", "panel/startStop/up")
            until(lambda: m.barn.robot.drive_events[-1] == 7)
            app.command("Barn", "manual/off")
            assert m.barn.robot.mode == "home" and not m.barn.robot.planning   # as "no" left it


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


def test_an_app_that_was_not_updated_yet():
    with on_wifi() as m:
        ready(m)
        until(lambda: api(m, "GET", "/api/clean/status")[0] == 200)
        seen = api(m, "GET", "/api/clean/status")[1]
        assert seen["ok"] and seen["age"] is not None and seen["status"] == {"planning": True, "nextRun": "21:00", "batteryMv": 13500, "activity": "", "route": "",
                                                                             "busy": False, "driving": False, "finishQuestion": False}
        assert api(m, "POST", "/api/clean/planning/off")[1]["status"]["planning"] is False
        assert api(m, "POST", "/api/route/B")[1]["status"]["driving"]
        assert api(m, "POST", "/api/clean/planning/on") == (502, {**api(m, "GET", "/api/clean/status")[1], "ok": False, "fault": "Busy", "message": api(m, "POST", "/api/clean/planning/on")[1]["message"]})
        assert api(m, "POST", "/api/clean/stop")[1]["status"]["finishQuestion"]
        assert api(m, "GET", "/api/clean/status/fresh")[1]["status"]["busy"]
        assert api(m, "POST", "/api/clean/answer/no")[1]["ok"] and m.barn.robot.mode == "home"


def test_a_crash_loses_nothing():
    with M5(**READY, barn=Barn(slow=True)) as m:
        ready(m)
        m.press(LEFT)
        until(lambda: not m.barn.robot.planning)
        m.crash()
        until(lambda: m.barn.robot.planning)   # the robot gets its schedule back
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
    files = {}

    def do_GET(self):
        name = self.path.rsplit("/", 1)[-1]
        if not self.path.startswith("/files/"):
            self.send_response(302)
            self.send_header("Location", "https://elsewhere/files/" + name)
            return self.end_headers()
        body = self.files.get(name)
        self.send_response(200 if body else 404)
        self.send_header("Content-Length", str(len(body or b"")))
        self.end_headers()
        self.wfile.write(body or b"")

    def log_message(self, *_):
        pass


def test_updates():
    size = int(next(line for line in RELEASE.splitlines() if line.startswith("size=")).partition("=")[2])
    name = next(line for line in RELEASE.splitlines() if line.startswith("file=")).partition("=")[2]
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Releases)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with on_wifi(env={"M5_RELEASES": "127.0.0.1:%d" % server.server_port}) as m:
        ready(m)

        def update():
            m.hold(RIGHT)
            m.shows("Instellingen", "dev")
            m.press(RIGHT)
            m.shows("App koppelen")
            m.press(RIGHT)

        Releases.files = {}
        update()
        m.shows("Kan de updates nu niet bereiken")
        m.press(LEFT)
        m.shows("Agrigate")
        Releases.files = {"update.ini": RELEASE.replace("version=1.6.245", "version=1.6.246").encode()}
        update()
        m.shows("Update niet vertrouwd")
        m.press(LEFT)
        m.shows("Agrigate")
        Releases.files = {"update.ini": RELEASE.encode(), name: b"x" * size}
        update()
        m.shows("Nieuwe versie 1.6.245", "Installeren")   # signed by us, but the file is another one
        m.press(MIDDLE)
        m.shows("Update niet vertrouwd")
        m.press(LEFT)
        m.shows("Agrigate")
        until(lambda: api(m, "GET", "/api")[0] == 200)   # and everything is on again


def test_after_an_update():
    with M5(**READY, updated="1.7.0") as m:
        m.shows("Bijgewerkt naar versie 1.7.0")
        m.shows("Agrigate", "Tijdpad aan")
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
