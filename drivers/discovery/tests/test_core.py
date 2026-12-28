"""Offline tests: the driver's conversation with a robot (../src/DiscoveryRobot.h, through host_main.cpp) against
the simulated one (fake_robot.py), and the screens of a real one through replay.cpp.
Run: python3 drivers/discovery/tests/test_core.py"""
import os, re, struct, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
DRIVER = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from fake_robot import KEY, FakeRobot, can_records, encrypt_pin, parse

SRC = os.path.join(DRIVER, "src")
BIN = os.path.join(tempfile.mkdtemp(), "robot")
IMAGES = b"DIS0018T4"   # the version of its pictures: a robot whose pictures are known does not send them


def build():
    subprocess.check_call(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", SRC,
                           *(os.path.join(SRC, f"Discovery{part}.cpp") for part in ("Protocol", "Pin", "Robot", "Routes")),
                           os.path.join(HERE, "host_main.cpp"), "-o", BIN])


# the steps, as DiscoveryRobot.h numbers them (-1: before anything)
CONNECT, LOG_IN, READ, SCHEDULE_OFF, MENU, SELECT, START = range(7)


def drive(robot_kwargs, pin="4321", images=IMAGES, cmd=("status",), owed=None, cancel_at=None):
    env = dict(os.environ)
    if owed is not None:
        env["OWED"] = str(owed)
    if cancel_at is not None:
        env["CANCEL_AT"] = str(cancel_at)
    t0 = time.monotonic()
    proc = subprocess.Popen([BIN, encrypt_pin(pin).hex(), images.hex() or "-", *cmd], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)

    def to_child(data):
        proc.stdin.write(struct.pack("<H", len(data)) + data)
        proc.stdin.flush()

    robot = FakeRobot(to_child, **robot_kwargs)
    while len(size := proc.stdout.read(2)) == 2:
        robot.write(proc.stdout.read(struct.unpack("<H", size)[0]))
    with robot._lock:   # the slow robot's clock thread stops writing to the closed pipe
        robot._live = False
        try:
            proc.stdin.close()
        except BrokenPipeError:
            pass
    err = proc.stderr.read().decode()
    proc.wait()
    robot.took = time.monotonic() - t0
    return robot, err


def check(name, cond, err):
    print(("ok   " if cond else "FAIL ") + name)
    if not cond:
        print(err); sys.exit(1)


class Display:
    """What the driver's Screen says is on the display: (y, x) -> text or picture, and what is inverted."""

    def __init__(self, lines):
        self.texts, self.pictures, self.inverted, self.frames = {}, {}, [], []
        for line in lines:
            kind, y, x, rest = (line + " ").split(" ", 3)
            y, x, rest = int(y), int(x), rest[:-1]
            if kind == "text":
                self.texts[y, x] = rest
            elif kind == "picture":
                self.pictures[y, x] = int(rest)
            else:
                (self.inverted if kind == "inverted" else self.frames).append((y, x, *map(int, rest.split())))

    def row(self, y):
        """The texts of a row, and which part of it is inverted."""
        return re.sub(" +", " ", " ".join(t for (at, _), t in sorted(self.texts.items()) if at == y)), [(x, w) for top, x, _, w in self.inverted if top == y]


def displays(exe, robot, walk):
    """Presses the keys of [walk] on a simulated robot; what its display shows after each, as the driver draws it."""
    robot = FakeRobot(**robot)
    sent, out = bytearray(), []
    robot.on = sent.extend
    robot.draw()
    for i, key in enumerate([None, *walk]):
        if key:
            robot._can(struct.pack("<HH", 0, next(n for n, k in KEY.items() if k == key)) + bytes(4), 4)
        records = [d.hex() for m in parse(sent) for d, _ in can_records(m.payload)]
        out += [f"===== {i} =====", "raw: " + " ".join(records)]
    shown = subprocess.run([exe, "display"], input="\n".join(out) + "\n", capture_output=True, text=True, encoding="utf-8", check=True).stdout
    return robot, [Display(s.strip("\n").split("\n")[1:]) for s in ("\n" + shown).split("\n== ")[1:]]


def pages(exe):
    """Its other pages, by the keys that a person presses, as the maker's own app shows them."""
    # HANDM. ROUTE: ">" goes to the first route of the row, Up changes it, Save keeps it
    robot, d = displays(exe, dict(schedule=False), ["enter", "down", "soft3", "up", "soft3", "soft3", "soft3", "soft2"])
    row = [s.row(24) for s in d[2:]]
    check("the route menu: a row is selected", row[0] == ("B -> 2 3 -", [(19, 90)]), row)
    check("the route menu: the field that is changed is not inverted, its row still is", row[1] == ("B -> 2 3 -", [(19, 36), (67, 42)]), row)
    check("the route menu: it is changed in its place", row[2] == ("B -> 3 3 -", [(19, 36), (67, 42)]), row)
    check("the route menu: on to the next ones", row[3] == ("B -> 3 3 -", [(19, 54), (85, 24)]) and row[4] == ("B -> 3 3 -", [(19, 72), (103, 6)]), row)
    check("the route menu: and out of the row again, kept", row[5] == row[6] == ("B -> 3 3 -", [(19, 90)]) and robot.saved_parts[1] == [3, 3, 0], row)
    # a new route: water, a corner of 25 degrees, along a wall until it is stopped, and it is kept
    to_routes = ["back", "up", "up", "enter"]
    walk = [*to_routes, "enter", "soft1", "enter", "enter", "down", "down", "down", "down", "enter", "down", "soft2", "soft1"]
    robot, d = displays(exe, dict(schedule=False), walk)
    check("the menu Routes: more below it", d[4].row(50) == ("Route analyse \x1f", []) and d[4].row(18)[1] == [(14, 102)], d[4].texts)
    check("a new route: its number, and into the charger first", d[5].texts[18, 94] == "14" and "START" in d[5].texts.values() and "LADER" in d[5].texts.values(), d[5].texts)
    check("the choice of actions", d[8].row(18)[0] == "Watervullen" and d[12].row(50) == ("Hoek R --> \x1f", [(14, 102)]), d[12].texts)
    corners = [p for p in d[13].pictures.items() if p[0][0] == 13]
    check("the corners: three pictures, their page inverted, a key under each", d[13].texts[3, 4] == "1-4" and (1, 1, 11, 26) in d[13].inverted
          and [x for (_, x), _ in corners] == [1, 43, 86] and d[13].texts[42, 69] == "90" and d[13].row(54)[0] == "x x x", (d[13].texts, corners))
    check("the next page of corners has others", d[14].texts[3, 4] == "2-4" and not set(d[14].pictures.values()) & set(d[13].pictures.values()), d[14].pictures)
    check("a corner of 25 degrees was chosen", d[15].texts[22, 4] == "HOEK   :" and robot.pages.angle == 25, d[15].texts)
    walk = [*to_routes, "enter", "soft1", "enter", "enter", "down", "enter", "start_stop", "start_stop", "soft1", "back", "soft2", "soft1"]
    robot, d = displays(exe, dict(schedule=False), walk)
    check("along a wall: the title is inverted while it drives", d[10].inverted == [] and d[11].inverted == [(1, 1, 11, 126)], d[11].inverted)
    check("stopped by hand: keep it, not, or on by hand", d[12].row(54)[0] == "SAVE ANNUL HAND" and d[12].texts[22, 88] == "815", d[12].texts)
    check("the new route is kept", robot.pages.saved == {14: [("Wandvolgen L", None)]} and robot.pages.at == "routes", robot.pages.saved)
    # the time path: ">" goes along hour, minute, route, water and on/off
    walk = [*to_routes, "down", "down", "enter", "soft3", "up", "soft3", "soft3", "soft3", "up", "soft3", "up", "soft3", "soft2"]
    robot, d = displays(exe, dict(schedule=False), walk)
    check("the time path: a row for every run, its water a picture", d[7].texts[3, 12] == "TIJD ROUTE WATER" and d[7].row(14) == ("00:00 01 AAN", [(5, 116)])
          and d[7].pictures == {(14, 87): 83, (22, 87): 83, (30, 87): 83, (38, 87): 82} and d[7].row(38)[0] == "06:00 01 AAN\x1f", (d[7].texts, d[7].pictures))
    check("the time path: the hour", d[8].row(14) == ("00:00 01 AAN", [(17, 104)]) and d[9].row(14)[0] == "01:00 01 AAN", d[9].texts)
    check("the time path: water on, and nothing else", d[13].pictures[14, 87] == 82 and d[12].pictures[14, 87] == 83 and d[13].row(14)[0] == "01:00 01 AAN", d[13].pictures)
    check("the time path: the run off", d[15].row(14)[0] == "01:00 01 UIT" and robot.pages.path[0] == [1, 0, 1, True, False], d[15].texts)
    check("the time path: a new run below it, with water", d[17].row(22) == ("00:00 -- AAN", [(17, 104)]) and d[17].pictures[22, 87] == 82, d[17].texts)
    for lang in ("nl", "en", "xx"):   # nothing of it is taken for a screen that the driver presses keys on
        robot = FakeRobot(schedule=False, lang=lang)
        lines = []
        for at in ("routes", "new", "bumps", "what", "action", "delete", "path", "same", "day", "block", "spray", "wheel", "change", "changelist"):
            robot.pages.go(at)
            lines += [f"===== {at} =====", "raw: " + " ".join(c[4:12].hex() for c in robot.pages.whole(robot.pages.draw()))]
        kinds = subprocess.run([exe], input="\n".join(lines) + "\n", capture_output=True, text=True, encoding="utf-8", check=True).stdout
        check(f"{lang}: none of them is taken for home, a menu or manual control", not any(f" | {k} | " in kinds for k in ("home", "routemenu", "mainmenu", "manual")), kinds)


def build_replay():
    exe = os.path.join(tempfile.mkdtemp(), "replay")
    subprocess.check_call(["g++", "-std=c++17", "-Wall", "-I", SRC, os.path.join(HERE, "replay.cpp"),
                           os.path.join(SRC, "DiscoveryProtocol.cpp"), "-o", exe])
    return exe


def replay(exe):
    """The screens of a real robot, in Dutch and English, through the driver's Screen."""
    with open(os.path.join(HERE, "captures", "2026-11-05-handbediening-en-talen.txt")) as f:
        out = subprocess.run([exe], stdin=f, capture_output=True, text=True, check=True).stdout.split("\n")
    out = [l for l in out if l]
    kinds = [l.split(" | ")[1] for l in out]
    want = (["other", "other"] + ["mainmenu"] * 4 + ["home"] * 3 + ["routemenu", "question"] + ["manual"] * 7
            + ["routemenu", "home"] + ["mainmenu"] * 4 + ["other"] * 8 + ["mainmenu"] * 4 + ["home"] * 3
            + ["routemenu", "question", "routemenu", "home"] + ["mainmenu"] * 4 + ["other"] * 5 + ["mainmenu"] * 4
            + ["home"] * 2)
    check("real screens (nl + en) recognised by layout", kinds == want, "\n".join(out))
    langs = [l.split("lang=")[1].split(" ")[0] for l in out if " | home | " in l or " | mainmenu | " in l]
    check("real screens: robot language nl, then en, then nl", langs and langs[0] == "nl" and "en" in langs
          and langs[-1] == "nl" and "" not in langs, "\n".join(out))
    manual = [l.split(" | ")[-1] for l in out if " | manual | " in l]
    check("real HANDBEDIENING: L, R and direction read", manual == [
        "L=0 R=0 fwd=1", "L=1 R=0 fwd=1", "L=0 R=0 fwd=1", "L=0 R=0 fwd=0", "L=0 R=0 fwd=1", "L=0 R=1 fwd=1",
        "L=0 R=0 fwd=1"], "\n".join(out))
    homes = [l for l in out if " | home | " in l]
    homes = [l.rsplit(" | lang=", 1)[0] for l in homes]
    check("real home screen values, nl and en", all("next=19:30:00 route=01 batt=134" in l for l in homes), "\n".join(homes))
    sel = [l.split("'")[1] for l in out if " | mainmenu | " in l]
    check("real main menu: XOR selection moves", sel[:4] == ["Instellingen", "Testen", "Routes", "Werken"]
          and "Work" in sel, "\n".join(out))


# Every case: its own simulated robot and core, so they run side by side.
CASES = []


def case(name, robot, cmd=("status",), ok=lambda r, e: True, **drive_kw):
    CASES.append((name, robot, cmd, ok, drive_kw))


case("its pictures come once, and their version is learned", {}, images=b"", ok=lambda r, e: "STATUS schedule=1 next=21:00:00 route=01 batt=13500 busy=0" in e
     and "IMAGES DIS0018T4" in e and r.images_sent == 52)
case("pictures that are known do not come", {}, ok=lambda r, e: r.images_sent == 0 and "RESULT ok" in e)
case("a wrong PIN", {}, pin="0000", ok=lambda r, e: "RESULT loginRejected" in e and "WHY De robot weigert de pincode." in e)
# A line on which it says nothing is given up at once: whoever made it makes a new one (test_discovery.py)
case("silent after the link", {"silent_pins": 1}, ok=lambda r, e: "RESULT unreachable" in e and "WHY De robot antwoordt niet op de pincode." in e and r.took < 5)
case("silent after the PIN", {"mute_after_pin": 1}, ok=lambda r, e: "RESULT unreachable" in e and "WHY De robot zegt niets na de pincode." in e and r.took < 7)
case("route C, schedule on -> Ja", {"schedule": True}, ("route", "C"),
     lambda r, e: r.mode == "driving" and r.sel == 2 and r.answer == "ja" and "RESULT ok" in e)
case("route B, schedule off -> Nee", {"schedule": False}, ("route", "B"), lambda r, e: r.mode == "driving" and r.sel == 1 and r.answer == "nee")
case("a check restores schedule", {"schedule": True}, ("check", "D"),
     lambda r, e: r.mode == "home" and r.schedule and r.answer is None and "RESULT ok" in e)
case("busy: nothing pressed", {"mode": "driving"}, ("route", "A"), lambda r, e: r.pressed == [] and "RESULT busy" in e)
case("a stop: Start/Stop only; 'route afmaken?' (Ja = drive on) is never answered", {"mode": "driving"},
     ("stop",), lambda r, e: r.pressed == ["start_stop"] and r.stopped and r.mode == "abort" and "RESULT ok" in e)
case("a stop, no question: Start/Stop once", {"mode": "driving", "stop_asks": False}, ("stop",),
     lambda r, e: r.pressed == ["start_stop"] and r.stopped and r.mode == "home" and "RESULT ok" in e)
case("slow robot: a stop", {"mode": "driving", "slow": True}, ("stop",),
     lambda r, e: r.stopped and r.mode == "abort" and "soft1" not in r.pressed and "RESULT ok" in e)
# The user's answer to "route afmaken?" is passed on as it is.
case("stop, then 'niet afmaken': Nee, schedule stays off", {"mode": "driving", "schedule": True}, ("stop-answer", "n"),
     lambda r, e: r.pressed == ["start_stop", "soft3"] and r.mode == "home" and not r.schedule and "RESULT ok" in e)
case("stop, then 'afmaken': Ja, drives on", {"mode": "driving"}, ("stop-answer", "y"),
     lambda r, e: r.pressed == ["start_stop", "soft1"] and r.mode == "driving" and "RESULT ok" in e)
case("status on the stop question: asks, busy", {"mode": "abort"}, ok=lambda r, e: "asks=1" in e and "busy=1" in e)
case("connect onto the stop question: answer passed on", {"mode": "abort"}, ("answer", "n"),
     lambda r, e: r.pressed == ["soft3"] and r.mode == "home" and not r.schedule)
for mode in ("home", "driving", "question", "manual"):
    case(f"answer on {mode}: nothing pressed", {"schedule": False, "mode": mode}, ("answer", "y"),
         lambda r, e: "soft1" not in r.pressed and "RESULT busy" in e)
for mode in ("home", "menu", "mainmenu", "manual", "question"):
    # finish() may still go home from a menu afterwards, but Start/Stop is never pressed
    case(f"stop on {mode}: Start/Stop not pressed", {"schedule": False, "mode": mode}, ("stop",),
         lambda r, e: "start_stop" not in r.pressed and "RESULT busy" in e)
case("schedule on -> off", {"schedule": True}, ("schedule", "off"), lambda r, e: r.mode == "home" and not r.schedule and "RESULT ok" in e)
case("schedule off -> on", {"schedule": False}, ("schedule", "on"), lambda r, e: r.mode == "home" and r.schedule and "RESULT ok" in e)
case("the schedule while driving: nothing pressed", {"mode": "driving"}, ("schedule", "off"), lambda r, e: r.pressed == [] and "RESULT busy" in e)
# As a real robot: redraws arrive in pieces, keys during a redraw are ignored,
# and the home screen keeps rewriting its clock and battery voltage. 6 redraws of ~0.5 s, the
# next key right after each one's last piece (was 12 s with 4 s waits on the home screen,
# 5.3 s with 0.4 s after every redraw).
case("slow robot: route B, schedule on -> Ja, started in < 5 s", {"schedule": True, "slow": True}, ("route", "B"),
     lambda r, e: r.mode == "driving" and r.sel == 1 and r.answer == "ja" and not r.ignored and r.took < 5)
# A robot that still ignores keys for a moment after its last piece: one key is sent again,
# and from then on the core waits for a quiet screen as before.
case("slow robot that needs a moment after drawing: one key repeated, route B started", {"schedule": True, "slow": True, "after": 0.12},
     ("route", "B"), lambda r, e: r.mode == "driving" and r.sel == 1 and r.answer == "ja" and len(r.ignored) == 1)
case("slow robot: route C, schedule off -> Nee", {"schedule": False, "slow": True}, ("route", "C"),
     lambda r, e: r.mode == "driving" and r.sel == 2 and r.answer == "nee" and not r.ignored)
case("slow robot: schedule on -> off", {"schedule": True, "slow": True}, ("schedule", "off"),
     lambda r, e: r.mode == "home" and not r.schedule and "RESULT ok" in e)
case("slow robot: status complete", {"slow": True}, ok=lambda r, e: "schedule=1 next=21:00:00" in e and "batt=13500" in e)
case("slow robot: the splash is skipped with Esc, nothing else pressed", {"slow": True}, ok=lambda r, e: r.splash_skipped and r.pressed == []
     and "STATUS schedule=1" in e and r.took < 2.5)
# Manual drive (HANDBEDIENING): schedule off, Enter, Enter, Ja; Start held = drive.
for slow in (False, True):
    case(f"manual{' (slow)' if slow else ''}: L toggled, drove, back home, schedule on again; state read from the screen",
         {"schedule": True, "slow": slow}, ("manual",),
         lambda r, e: not r.left and r.right and not r.forward and r.drive_events[0] == 0 and r.drive_events[-1] == 7
         and r.drive_events.count(1) >= 3 and r.mode == "home" and r.schedule and "MANUAL start" in e and "RESULT ok" in e
         and "MANUAL start left=0 right=0 forward=1" in e and "MANUAL L and direction left=1 right=0 forward=0" in e
         and "MANUAL R, L again left=0 right=1 forward=0" in e)
case("manual with schedule off: stays off afterwards", {"schedule": False}, ("manual",),
     lambda r, e: r.mode == "home" and not r.schedule and "RESULT ok" in e)
case("manual: disconnect while driving still sends up", {"schedule": False}, ("manual-cut",),
     lambda r, e: r.drive_events[0] == 0 and r.drive_events[-1] == 7)
case("stop question, then manual control: Nee, then manual control, schedule stays off", {"mode": "abort", "schedule": True}, ("manual",),
     lambda r, e: r.pressed[0] == "soft3" and "MANUAL start" in e and r.mode == "home" and not r.schedule and "RESULT ok" in e)
case("manual while driving a route: nothing pressed", {"mode": "driving"}, ("manual",), lambda r, e: r.pressed == [] and "RESULT busy" in e)
case("robot left in manual control: route started from there", {"schedule": False, "mode": "manual"}, ("route", "A"),
     lambda r, e: r.mode == "driving" and r.sel == 0 and r.answer == "nee" and "RESULT ok" in e)
case("robot left in manual control: the schedule switched on", {"schedule": False, "mode": "manual"}, ("schedule", "on"),
     lambda r, e: r.mode == "home" and r.schedule and "RESULT ok" in e)
case("robot left in manual control: routes read", {"schedule": False, "mode": "manual"}, ("routes",),
     lambda r, e: r.mode == "home" and "ROUTES A=" in e and "RESULT ok" in e)
case("notice at login (route analysis): one Esc, then home and the route starts", {"schedule": True, "mode": "notice"}, ("route", "C"),
     lambda r, e: r.pressed[0] == "back" and r.mode == "driving" and r.answer == "ja" and "RESULT ok" in e)
case("notice at login: status read after one Esc", {"schedule": True, "mode": "notice"},
     ok=lambda r, e: r.pressed == ["back"] and "STATUS schedule=1" in e)
case("no Esc on a question at login", {"schedule": False, "mode": "question"}, ok=lambda r, e: "back" not in r.pressed)
case("no Esc on the stop question at login", {"mode": "abort"}, ok=lambda r, e: r.pressed == [])
case("route from the main menu: started", {"schedule": False, "mode": "mainmenu", "slow": True}, ("route", "A"),
     lambda r, e: r.mode == "driving" and r.sel == 0 and "RESULT ok" in e)
# Leaving: the robot as found (home screen, schedule as at connect), except on purpose.
case("panel left in the route menu: back home, schedule on again", {"schedule": True}, ("keys", "se"), lambda r, e: r.mode == "home" and r.schedule)
case("panel left in the main menu: back home, schedule on again", {"schedule": True}, ("keys", "sb"), lambda r, e: r.mode == "home" and r.schedule)
case("panel switched schedule on: off again as found", {"schedule": False}, ("keys", "s"), lambda r, e: r.mode == "home" and not r.schedule)
case("the schedule switched off on purpose: stays off", {"schedule": True}, ("schedule", "off"), lambda r, e: not r.schedule and "RESULT ok" in e)
for schedule in (True, False):
    case(f"read routes (schedule {'on' if schedule else 'off'}): contents, back home as before", {"schedule": schedule}, ("routes",),
         lambda r, e, schedule=schedule: "ROUTES A=1|B=2 3|C=1 2 3|D=4" in e and r.mode == "home" and r.schedule == schedule
         and r.sel == 0 and not {"soft1", "soft3", "down"} & set(r.pressed) and r.answer is None and "OWED -1" in e)
case("read routes while driving: nothing pressed", {"mode": "driving"}, ("routes",), lambda r, e: r.pressed == [] and "RESULT busy" in e)
# A dropped link: the host keeps what the robot is owed and the next session pays it back.
case("link drops in the route menu: schedule on is owed", {"schedule": True}, ("keys-cut", "se"), lambda r, e: r.mode == "menu" and "OWED 1" in e)
case("clean finish: nothing owed", {"schedule": True}, ("keys", "se"), lambda r, e: r.mode == "home" and r.schedule and "OWED -1" in e)
case("next session pays back: route menu -> home, schedule on", {"schedule": False, "mode": "menu"}, ("connect",), owed=1,
     ok=lambda r, e: r.mode == "home" and r.schedule and "OWED -1" in e)
case("next session pays back: HANDBEDIENING -> home, schedule on", {"schedule": False, "mode": "manual"}, ("connect",), owed=1,
     ok=lambda r, e: r.mode == "home" and r.schedule and "OWED -1" in e)
case("next session pays back: schedule off as it was", {"schedule": True}, ("connect",), owed=0,
     ok=lambda r, e: r.mode == "home" and not r.schedule and "OWED -1" in e)
case("robot drives: nothing pressed, still owed", {"mode": "driving"}, ("connect",), owed=1, ok=lambda r, e: r.pressed == [] and "OWED 1" in e)
case("route started: the robot handles the schedule, nothing owed", {"schedule": True}, ("route", "A"),
     lambda r, e: r.mode == "driving" and "OWED -1" in e)
case("link drops in manual drive: schedule on is owed", {"schedule": True}, ("manual-cut",), lambda r, e: "OWED 1" in e)
case("schedule switched on purpose: nothing owed", {"schedule": True}, ("schedule", "off"), lambda r, e: not r.schedule and "OWED -1" in e)
# Any robot language: screens are recognised by layout (en as captured, xx = nonsense).
for lang in ("en", "xx"):
    case(f"{lang}: status by position", {"lang": lang}, ok=lambda r, e: "STATUS schedule=1 next=21:00:00 route=01 batt=13500 busy=0" in e)
    case(f"{lang}: route C, schedule on -> yes", {"lang": lang, "schedule": True, "slow": True}, ("route", "C"),
         lambda r, e: r.mode == "driving" and r.sel == 2 and r.answer == "ja")
    case(f"{lang}: route B, schedule off -> no", {"lang": lang, "schedule": False}, ("route", "B"),
         lambda r, e: r.mode == "driving" and r.sel == 1 and r.answer == "nee")
    case(f"{lang}: manual drive and back", {"lang": lang, "schedule": True, "slow": True}, ("manual",),
         lambda r, e: r.mode == "home" and r.schedule and r.drive_events[-1] == 7 and "MANUAL L and direction left=1 right=0 forward=0" in e and "RESULT ok" in e)
    case(f"{lang}: route from the main menu", {"lang": lang, "schedule": False, "mode": "mainmenu"}, ("route", "A"),
         lambda r, e: r.mode == "driving" and r.sel == 0)
    case(f"{lang}: driving: nothing pressed", {"lang": lang, "mode": "driving"}, ("route", "A"), lambda r, e: r.pressed == [] and "RESULT busy" in e)
    case(f"{lang}: a stop", {"lang": lang, "mode": "driving"}, ("stop",),
         lambda r, e: r.pressed == ["start_stop"] and r.stopped and r.mode == "abort")

# Called off after a step: no further key, and the robot is put back as it was; once Start was pressed the route runs.
CANCELLED = "RESULT cancelled"
case("cancel while connecting: nothing pressed", {"schedule": True}, ("route", "C"), cancel_at=CONNECT,
     ok=lambda r, e: r.pressed == [] and r.mode == "home" and r.schedule and CANCELLED in e)
case("cancel before anything: not even connected", {"schedule": True}, ("route", "C"), cancel_at=-1,
     ok=lambda r, e: r.pressed == [] and CANCELLED in e)
case("cancel after connect: nothing pressed for the route", {"schedule": True}, ("route", "C"), cancel_at=READ,
     ok=lambda r, e: r.pressed == [] and r.mode == "home" and r.schedule and CANCELLED in e)
for slow in (False, True):
    for at in (SCHEDULE_OFF, MENU):
        case(f"cancel at step {at}{' (slow)' if slow else ''}: back home, schedule on again, nothing started",
             {"schedule": True, "slow": slow}, ("route", "D"), cancel_at=at,
             ok=lambda r, e: r.mode == "home" and r.schedule and r.answer is None and "start_stop" in r.pressed
             and not {"soft1", "soft3"} & set(r.pressed) and "OWED -1" in e and CANCELLED in e)
case("cancel with the route selected: Start goes at once then, the route runs", {"schedule": True}, ("route", "D"), cancel_at=SELECT,
     ok=lambda r, e: r.mode == "driving" and r.answer == "ja" and "RESULT ok" in e)
case("cancel a check with the route selected: back home", {"schedule": True}, ("check", "D"), cancel_at=SELECT,
     ok=lambda r, e: r.mode == "home" and r.schedule and r.answer is None)
case("cancel after Start: too late, the route runs", {"schedule": True}, ("route", "C"), cancel_at=START,
     ok=lambda r, e: r.mode == "driving" and r.answer == "ja" and "RESULT ok" in e)
case("cancel the schedule switch after connect: unchanged", {"schedule": True}, ("schedule", "off"), cancel_at=READ,
     ok=lambda r, e: r.pressed == [] and r.schedule and CANCELLED in e)
case("cancel manual control in the route menu: Nee never needed, back home, schedule on", {"schedule": True}, ("manual",), cancel_at=MENU,
     ok=lambda r, e: r.mode == "home" and r.schedule and "soft1" not in r.pressed and "MANUAL" not in e and CANCELLED in e)
case("cancel reading routes after schedule off: back home, schedule on", {"schedule": True}, ("routes",), cancel_at=SCHEDULE_OFF,
     ok=lambda r, e: r.mode == "home" and r.schedule and "ROUTES" not in e and CANCELLED in e)
# Back to the home screen from any screen that asks nothing.
case("submenu left open: Esc to the main menu, then home, route started", {"schedule": False, "mode": "submenu"}, ("route", "B"),
     ok=lambda r, e: r.pressed[0] == "back" and r.mode == "driving" and r.sel == 1 and "RESULT ok" in e)
case("submenu left open: schedule switched from there", {"schedule": False, "mode": "submenu"}, ("schedule", "on"),
     ok=lambda r, e: r.mode == "home" and r.schedule and "RESULT ok" in e)
# An unexpected screen halfway: back home, the schedule as before, and all of it once more.
for slow in (False, True):
    case(f"notice instead of the route menu{' (slow)' if slow else ''}: back home, route started the second time",
         {"schedule": True, "stray": 1, "slow": slow}, ("route", "C"),
         ok=lambda r, e: not r.stray and r.mode == "driving" and r.sel == 2 and r.answer == "ja" and "RESULT ok" in e)
case("unexpected screen twice: robot back as found, error", {"schedule": True, "stray": 2}, ("route", "C"),
     ok=lambda r, e: not r.stray and r.mode == "home" and r.schedule and r.answer is None and "RESULT unexpected" in e)
case("notice instead of the route menu: manual control the second time", {"schedule": True, "stray": 1}, ("manual",),
     ok=lambda r, e: not r.stray and "MANUAL start" in e and r.mode == "home" and r.schedule and "RESULT ok" in e)
case("notice instead of the route menu: routes read the second time", {"schedule": False, "stray": 1}, ("routes",),
     ok=lambda r, e: not r.stray and "ROUTES A=1|B=2 3|C=1 2 3|D=4" in e and r.mode == "home" and not r.schedule)
case("charger control (L / R like a question): nothing pressed", {"schedule": False, "mode": "charger"}, ("route", "A"),
     ok=lambda r, e: r.pressed == [] and "RESULT busy" in e)

# Drive onto the charger (HANDM. LADER): one Enter after HANDBEDIENING.
for cmd in ("charger", "charger-leave"):
    case(f"{cmd}: manual control, Enter, side R, Start held, back home, schedule on again", {"schedule": True}, (cmd,),
         lambda r, e: r.pressed[1:6] == ["enter", "enter", "soft1", "enter", "soft3"] and r.charger_side == "R"
         and r.drive_events[0] == 0 and r.drive_events[-1] == 7 and r.mode == "home" and r.schedule and "RESULT ok" in e
         and "CHARGER start left=1 right=0 volt=13.5 amp=0.1" in e and "CHARGER R left=0 right=1" in e)
# Back home a screen at a time, the next Esc as soon as the robot takes it: it never waits 4 s for a screen that does
# not come. Half drawn, the screen of driving by hand looks like a question.
for cmd in ("manual", "charger"):
    case(f"slow robot: {cmd}, and back home without a wait", {"schedule": True, "slow": True}, (cmd,),
         lambda r, e: r.mode == "home" and r.schedule and not r.ignored and r.took < 10 and "RESULT ok" in e)
case("charger while driving a route: nothing pressed", {"mode": "driving"}, ("charger",), lambda r, e: r.pressed == [] and "RESULT busy" in e)
case("next session pays back: HANDM. LADER -> home, schedule on", {"schedule": False, "mode": "charger"}, ("connect",), owed=1,
     ok=lambda r, e: r.mode == "home" and r.schedule and "OWED -1" in e)
case("status on HANDM. LADER: busy, schedule off", {"schedule": False, "mode": "charger"}, ok=lambda r, e: "schedule=0" in e and "busy=1" in e)

if __name__ == "__main__":
    build()
    with ThreadPoolExecutor(16) as pool:   # the cases wait on the robot's timing, not on the CPU
        runs = list(pool.map(lambda c: drive(c[1], cmd=c[2], **c[4]), CASES))
    for (name, _, _, ok, _), (r, e) in zip(CASES, runs):
        check(name, ok(r, e), e)
    exe = build_replay()
    replay(exe)
    pages(exe)
    print("all core tests passed")
