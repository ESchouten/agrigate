"""A simulated Discovery: its panel, as far as the driver uses it. The screens and texts are those of a real
robot (captures/). It shares no code with the driver on purpose: it is an independent check of it.
"""
import os
import struct
import threading
import time
from dataclasses import dataclass

from cryptography.hazmat.primitives import padding
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

from fake_pages import Pages


def core_key() -> bytes:
    """The key that the driver here is built with: the build secret (../../secrets.h), else the test key, as in
    ../src/DiscoveryPin.cpp."""
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "secrets.h")
    if os.path.exists(p):
        for line in open(p):
            if line.startswith("#define LELY_APP_KEY "):
                return bytes.fromhex(line.split('"')[1].replace("\\x", ""))
    return b"AgrigateTestKey!"


APP_KEY = core_key()


def decrypt_pin(blob: bytes) -> str:
    dec = Cipher(algorithms.AES(APP_KEY), modes.CBC(bytes(16))).decryptor()
    data = dec.update(blob) + dec.finalize()
    unpad = padding.PKCS7(128).unpadder()
    return (unpad.update(data) + unpad.finalize()).decode()


def encrypt_pin(pin: str) -> bytes:
    pad = padding.PKCS7(128).padder()
    enc = Cipher(algorithms.AES(APP_KEY), modes.CBC(bytes(16))).encryptor()
    return enc.update(pad.update(pin.encode()) + pad.finalize()) + enc.finalize()


# What routes A to D are made of (HANDM. ROUTE); 0: none.
ROUTE_PARTS = [[1, 0, 0], [2, 3, 0], [1, 2, 3], [4, 0, 0]]
ROUTES = 14   # so many it knows
BEGIN = 20 * 3600 + 21 * 60 + 19   # what its clock says when it is made: 20:21:19
DAY = 24 * 3600


@dataclass
class Driven:
    """A run it drove, by its own clock, in seconds since the midnight before it was made."""
    number: int
    route: int
    begin: float
    end: float


@dataclass
class Msg:
    msg_id: int
    address: int
    sender: int
    payload: bytes = b""

    def to_bytes(self) -> bytes:
        return struct.pack("<HHHH", self.msg_id, self.address, self.sender, len(self.payload)) + self.payload


def parse(buf: bytearray):
    out = []
    while len(buf) >= 8:
        mid, addr, snd, n = struct.unpack_from("<HHHH", buf)
        if len(buf) < 8 + n:
            break
        out.append(Msg(mid, addr, snd, bytes(buf[8:8 + n])))
        del buf[:8 + n]
    return out


def can_records(payload: bytes):
    if len(payload) % 16 == 0:
        for o in range(0, len(payload), 16):
            yield payload[o + 4:o + 12], payload[o + 12]


KEY = {1: "back", 2: "soft2", 4: "soft1", 16: "prog", 8: "up", 32: "down", 64: "soft3", 128: "enter", 256: "start_stop"}


def can(d, ln=8):
    return struct.pack("<I", 0x3E1) + bytes(d) + bytes(8 - len(d)) + bytes([ln, 0, 0, 0])


def text(y, x, s, inverse=0):
    b = s.encode() + b"\0"
    out = [can([3, 30, y, x, inverse])]
    for i in range(0, len(b), 6):
        out.append(can([3, 31] + list(b[i:i + 6])))
    return out


# Its texts per language. nl and en are from a real robot (captures/), but for the English question about the
# schedule, which is made up. "xx" is nonsense of the same shape: the driver goes by the layout alone.
TEXTS = {
    "nl": dict(home="Vlg rit:\rRoute  :\rActie  :\rActienr:\rRitnr  :\rAccu   :", menu="HANDM. ROUTE",
               main=["Werken", "Routes", "Testen", "Instellingen", "Alarmen", "Service"],
               safety=("VEILIGHEIDWAARSCHUW.", "Handmatige bediening\ris alleen toegestaan\rmet zicht op het\rvoertuig. Bevestig?"),
               question="Tijdpad na rijden\rroute aanzetten?", stopped="ROUTE GESTOPT", abort="Route stop gezet:\rroute afmaken?", pause="Pauze", yes="Ja", no="Nee", manual="HANDBEDIENING",
               drive=("ROUTE->TIJDPAD", "Route  :\rRitnr  :\rActie  :\rActienr:")),
    "en": dict(home="NextRun:\rRoute  :\rAction :\rAct.nr :\rRunnr  :\rBattery:", menu="MANUAL ROUTE",
               main=["Work", "Routes", "Test", "Settings", "Alarms", "Service"],
               safety=("SAFETY WARNING", "Manual operation is\rpermitted only with a\rclear overview of the\rvehicle. Confirm?"),
               question="Timepath on after\rdriving route?", stopped="ROUTE STOPPED", abort="Route stopped:\rfinish route?", pause="Pause", yes="Yes", no="No", manual="MANUAL CONTROL",
               drive=("ROUTE->TIMEPATH", "Route  :\rRunnr  :\rAction :\rAct.nr :")),
    "xx": dict(home="Qzx wv:\rKlopf  :\rMurx   :\rMurxnr :\rFrp    :\rZzzt   :", menu="QQQQQ QQQQQ",
               main=["Aaaa", "Bbbbbb", "Ccccc", "Ddddddddd", "Eeeeee", "Ffffff"],
               safety=("XXXXXX XXXXXXX", "Blah blah blah\rblah blah blah\rblah blah\rblah. Blah?"),
               question="Blah blah blah\rblah blah?", stopped="QQQQQ QQQQQQ", abort="Blah blah blah:\rblah blah?", pause="Pff", yes="Oui", no="Non", manual="ZZZZZZZZZZ",
               drive=("QQQQ->QQQQ", "Klopf  :\rFrp    :\rMurx   :\rMurxnr :")),
}


class FakeRobot:
    """With a clock (time.time, or a test's own) its time goes on, and it drives the runs of its time path and those it is
    told to, step by step, which it keeps in `driven`. Without one it stands still at 20:21:19, where a test puts it."""

    def __init__(self, on=None, *, schedule=True, mode="home", version=b"DIS0018T4", slow=False, after=0.0, lang="nl", stop_asks=True, silent_pins=0, mute_after_pin=0, stray=0, next_run="21:00:00", step=None, step_s=120, clock=None, path=None):
        self.on, self.schedule, self.mode, self.sel = on, schedule, mode, 0   # on: who gets what it sends
        self.next_run = next_run
        self.route, self.number = 1, 10   # that it drives or drives next, and of its last run: that this counts them all is assumed
        self.step = step           # of that route; on the home screen: a run of its own schedule
        self.step_s = step_s       # so many seconds for each
        self.clock, self.driven = clock, []
        self._made, self._seen, self._left = clock and clock(), BEGIN, 0   # _seen: what it did is known until then
        self.version, self.pressed, self.answer, self.images_sent = version, [], None, 0
        self._images_announced = False
        self.ignored = []          # keys that came while the robot was still redrawing (slow mode)
        # driven by hand (HANDBEDIENING): soft keys toggle, Start held = drive
        self.left = self.right = False
        self.forward = True
        self.charger_side = "L"   # HANDM. LADER: the side the robot keeps
        self.stopped = False       # a running route was stopped with Start/Stop
        self.stop_asks = stop_asks # Stop during a route asks "route afmaken?" 
        self.silent_pins = silent_pins  # this many PIN requests get no answer (a link that came up silent)
        self.mute_after_pin, self._muted = mute_after_pin, False   # this many links: PIN ok, then nothing
        self.stray = stray         # this many Enters on the home screen pop up a notice instead of the menu
        self.drive_events = []     # Start/Stop events in HANDBEDIENING: 0 down, 1 repeat, 7 up
        self.t = TEXTS[lang]
        self.main_sel = 3          # main menu (Instellingen highlighted, as seen): Werken, Routes, Testen, Instellingen, Alarmen, Service
        self.parts, self.saved_parts = [list(p) for p in ROUTE_PARTS], [list(p) for p in ROUTE_PARTS]
        self.field = None          # the one of the three routes of A to D that is being changed
        self.pages = Pages(lang, can, text)   # the menu Routes (mode "pages")
        self.pages.path = path or self.pages.path   # its schedule
        self._buf = bytearray()
        # slow: as a real robot over Bluetooth LE. A redraw arrives in pieces over ~0.5 s, and keys
        # pressed before its last piece is sent are ignored.
        # after: it also ignores keys for that many seconds after the last piece.
        self.slow, self.after, self._busy_until, self._lock = slow, after, 0.0, threading.RLock()
        self._live = False
        # slow: the first screen comes after the splash image (about a second), which Esc ends at once
        # (splash_skipped)
        self._splash, self.splash_skipped = slow, False
        if mode in ("driving", "abort"):
            self.drive(self.route, BEGIN, mode)
            self.step = step or self.step

    def _live_values(self):
        # A real home screen writes the battery voltage again about every 250 ms, and the clock every
        # second, also when nothing else changes. On the page of a step of a route a value blinks.
        n = 0
        while self._live:
            time.sleep(0.05)
            if time.monotonic() < self._busy_until:
                continue
            was = self.mode, self.step
            self._go_on()
            n += 1
            if (self.mode, self.step) != was:
                self.draw()
            elif self.mode == "home" and n % 5 == 0:
                self._send(*(text(3, 4, self._time() if self.clock else f"20:21:{n // 20 % 60:02}", int(self.schedule)) if n % 20 == 0 else []), *text(54, 76, "13500"))
            elif self.mode == "pages" and n % 8 == 0:
                self._send(*self.pages.blink())

    def now(self):
        """Its clock, in seconds since the midnight before it was made."""
        return BEGIN + (self.clock() - self._made if self.clock else 0)

    def _time(self):
        s = int(self.now()) % DAY
        return f"{s // 3600:02}:{s // 60 % 60:02}:{s % 60:02}"

    def _steps(self):
        return self.pages.steps.get(self.route) or self.pages.steps[1]

    def drive(self, route, begin, mode="driving"):
        """[mode] is "home" for a run of its time path: a real robot keeps that screen then."""
        with self._lock:
            self.mode, self.route, self.number, self.step = mode, route, self.number + 1, 1
            self.driven.append(Driven(self.number, route, begin, begin + len(self._steps()) * self.step_s))

    def _go_on(self):
        """What it did since the last time, by its clock."""
        with self._lock:
            now = self.now() if self.clock else self._seen
            while self._seen < now:
                if self.step:
                    if self.mode not in ("home", "driving"):   # it was stopped
                        break
                    left = self.driven[-1].end - now
                    if left > 0:
                        self.step = max(1, len(self._steps()) - int(left / self.step_s))
                        break
                    if self.mode == "driving":
                        self.schedule = self.answer == "ja"
                    self.mode, self.step, self._seen = "home", None, max(self._seen, self.driven[-1].end)
                due, route = min(((self._seen + ((h * 3600 + m * 60 - self._seen) % DAY or DAY), route) for h, m, route, _, on in self.pages.path if on), default=(None, None))
                if not due:
                    break
                if due > now:
                    self.route, self.next_run = route, f"{int(due) % DAY // 3600:02}:{int(due) // 60 % 60:02}:00"
                    break
                self._seen = due
                if self.mode == "home" and self.schedule:   # else it passes that one over
                    self.drive(route, due, "home")
            self._seen = now

    def _send(self, *frames):
        self._out(Msg(1536, 244, 245, b"".join(frames)).to_bytes())

    def _out(self, data):
        with self._lock:
            try:
                self.on(data)
            except (OSError, ValueError):   # client already gone (slow-mode thread)
                self._live = False

    def draw(self):
        self._go_on()
        f = [can([3, 1])]
        t = self.t
        if self.mode not in ("mainmenu", "pages"):   # the frame around the title, and that around it all
            f += [can([3, 33, 0, 0, 12, 127]), can([3, 33, 0, 0, 63, 127])]
        if self.mode == "home":
            # in the real robot's order (captures/): labels, header bar, ON/OFF, values, and
            # last the clock and the battery voltage
            f += text(14, 4, t["home"]) + [can([3, 36, 15, 123, 70])] + ([can([3, 37, 1, 1, 11, 126])] if self.schedule else [])
            f += text(3, 105, " ON" if self.schedule else "OFF", int(self.schedule))
            f += text(46, 76, f"{self.number:5}") + text(14, 58, self.next_run) + text(22, 94, f"{self.route:02}") + text(38, 76, f"{self.step or '-':>5}")
            f += text(30, 48, "------------") + text(3, 4, self._time(), int(self.schedule)) + text(54, 76, "13500")
        elif self.mode == "mainmenu":
            for i, m in enumerate(t["main"]):
                f += text(4 + 8 * i, 0, f" {m:<15}")
            f += [can([3, 37, 4 + 8 * self.main_sel, 0, 8, 128, 3])]
        elif self.mode == "menu":
            f += text(3, 28, t["menu"]) + self._menu_rows()
            f += [can([3, 33, 51, 0, 12, 42, 1]), can([3, 33, 51, 42, 12, 43, 1]), can([3, 33, 51, 85, 12, 42, 1])]
            f += text(54, 6, "Reset") + text(54, 52, "Save") + text(54, 103, ">")
            f += [can([3, 36, 15, 123, 71])]
            f += [can([3, 37, 16 + 8 * self.sel, 19, 8, 90, 1])] + self._cursor()   # selection drawn last
        elif self.mode == "safety":
            f += text(3, 4, t["safety"][0]) + text(14, 1, t["safety"][1])
            f += [can([3, 33, 51, 0, 12, 42, 3]), can([3, 33, 51, 85, 12, 42, 1])]
            f += text(54, 15, t["yes"]) + text(54, 97, t["no"])
        elif self.mode == "manual":   # as captured (op 33 box, op 36 image, op 37 invert)
            f += text(3, 25, t["manual"]) + [can([3, 36, 16, 49, 13])]
            f += [can([3, 33, 51, 0, 12, 42, 1]), can([3, 33, 51, 85, 12, 42, 1])]
            f += text(54, 18, "L") + text(54, 103, "R") + [can([3, 36, 53, 58, 16 if self.forward else 15])]
            if self.left: f += [can([3, 37, 52, 1, 11, 41, 2])]
            if self.right: f += [can([3, 37, 52, 86, 11, 41, 2])]
        elif self.mode == "abort":   # after Stop during a route, as captured
            f += text(3, 25, t["stopped"]) + text(16, 4, t["abort"])
            f += [can([3, 33, 51, 0, 12, 42, 3]), can([3, 33, 39, 42, 12, 43, 1]), can([3, 33, 42, 42, 12, 43, 3]),
                  can([3, 33, 51, 85, 12, 42, 1])]
            f += text(54, 15, t["yes"]) + text(42, 52, "HAND") + text(54, 49, t["pause"]) + text(54, 97, t["no"])
        elif self.mode == "notice":   # at login until Esc, as captured
            f += [can([3, 33, 0, 0, 63, 127, 1]), can([3, 33, 0, 0, 12, 127, 1])]
            f += text(3, 43, "MELDING") + text(22, 1, "Route is niet volgens\rspecificaties!!\r-minder betrouwbaar\r-zie routeanalyse\r-zie handleiding")
        elif self.mode == "submenu":   # a settings list someone left open (Instellingen > ...): title, rows, no answers
            f += text(3, 28, "INSTELLINGEN") + text(14, 4, "RealTime Klok") + text(22, 4, "Taal") + text(30, 4, "Gyroscoop")
        elif self.mode == "charger":   # HANDM. LADER: L / R on the bottom row, like a question
            left = self.charger_side == "L"   # the numbers of the robot at the charger and of the battery are made up
            f += text(3, 25, "HANDM. LADER") + text(34, 4 if left else 82, "13.5 V") + text(42, 4 if left else 82, " 0.1 A")
            f += [can([3, 36, 16, 49, 90 if left else 91]), can([3, 36, 14, 9 if left else 87, 92]), can([3, 36, 15, 123, 73])]
            f += [can([3, 33, 51, 0, 12, 42, 1]), can([3, 33, 51, 85, 12, 42, 1])]
            f += text(54, 18, "L") + text(54, 103, "R")
            f += [can([3, 37, 52, 1, 11, 41, 2]) if self.charger_side == "L" else can([3, 37, 52, 86, 11, 41, 2])]
        elif self.mode == "gyro":   # after it was switched on, in English on a Dutch robot too; the numbers of the wheel are made up
            f += text(3, 21, "Calibrate Gyro") + text(18, 21, "NIET BEWEGEN!!") + text(32, 10, "Gyro:") + text(40, 10, "Temp:")
            f += text(32, 82, "-30.215") + text(40, 82, "530.529") + [can([3, 36, 38, 54, 93])]
        elif self.mode == "pages":
            f += self.pages.draw()
        elif self.mode == "question":
            f += text(3, 28, t["menu"]) + text(14, 4, t["question"])
            f += text(54, 15, t["yes"]) + text(54, 97, t["no"])
        else:
            f += text(3, 20, t["drive"][0]) + text(14, 4, t["drive"][1])
            f += text(14, 90, f"{self.route}") + text(22, 90, f"{self.number}") + text(30, 48, f"{self._steps()[self.step - 1][0]:<12}") + text(38, 76, f"{self.step:5}")
        self._show(f)

    def _show(self, f):
        """Sends a page, or the part of it that changed; a slow robot in pieces."""
        if (self.slow or self.clock) and not self._live:
            self._live = True
            threading.Thread(target=self._live_values, daemon=True).start()
        if not self.slow or not f:
            self._send(*f)
            return
        splash_end = 0.0
        if self._splash:
            self._send(can([3, 1]), can([3, 36, 0, 0, 10]))
            splash_end = time.monotonic() + 1.0
        self._busy_until = time.monotonic() + 60

        def pieces():                 # four pieces, 0.12 s apart; done drawing with the last one
            while self._splash and time.monotonic() < splash_end:
                time.sleep(0.01)
            self._splash = False
            n = (len(f) + 3) // 4
            for i in range(0, len(f), n):
                time.sleep(0.12)
                if i + n >= len(f):
                    self._busy_until = time.monotonic() + self.after
                self._send(*f[i:i + n])
        threading.Thread(target=pieces, daemon=True).start()

    def _menu_rows(self):
        f = []
        for i, L in enumerate("ABCD"):
            f += text(16 + 8 * i, 19, f" {L} ->  {'  '.join(str(p or '-') for p in self.parts[i])} ")
        return f

    def _cursor(self):
        """The field that is being changed is written again, not inverted: it blinks on a real robot."""
        if self.field is None:
            return []
        return text(16 + 8 * self.sel, 55 + 18 * self.field, f"{self.parts[self.sel][self.field] or '-':>2}")

    def write(self, frame):
        """What the line brings it."""
        self._buf.extend(frame)
        for msg in parse(self._buf):
            if msg.msg_id == 2000:
                self._out(Msg(2001, 244, 57, b"\xaf\x00\xa0\x00stal\x00").to_bytes())
            elif msg.msg_id == 2018 and self.silent_pins:
                self.silent_pins -= 1
            elif msg.msg_id == 2018:
                ok = bool(msg.payload) and decrypt_pin(msg.payload) == "4321"
                self._muted = ok and self.mute_after_pin > 0
                self.mute_after_pin -= self._muted
                self._out(Msg(2020, 244, 57, bytes([ok])).to_bytes())
            elif msg.msg_id == 1536 and not self._muted:
                for d, ln in can_records(msg.payload):
                    self._can(d, ln)

    def _can(self, d, ln):
        if d[0] == 2 and d[1] == 2:                      # connect -> ask image version
            self._send(can([5, 0, 4, 0], 2))
        elif d[0] == 5 and d[1] == 1 and d[2] == 1:      # 2nd half of our version reply
            self._got_v2 = bytes(d[3:7])
        elif d[0] == 5 and d[1] == 1 and d[2] == 0:
            self._got_v1 = bytes(d[3:8])
        elif d[0] == 5 and d[1] == 3:
            if self._images_announced:            # the ready after the image count asks for the images
                self._images_announced = False
            else:
                self.draw()
        ev, key = struct.unpack_from("<HH", d)
        if hasattr(self, "_got_v2"):
            got = self._got_v1 + self._got_v2
            del self._got_v2
            if got == self.version:
                self._send(can([5, 2, 0, 0]))
            else:
                self.images_sent = 52
                self._images_announced = True
                self._send(can([5, 2, 1, 52]), *[can([5, 6, i, i]) for i in range(52)],
                           can([5, 4, 0] + list(self.version[:5])), can([5, 4, 1] + list(self.version[5:9])), can([5, 2, 0, 0]))
        if ln == 4 and self.mode in ("manual", "charger") and KEY.get(key) == "start_stop":
            self.drive_events.append(ev)
            return
        if ln != 4 or ev != 0 or key not in KEY:
            return
        k = KEY[key]
        if self._splash and k == "back":
            self._splash, self.splash_skipped = False, True
            return
        if self.slow and time.monotonic() < self._busy_until:
            self.ignored.append(k)
            return
        self.pressed.append(k)
        self._go_on()
        if self.mode == "home":
            # the real robot only leaves the home screen while the schedule is off
            if k == "start_stop": self.schedule = not self.schedule
            elif k == "enter" and not self.schedule and self.stray:
                self.stray -= 1
                self.mode = "notice"
            elif k == "enter" and not self.schedule: self.mode = "menu"
            elif k == "back" and not self.schedule: self.mode = "mainmenu"
        elif self.mode == "mainmenu":
            if k in ("up", "down"):   # real robot: XOR invert at the old and the new row only
                old = self.main_sel
                self.main_sel = min(5, old + 1) if k == "down" else max(0, old - 1)
                if old != self.main_sel:
                    self._send(can([3, 37, 4 + 8 * old, 0, 8, 128, 3]), can([3, 37, 4 + 8 * self.main_sel, 0, 8, 128, 3]))
                return
            elif k == "enter" and self.main_sel == 0: self.mode = "home"
            elif k == "enter" and self.main_sel == 1:
                self.mode = "pages"
                self.pages.routes()
        elif self.mode == "pages":
            sends = self.pages.press(k)
            if sends is not None:
                self._show(sends)
                return
            self.mode = "mainmenu"
        elif self.mode == "menu":
            if k in ("soft1", "soft2", "soft3") or (k in ("up", "down") and self.field is not None):
                was, row = self._cursor(), self.parts[self.sel]
                if k == "soft1":     # Reset
                    self.parts = [list(p) for p in self.saved_parts]
                elif k == "soft2":   # Save
                    self.saved_parts = [list(p) for p in self.parts]
                elif k == "soft3":
                    self.field = 0 if self.field is None else self.field + 1 if self.field < 2 else None
                else:
                    row[self.field] = (row[self.field] + (1 if k == "up" else -1)) % (ROUTES + 1)
                if k in ("soft1", "soft2"):
                    self.field = None
                    self.draw()
                else:                # only the field: the one it leaves is inverted again
                    self._send(*(can(list(c[4:8]) + [1]) if c[5] == 30 else c for c in was), *self._cursor())
                return
            if k in ("up", "down"):   # like Instellingen (captures/): rows redrawn, the invert after its row
                self.sel = min(3, self.sel + 1) if k == "down" else max(0, self.sel - 1)
                rows = self._menu_rows()
                at = 4 * (self.sel + 1)   # a row is 4 records
                self._send(*rows[:at], can([3, 37, 16 + 8 * self.sel, 19, 8, 90, 1]), *rows[at:])
                return
            elif k == "back": self.mode, self.field = "home", None
            elif k == "start_stop": self.mode = "question"
            elif k == "enter": self.mode = "safety"
        elif self.mode == "safety":
            if k == "soft1": self.mode = "manual"
            elif k == "soft3": self.mode = "menu"
        elif self.mode == "manual":
            # the real robot only sends the change, not a new screen
            if k == "soft1":
                self.left = not self.left
                self._send(can([3, 37, 52, 1, 11, 41, 2]))
            elif k == "soft2":
                self.forward = not self.forward
                self._send(can([3, 36, 53, 58, 16 if self.forward else 15]))
            elif k == "soft3":
                self.right = not self.right
                self._send(can([3, 37, 52, 86, 11, 41, 2]))
            elif k == "back":
                self.mode = "menu"
            elif k == "enter":   # assumed, of the robot's manual: the next menu after driving by hand
                self.mode = "charger"
            if k not in ("back", "enter"):
                return
        elif self.mode == "charger":   # the side, L / R, is kept by the robot; Esc assumed back to manual
            if k in ("soft1", "soft3"):
                self.charger_side = "L" if k == "soft1" else "R"
            elif k == "back":
                self.mode = "manual"
        elif self.mode == "notice" and k == "back":
            self.mode = "home"
        elif self.mode == "submenu" and k == "back":
            self.mode, self.main_sel = "mainmenu", 3
        elif self.mode == "question" and k in ("soft1", "soft3"):
            self.answer = "ja" if k == "soft1" else "nee"
            self.drive(self.parts[self.sel][0], self.now())   # what it shows during the parts after that was not seen
        elif self.mode == "driving" and k == "back":
            self.mode = "STOPPED-BY-ESC"
        elif self.mode == "driving" and k == "start_stop":
            # Stop during a route: it stops at once and asks "Route gestopt. Route afmaken? Ja / Pauze / Nee"
            # (stop_asks).
            self.stopped = True
            self._left, self.driven[-1].end = self.driven[-1].end - self.now(), self.now()
            if self.stop_asks:
                self.mode = "abort"
            else:
                self.mode, self.step, self.schedule = "home", None, False
        elif self.mode == "abort" and k == "soft1":    # Ja = finish the route: drives on
            self.mode, self.stopped, self.driven[-1].end = "driving", False, self.now() + self._left
        elif self.mode == "abort" and k == "soft2":    # Pauze (assumed: middle)
            self.mode = "paused"
        elif self.mode == "abort" and k == "soft3":    # Nee: route over, the schedule off (seen)
            self.mode, self.step, self.schedule = "home", None, False
        self.draw()
