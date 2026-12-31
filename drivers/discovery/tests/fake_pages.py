"""The simulated robot's menu Routes: a new route, the time path, and every other page that a recording of the
maker's own app on a real robot shows, and the pages to change a route, as the log of another real robot tells them. Texts and
places are those (Dutch; English and "xx", nonsense, are made up).

Not from a real robot, as a recording does not tell: the numbers of the pictures of the corners (CORNERS), the page of a
step that takes in water, and what changing a step looks like. The keys for that are those of the maker's manual ("<" to
the value, Up or Down, Esc, Yes); how much one press is (`press_by`), where it asks whether to keep it (`asks`: after the
"step", after its "steps", or None: it does not) and with how many answers (`answers`) are up to a test.
"""
import codecs
from decimal import Decimal

# (the numbers of the pictures are made up)
CORNERS = {side: [[20 + 12 * i + 3 * page + col for col in range(3)] for page in range(4)] for i, side in enumerate("RL")}
BOX = {False: 83, True: 82}   # water in the time path, as a real robot sends it
ARROW = 16

# the angle of each corner, by page and column; None: another way to turn, without one in the picture
ANGLES = [[None, 90, None], [5, 25, None], [45, 60, None], [90, 90, None]]

TEXTS = {
    "nl": dict(routes="Routes", items=["Nieuwe route", "Wissen route", "Tijdspad", "Blokkade route", "Route analyse", "Snelheid route", "Snelheid actie",
                                       "Beepfrequ route", "Route kopieëren", "Route wijzigen", "Wiel correctie", "Backup route", "Sproeier route"],
               new="Nieuwe route", number="Routenummer:", first="Zet Discovery\reerst in lader!", charger="LADER", notice="MELDING", alarm="ALARM",
               bumps="LET OP: Botspunten!\rProgrammeer zoveel\rmogelijk botspunten.\rPR-toets==langzaam\rDiscovery stopt zelf!", what=["Nieuwe acties", "Bestaande route"],
               choose="Actie keuze", actions=["Watervullen", "Wandvolgen L", "Wandvolgen R", "Rechtuit", "Hoek R -->", "Hoek L <--", "Ultrasoon L", "Lader", "Wachttijd"],
               nr="Actienr:", dist="RitDst :", corner="Hoek", angle="HOEK   :", radius="STRAAL :", back="BACK   :", time="Tijd   :\r(min)", loading="Laden  :",
               stopped="Status:\rRitDst :", hand="Hand stop", cancel="ANNUL", keep="Nieuwe route\ropslaan?", yes="Ja", no="Nee", delete="Delete route",
               path="TIJD ROUTE WATER", on="AAN", off="UIT", saving="OPSLAAN....", same="Er zijn de-\rzelfde\rtijdstippen!", day="Het tijdpad bevat\r 19 % rijtijd.\r {} Routes per dag",
               block="Blokkade route", spray="Sproei route", wheel="Wiel correctie", all="Alle afstanden +/- %", correction="correctie:  0.0 %",
               change="Route wijzigen", reset="Reset wijzigen", route="Route", units="Let op eenheden:\rAfstanden --> meters\rUltraafst.--> mm\rGyro/hoek --> graden\rStraal    --> mm",
               side="Zijde", left="Links", right="Rechts", run="Rit", turn="Hoek", curve="Straal"),
    "en": dict(routes="Routes", items=["New route", "Delete route", "Timepath", "Block route", "Route analysis", "Speed route", "Speed action",
                                       "Beep freq route", "Copy route", "Modify route", "Wheel correction", "Backup route", "Spray route"],
               new="New route", number="Routenumber:", first="Put Discovery\rin charger first!", charger="CHARGER", notice="MESSAGE", alarm="ALARM",
               bumps="NOTE: bump points!\rProgram as many\rbump points as\rpossible.\rDiscovery stops!", what=["New actions", "Existing route"],
               choose="Select action", actions=["Fill water", "Follow wall L", "Follow wall R", "Straight", "Corner R -->", "Corner L <--", "Ultrasonic L", "Charger", "Wait"],
               nr="Act.nr :", dist="RunDst :", corner="Corner", angle="ANGLE  :", radius="RADIUS :", back="BACK   :", time="Time   :\r(min)", loading="Charge :",
               stopped="Status:\rRunDst :", hand="Hand stop", cancel="CANCEL", keep="Save new\rroute?", yes="Yes", no="No", delete="Delete route",
               path="TIME ROUTE WATER", on="ON", off="OFF", saving="SAVING....", same="There are\requal times!", day="The timepath has\r 19 % driving.\r {} Routes a day",
               block="Block route", spray="Spray route", wheel="Wheel correction", all="All distances +/- %", correction="correction: 0.0 %",
               change="Modify route", reset="Modify reset", route="Route", units="Note the units:\rDistances --> metres\rUltradist.--> mm\rGyro/angle--> degrees\rRadius    --> mm",
               side="Side", left="Left", right="Right", run="Run", turn="Angle", curve="Radius"),
}
TEXTS["xx"] = {k: [codecs.encode(i, "rot13") for i in v] if isinstance(v, list) else codecs.encode(v, "rot13") for k, v in TEXTS["nl"].items()}
# What its Dutch does not translate either. So are the codes behind the name of a step (_DST), taken to be the same in every language.
SAME = dict(wall="Ultra", gyro="Gyro.S", reverse="Back")
CALLED = {"WATERVULLEN": "FILL_WATER", "WANDVOLG": "WALLFLW", "HOEK": "CORNER", "RECHTUIT": "STRAIGHT", "LADER": "CHARGER"}


def called(step, lang):
    """The name of that step, in Dutch, in another language of the robot."""
    word, _, code = step.partition("_")
    return "_".join(filter(None, [word if lang == "nl" else CALLED.get(word, word) if lang == "en" else codecs.encode(word, "rot13"), code]))


# What route 1 and 2 are made of, as the route editor tells it: a barn that is made up, two alleys of 20 m.
WATER = ("WATERVULLEN", dict(side="left", run="0.00", reverse="0.50"))
RIGHT, ROUND = (("HOEK", dict(turn=angle, reverse="0.00", curve="0")) for angle in ("90.0", "180.0"))
ACROSS = ("RECHTUIT_DST", dict(run="3.00", gyro="0.0"))
STEPS = {
    1: [WATER, ("WANDVOLG_DST", dict(side="left", run="20.00")), RIGHT, ACROSS, RIGHT, ("WANDVOLG_END", dict(side="left", run="20.00")), RIGHT, ACROSS, RIGHT, ("LADER_DRIVE", {})],
    2: [WATER, ("ULTRA_L_DST", dict(wall="1000", run="12.00")), ROUND, ("RECHTUIT_DST", dict(run="e")), ROUND, ("LADER_DRIVE", {})],
    4: [("WANDVOLG_DST", dict(side="right", run="8.00")), ("LADER_DRIVE", {})],
}


class Pages:
    """On the page [at]. It answers with what the robot would send: [press] gives None when it is left for the main menu."""

    def __init__(self, lang, can, text):
        self.t, self.can, self.text = TEXTS[lang] | SAME, can, text
        self.path = [[0, 0, 1, False, True], [2, 0, 3, False, True], [3, 0, 1, False, True], [6, 0, 1, True, True], [9, 0, 2, True, True]]   # hour, minute, route, water, on
        self.blocked, self.sprayed = [False, False, False, True, False, False], [True, True, True, False, True, True]
        self.new = []             # the actions of the route that is being made: name, angle or None
        self.saved = {}           # the routes that were made here
        self.steps = {route: [(called(name, lang), values) for name, values in steps] for route, steps in STEPS.items()}
        self.lit = False          # the value that blinks
        self.entered = []         # keys that change a route: Enter within a step, a soft key on the pages to change one
        self.press_by, self.asks, self.answers = Decimal("0.01"), "steps", 2
        self.was = None           # the steps as they were, once one is changed and not kept yet
        self.after = None         # where that question leads
        self.missed = 0           # so many of the next keys on the page of a step do nothing
        self.forgets = False      # a yes is not kept
        self.inserts = "New"      # what its key for that says; a short word stands where a question has its "no"
        self.routes()

    # ---- where it is
    def routes(self, at=0):
        self.at, self.sel, self.top = "routes", at, max(0, min(at, len(self.t["items"]) - 5))

    def rows(self):
        """Of a page that is a list: its title, x, width and rows."""
        t = self.t
        if self.at == "routes":
            return t["routes"], 14, 17, [f" {i}" for i in t["items"]]
        if self.at == "what":
            return t["new"], 14, 17, [f" {i}" for i in t["what"]]
        if self.at == "action":
            return t["choose"], 14, 17, [f" {i}" for i in t["actions"]]
        if self.at == "delete":
            return t["delete"], 14, 15, [f"   {t['route']}  {n:2}" for n in range(1, 7)]
        if self.at in ("block", "spray"):
            return t[self.at], 10, 18, [f"  {t['route']}  {i + 1:2}  {t['yes'] if on else t['no']:>4}" for i, on in enumerate(self.blocked if self.at == "block" else self.sprayed)]
        if self.at == "change":
            return t["change"], 14, 17, [f" {t['change']}", f" {t['reset']}"]
        if self.at == "changelist":
            return t["change"], 14, 15, [f"   {t['route']}  {n:2}" for n in sorted(self.steps)]
        if self.at == "steps":
            return None, 10, 18, [f" {i + 1:2} {name}" for i, (name, _) in enumerate(self.steps[self.route])]
        return None

    def shown(self):
        """So many rows fit: the soft keys take the place of one."""
        return 4 if self.at == "steps" else 5

    def list(self, rows, x, width):
        f, n, y = [], self.shown(), 15 if self.at == "steps" else 18
        for i, row in enumerate(rows[self.top:self.top + n]):
            f += self.text(y + 8 * i, x, f"{row:<{width}}")
            if self.top + i == self.sel:
                f += [self.can([3, 37, y + 8 * i, x, 8, 6 * width])]
        if self.top:
            f += [self.can([3, 32, y, x + 6 * (width - 1), int(self.sel == self.top), 30])]
        if self.top + n < len(rows):
            f += [self.can([3, 32, y + 8 * n - 8, x + 6 * (width - 1), int(self.sel == self.top + n - 1), 31])]
        return f

    def move(self, key, n):
        to = self.sel + (1 if key == "down" else -1)
        self.sel = to % n if self.at == "changelist" else min(n - 1, max(0, to))   # that one goes round
        self.top = min(self.sel, max(self.top, self.sel - self.shown() + 1))

    # ---- what it shows
    def frame(self):
        return [self.can([3, 33, 0, 0, 12, 127]), self.can([3, 33, 0, 0, 63, 127])]

    def title(self, text, inverse=False):
        x = max(2, 64 - 3 * len(text))
        bar = [self.can([3, 37, 1, 1, 11, 126])] if inverse else []
        return self.frame() + bar + self.text(3, x, text, int(inverse))

    def soft(self, *names):
        f = []
        for name, x, width in zip(names, (0, 42, 85), (42, 43, 42)):
            if name:
                f += [self.can([3, 33, 51, x, 12, width])] + self.text(54, x + (width - 6 * len(name)) // 2 + 1, name)
        return f

    def draw(self):
        t, text, can = self.t, self.text, self.can
        if rows := self.rows():
            title, x, width, all_rows = rows
            f = self.title(title) if title else self.frame() + text(3, 32, f"{t['route'].upper()}:") + text(3, 84, f"{self.route:2}")
            return f + self.list(all_rows, x, width) + (self.soft("", "EXIT", "") if self.at == "what" else self.soft("Del", self.inserts, "") if self.at == "steps" else [])
        if self.at == "new":
            return self.title(t["new"]) + text(18, 4, t["number"]) + text(18, 94, "14") + [can([3, 33, 28, 0, 0, 127])] + text(34, 4, t["first"]) + self.soft("START", "", t["charger"])
        if self.at in ("bumps", "same", "day", "units"):
            return self.title(t["alarm" if self.at == "same" else "notice"]) + text(14, 1, t[self.at].format(sum(row[4] for row in self.path)))
        if self.at == "corners":
            side = "R" if self.sel == 4 else "L"
            f = self.frame() + text(3, 4, f"{self.page + 1}-4") + [can([3, 37, 1, 1, 11, 26])] + text(3, 40, t["corner"] + (" -->" if side == "R" else " <--"))
            for col, x in enumerate((1, 43, 86)):
                f += [can([3, 36, 13, x, CORNERS[side][self.page][col]])]
                if angle := ANGLES[self.page][col]:
                    f += text(42, x + 26, f"{angle:2}")
            return f + self.soft("x", "x", "x")
        if self.at == "do":
            return self.doing()
        if self.at == "stopped":
            return self.title(t["actions"][self.sel]) + text(14, 4, t["stopped"]) + text(14, 47, t["hand"]) + text(22, 70, f"{self.driven:6}") + self.soft("SAVE", t["cancel"], "HAND")
        if self.at == "keep":
            return [can([3, 33, 0, 0, 63, 127])] + text(22, 2, t["keep"]) + text(22, 98, "14") + self.soft(t["yes"], t["cancel"], t["no"])
        if self.at == "change?":
            return [can([3, 33, 0, 0, 63, 127])] + text(22, 2, t["keep"]) + text(22, 98, f"{self.route:2}") + self.soft(t["yes"], t["cancel"] if self.answers == 3 else "", t["no"])
        if self.at == "path":
            return [can([3, 33, 0, 0, 63, 127])] + text(3, 12, t["path"]) + self.path_rows() + self.soft("Del", "New", ">")
        if self.at == "saving":
            return [can([3, 33, 0, 0, 63, 127])] + text(28, 32, t["saving"])
        if self.at == "wheel":
            return self.title(t["wheel"]) + text(14, 3, t["all"]) + [can([3, 33, 26, 10, 6, 104]), can([3, 37, 26, 60, 6, 5])] + text(40, 3, t["correction"]) + self.soft("-", "", "+")
        name, values = self.steps[self.route][self.step]
        f = self.frame() + text(3, 4, name) + text(3, 106, f"{self.step + 1:2}")
        for i, what in enumerate(values):
            f += text(14 + 8 * i, 4, f"{t[what]:<6}:") + self.value(i)
        return f + (text(14 + 8 * self.changes_row, 118, "<") if values else []) + self.soft("", "", "<")

    def changeable(self):
        """The first row of that step that can be changed: not the side."""
        return int("side" in self.steps[self.route][self.step][1])

    def press_step(self, key):
        """Up, Down and "<" on the page of a step: what that sends."""
        name, values = self.steps[self.route][self.step]
        if self.missed:
            self.missed -= 1
        elif key == "soft3":
            was, self.changes_row = self.changes_row, max(self.changeable(), (self.changes_row + 1) % len(values))
            return self.value(was) + self.text(14 + 8 * was, 118, " ") + self.text(14 + 8 * self.changes_row, 118, "<")
        elif key in ("up", "down"):
            what = list(values)[self.changes_row]
            if "." in values[what]:
                self.was = self.was or self.steps
                to = Decimal(values[what]) + (self.press_by if key == "up" else -self.press_by)
                self.steps = {**self.steps, self.route: [*self.steps[self.route]]}
                self.steps[self.route][self.step] = (name, {**values, what: f"{to:.2f}"})
                return self.value(self.changes_row)
        return []

    def value(self, row, inverse=0):
        value = list(self.steps[self.route][self.step][1].values())[row]
        value = self.t.get(value, value)
        decimals = len(value.partition(".")[2])
        return self.text(14 + 8 * row, 72 if value.isalpha() and len(value) > 1 else 102 - 2 * decimals - 6 * len(value), value, inverse)

    def blink(self):
        """On the page of a step the value that can be changed does, all the time."""
        self.lit = not self.lit
        return self.value(self.changes_row, int(self.lit)) if self.at == "step" and self.steps[self.route][self.step][1] else []

    def doing(self):
        """An action of the new route, before it is driven and while it is."""
        t, text = self.t, self.text
        i, nr = self.sel, f"{len(self.new) + 1:6}"
        f = self.title(t["corner"] if i in (4, 5) else t["actions"][i], inverse=self.drives)
        soft = ["", "", "" if self.drives else "HAND"]
        labels, values = [t["nr"], t["dist"]], [nr, f"{self.driven:6}"]
        if i == 0:
            labels, values = labels + ["AvgSpd", "BackDst"], values + ["     0", "  0.50"]
        elif i in (1, 2):
            labels, values = labels + ["Speed1 :", "Speed2 :"], values + ["   239" if self.drives else "     0"] * 2
        elif i == 3:
            labels, values = labels + ["Gyro   :", "Speed  :"], values + ["   0.6", "     0"]
            f += [self.can([3, 33, 51, 42, 12, 43]), self.can([3, 36, 53, 58, ARROW])]
        elif i in (4, 5):
            labels, values = [t["nr"], t["angle"], t["radius"], t["back"]], [nr, f"{self.angle or 90:6}", "     0", "     0"]
            soft[1] = "<"
        elif i == 6:
            labels, values = labels + ["UltraDst:", "ULTRADST:"], values + ["   412", "  1100"]
        elif i == 7:
            labels, values = labels + [t["loading"]], values + [""]
            soft[0] = "L"
        elif i == 8:
            labels, values = [t["nr"], t["time"]], [nr, f"{self.minutes:6}"]
            soft[0] = "SAVE"
        f += text(14, 4, "\r".join(labels))
        for row, value in enumerate(values):
            f += text(14 + 8 * row, 60, value)
        at = {0: 3, 4: 1, 5: 1, 6: 3, 8: 1}.get(i)   # the figure that can be changed
        if at is not None and not self.drives:
            f += text(14 + 8 * at, 118, "<")
            if self.changes:
                f += [self.can([3, 37, 14 + 8 * at, 66, 8, 30])]
        return f + self.soft(*soft)

    def path_rows(self):
        t, f = self.t, []
        f += [self.can([3, 13, 14, 5, 32, 122])]
        for i in range(self.top, min(len(self.path), self.top + 4)):
            hour, minute, route, water, on = self.path[i]
            y, sel = 14 + 8 * (i - self.top), i == self.sel
            f += self.text(y, 5, f"{hour:02}:{minute:02}   {route:02}      " if route else f"{hour:02}:{minute:02}   --      ")
            f += self.text(y, 95, f"{t['on'] if on else t['off']:>4}") + [self.can([3, 36, y, 87, BOX[water]])]
            if sel:
                f += [self.can([3, 37, y, 5, 8, 116])]
                if self.field is not None:   # the cursor: that field is not inverted
                    x, width = ((5, 12), (23, 12), (53, 12), (85, 8), (101, 18))[self.field]
                    f += [self.can([3, 37, y, x, 8, width])]
        if self.top:
            f += [self.can([3, 32, 14, 119, 0, 30])]
        if self.top + 4 < len(self.path):
            f += [self.can([3, 32, 38, 119, 0, 31])]
        return f

    # ---- its keys
    def press(self, key):
        """What it sends after that key: a whole page, unless it is one to send a part of."""
        if rows := self.rows():
            if key in ("up", "down"):
                if self.at == "steps" and key == "down" and self.sel >= len(self.steps[self.route]) - 1:   # below the last one: a new step would come here
                    self.sel = len(self.steps[self.route])
                else:
                    self.move(key, len(rows[3]))
                return self.whole(self.list(rows[3], rows[1], rows[2]), clear=False)
        if self.at == "routes":
            if key == "back":
                return None
            if key == "enter":
                to = {0: "new", 1: "delete", 2: "path", 3: "block", 9: "change", 10: "wheel", 12: "spray"}.get(self.sel)
                if to:
                    self.origin = self.sel
                    self.go(to)
        elif self.at in ("delete", "block", "spray", "wheel", "change"):
            if key == "back":
                self.routes(self.origin)
            elif key == "enter" and self.at in ("block", "spray"):
                all_routes = self.blocked if self.at == "block" else self.sprayed
                all_routes[self.sel] = not all_routes[self.sel]
            elif key == "enter" and self.at == "change" and self.sel == 0:
                self.go("changelist")
        elif self.at == "changelist":
            if key == "back":
                self.go("change")
            elif key == "enter":
                self.route = sorted(self.steps)[self.sel]
                self.go("units")
        elif self.at == "units":
            self.go("steps" if key == "enter" else "changelist")
        elif self.at == "steps":
            if key == "back":
                self.leave("steps", "changelist", sorted(self.steps).index(self.route))
            elif key == "enter" and self.sel < len(self.steps[self.route]):
                self.step, self.at = self.sel, "step"
                self.changes_row = self.changeable()
            elif key.startswith("soft"):
                self.entered.append(key)
        elif self.at == "step":
            if key == "back":     # it is the first row now, unless the list ends before that
                self.leave("step", "steps", self.sel, max(0, min(self.sel, len(self.steps[self.route]) - 3)))
            else:
                self.entered.append(key)
                return self.press_step(key)
        elif self.at == "change?":
            if key in ("soft1", "soft3"):
                if key == "soft3" or self.forgets:
                    self.steps = self.was
                self.was = None
                self.at, self.sel, self.top = self.after
                if key == "soft1":
                    return [self.can([3, 1]), self.can([3, 33, 0, 0, 63, 127])] + self.text(28, 32, self.t["saving"]) + self.whole(self.draw())
        elif self.at == "new":
            if key == "soft1":
                self.new = []
                self.go("bumps")
            elif key == "back":
                self.routes()
        elif self.at == "bumps":
            self.go("what")
        elif self.at == "what":
            if key == "enter" and self.sel == 0:
                self.go("action")
            elif key == "soft2":
                self.go("keep")
        elif self.at == "keep":
            if key == "soft2":
                self.go("what")
            elif key in ("soft1", "soft3"):
                if key == "soft1":
                    self.saved[14] = self.new
                self.routes()
        elif self.at == "action":
            if key == "back":
                self.go("what")
            elif key == "enter":
                self.at = "corners" if self.sel in (4, 5) else "do"
                self.page, self.angle, self.driven, self.minutes, self.drives, self.changes = 0, None, 0, 1, False, False
        elif self.at == "corners":
            if key in ("up", "down"):
                self.page = (self.page + (1 if key == "down" else 3)) % 4
            elif key.startswith("soft"):
                self.angle, self.at = ANGLES[self.page][int(key[4]) - 1], "do"
            elif key == "back":
                self.at = "action"
        elif self.at == "do":
            if self.drives:
                if key == "start_stop":
                    self.drives, self.driven, self.at = False, 815, "stopped"
            elif key == "back":
                self.at = "action"
            elif key == "enter":
                self.changes = not self.changes
            elif key in ("up", "down") and self.changes and self.sel == 8:
                self.minutes = max(1, self.minutes + (1 if key == "up" else -1))
            elif key == "soft1" and self.sel == 8:
                self.keep()
            elif key == "start_stop" and self.sel != 8:
                self.drives = True
        elif self.at == "stopped":
            if key == "soft1":
                self.keep()
            elif key == "soft2":
                self.at = "action"
        elif self.at == "path":
            return self.press_path(key)
        elif self.at == "same":
            self.go("path")
        elif self.at == "day":
            self.routes(2)
        return self.whole(self.draw())

    def press_path(self, key):
        row = self.path[self.sel] if self.path else None
        if key == "back":
            times = [tuple(r[:2]) for r in self.path]
            if len(set(times)) < len(times):
                self.at = "same"
            else:
                self.path.sort()
                self.at = "day"
                return [self.can([3, 1])] + [self.can([3, 33, 0, 0, 63, 127])] + self.text(28, 32, self.t["saving"]) + self.whole(self.draw())
            return self.whole(self.draw())
        if key == "soft1" and len(self.path) > 1:
            del self.path[self.sel]
            self.sel = min(self.sel, len(self.path) - 1)
            self.field = None
        elif key == "soft2":
            self.path.insert(self.sel + 1, [0, 0, 0, True, True])
            self.sel, self.field = self.sel + 1, 0
        elif key == "soft3":
            self.field = 0 if self.field is None else self.field + 1 if self.field < 4 else None
        elif key in ("up", "down") and self.field is not None and row:
            step = 1 if key == "up" else -1
            if self.field < 3:
                row[self.field] = (row[self.field] + step) % (24, 60, 15)[self.field]
            else:
                row[self.field] = not row[self.field]
        elif key in ("up", "down"):
            self.sel = min(len(self.path) - 1, self.sel + 1) if key == "down" else max(0, self.sel - 1)
        self.top = min(self.sel, max(self.top, self.sel - 3))
        return self.path_rows()

    def keep(self):
        """The action that was driven is part of the route."""
        self.new.append((self.t["actions"][self.sel], self.angle))
        self.at = "action"

    def leave(self, page, to, sel, top=0):
        """A step, or the list of them: it may ask first whether to keep what was changed."""
        self.after = to, sel, top
        if self.was and self.asks == page:
            self.at = "change?"
        else:
            self.at, self.sel, self.top = self.after
            if self.was and not self.asks:
                self.was = None

    def go(self, to):
        self.at, self.sel, self.top, self.field = to, 0, 0, None

    def whole(self, frames, clear=True):
        return ([self.can([3, 1])] if clear else []) + frames
