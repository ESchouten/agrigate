"""The farm service (docs/farm/API.md) as a Windows program: an icon next to the clock that tells
how the farm's sources are doing, started when the user signs in, and kept up to date from this
repository's releases. Workflow farm builds its installer (PyInstaller, Velopack).

Its settings are farm_server.json in %APPDATA%\\Agrigate Farm, filled in in a window of its own
(the icon's menu, or this program started with --settings); the service starts again when that
file changes. farm.log next to it tells what happened.

Updates come the way the buttons' and the desktop app's do: only what the release key signed
(firmware/sign_release.py --feed --app farm). The newest feed is in the release "farm", each
version's package in its own release "farm-v<version>".
"""
from __future__ import annotations

import base64
import ctypes
import hashlib
import json
import logging
import logging.handlers
import os
import re
import secrets
import shutil
import subprocess
import sys
import threading
import time
import urllib.request
import webbrowser
from pathlib import Path

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

from agrigate import drivers
from agrigate.links import ADMIN, QUIET
from agrigate.server import Server

NAME = "Agrigate Farm"
HERE = Path(__file__).resolve().parent
DATA = Path(os.environ.get("APPDATA", HERE)) / NAME
CONFIG = DATA / "farm_server.json"
HELP = "https://github.com/ESchouten/agrigate/blob/main/docs/farm/API.md#on-windows"
# AGRIGATE_FARM_UPDATES: another server laid out the same (a test of an update)
RELEASES = os.environ.get("AGRIGATE_FARM_UPDATES", "https://github.com/ESchouten/agrigate/releases")
FEED_PREFIX = b"agrigate farm desktop feed v1 win\n"   # what a release signs before the feed: as sign_release.py
# the release key: the buttons' own file, next to the program once it is installed
KEY = next(p for p in (HERE / "ReleaseKey.h", HERE.parent / "firmware" / "src" / "ReleaseKey.h") if p.exists())
RUN = r"Software\Microsoft\Windows\CurrentVersion\Run"
ME = [sys.executable] if getattr(sys, "frozen", False) else [sys.executable, str(Path(__file__).resolve())]   # how this program is started
READS = {"machines": "milk", "animals": "cow", "presence": "identity"}   # what is read from a source, and its word in a file of before

TEXTS = {   # English, Dutch
    "running": ("Agrigate Farm is running: its icon is next to the clock. Click it for the settings.",
                "Agrigate Farm draait: het icoon staat naast de klok. Klik erop voor de instellingen."),
    "answering": ("{} of {} sources answer", "{} van {} bronnen antwoorden"),
    "waiting": ("not read yet", "nog niet gelezen"),
    "unreachable": ("no answer", "geen antwoord"),
    "loginRejected": ("the login is not accepted", "het inloggen wordt geweigerd"),
    "unexpected": ("an answer that is not understood", "een antwoord dat niet begrepen wordt"),
    "none": ("no sources yet: see Settings", "nog geen bronnen: zie Instellingen"),
    "settings": ("Settings…", "Instellingen…"),
    "help": ("Help", "Help"),
    "login": ("Start when I sign in", "Starten bij aanmelden"),
    "update": ("Check for updates", "Zoeken naar updates"),
    "quit": ("Quit", "Afsluiten"),
    "newest": ("This is the newest version.", "Dit is de nieuwste versie."),
    "installing": ("Installing version {}: back in a moment.", "Versie {} wordt geïnstalleerd: zo terug."),
    "failed": ("The update did not work: {}", "De update is niet gelukt: {}"),
    # the settings window
    "window": ("Agrigate Farm settings", "Instellingen van Agrigate Farm"),
    "unreadable": ("{} cannot be read ({}). Saving replaces it.", "{} is niet te lezen ({}). Opslaan vervangt het."),
    "sources": ("Sources", "Bronnen"),
    "add": ("Add…", "Toevoegen…"),
    "change": ("Change…", "Wijzigen…"),
    "remove": ("Remove", "Weghalen"),
    "token": ("Access code for other computers", "Toegangscode voor andere computers"),
    "local": ("Without one only programs on this computer get an answer.", "Zonder code krijgen alleen programma's op deze computer antwoord."),
    "new": ("Make one", "Maak er een"),
    "save": ("Save", "Opslaan"),
    "cancel": ("Cancel", "Annuleren"),
    # the window of one source
    "source": ("Source", "Bron"),
    "kind": ("Kind", "Soort"),
    "name": ("Name", "Naam"),
    "address": ("Address", "Adres"),
    "user": ("User", "Gebruiker"),
    "password": ("Password", "Wachtwoord"),
    # what lets Agrigate in, by the driver's word for it
    "pin": ("The robot's PIN.", "De pincode van de robot."),
    "token": ("The access code of that Agrigate, if it has one.", "De toegangscode van die Agrigate, als die er een heeft."),
    "userOrKey": ("Or the farm's licence key, with the user left empty.", "Of de licentiesleutel van het bedrijf, met de gebruiker leeg."),
    "reads": ("Read from it", "Hiervan lezen"),
    "machines": ("Machines", "Machines"),
    "animals": ("Herd", "Veestapel"),
    "presence": ("Which animal is where", "Welk dier waar is"),
    # the address, by how the source is reached
    "http": ("The server's IP address; port {} unless you add another.", "Het IP-adres van de server; poort {} tenzij je een andere erachter zet."),
    "udp": ("The robot's IP address.", "Het IP-adres van de robot."),
    "bluetooth": ("Leave empty: the nearest robot is found by itself. Or its Bluetooth address.",
                  "Laat leeg: de robot in de buurt wordt vanzelf gevonden. Of zijn Bluetooth-adres."),
    "usbpcap": ("Leave empty: found on this computer by itself. Windows asks for an administrator.",
                "Laat leeg: wordt op deze computer vanzelf gevonden. Windows vraagt om een beheerder."),
}
TEXTS["file"] = TEXTS["usbpcap"]


def t(key: str, *values) -> str:
    dutch = sys.platform == "win32" and ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF == 0x13
    return TEXTS[key][dutch].format(*values)


# ---- the service on its settings file
def read() -> dict:
    return json.loads(CONFIG.read_text(encoding="utf-8-sig"))   # Notepad may put a mark in front


def write(config: dict) -> None:
    CONFIG.parent.mkdir(parents=True, exist_ok=True)
    CONFIG.write_text(json.dumps(config, indent=1, ensure_ascii=False), encoding="utf-8")


class Service:
    """The farm service on the settings file, started again when that file changes."""

    def __init__(self, version: str = ""):
        self.version, self.error, self._read, self._server = version, "", None, None

    def changed(self) -> bool:
        """Whether the settings file changed since it was read; made when it is not there."""
        if not CONFIG.exists():
            write({"token": "", "sources": []})
        return CONFIG.stat().st_mtime_ns != self._read

    def wants_administrator(self) -> bool:
        """Whether the settings hold a source that only an administrator can read."""
        try:
            over = {d["id"]: d["over"] for d in drivers()}
            return any(over.get(s.get("driver")) in ADMIN for s in read().get("sources", []))
        except Exception:   # settings that cannot be read: load() tells
            return False

    def load(self) -> None:
        self.stop()
        self._read = CONFIG.stat().st_mtime_ns
        try:
            self._server = Server({**read(), "version": self.version})
            self.error = ""
        except Exception as e:   # whatever is wrong in the file is told, not fatal
            self.error = f"{CONFIG.name}: {e}"

    def stop(self) -> None:
        if self._server:
            self._server.close()
            self._server = None

    def sources(self) -> list[tuple[bool, str]]:
        """Per source whether it answers, and its name with what is wrong."""
        if self.error:
            return [(False, self.error)]
        told = []
        for s in self._server.farm.sources() if self._server else []:
            wrong = ""
            if s["error"]:
                wrong = f": {t(s['error'])} ({s['message']})"
            elif not any(r["updated"] for r in s["reads"].values()):
                wrong = ": " + t("waiting")
            told.append((not wrong, (s["name"] or s["make"]) + wrong))
        return told


# ---- updates
def release_key():
    return serialization.load_pem_public_key("\n".join(re.findall(r'"(.*?)\\n"', KEY.read_text())).encode())


def verified_feed(envelope: bytes, key=None) -> bytes:
    """The feed inside a signed envelope; InvalidSignature when the release key did not sign it."""
    e = json.loads(envelope)
    feed = base64.b64decode(e["feed"])
    (key or release_key()).verify(bytes.fromhex(e["sig"]), FEED_PREFIX + feed, ec.ECDSA(hashes.SHA256()))
    return feed


def numbers(version: str) -> tuple:
    return tuple(int(n) for n in version.split("."))


def newer(feed: bytes, current: str) -> dict | None:
    """The newest full package in the feed above the current version."""
    full = [a for a in json.loads(feed)["Assets"] if a["Type"] == "Full"]
    best = max(full, key=lambda a: numbers(a["Version"]), default=None)
    return best if best and numbers(best["Version"]) > numbers(current) else None


def fetch(url: str) -> bytes:
    with urllib.request.urlopen(url, timeout=60) as answer:
        return answer.read()


def installed_version() -> str:
    """The installed version; "" when not installed by the installer (no updates then)."""
    try:
        import velopack
        return velopack.UpdateManager(RELEASES).get_current_version()
    except Exception:
        return ""


def update(current: str, found=lambda version: None) -> str:
    """Installs the newest signed version when it is newer than the current one: downloaded,
    checked against the signed feed and handed to Velopack, which puts it in place once this
    program has ended and starts it again. The version, or "" when there is no newer one;
    `found(version)` is called before its download."""
    import velopack
    feed = verified_feed(fetch(f"{RELEASES}/download/farm/releases.win.signed.json"))
    asset = newer(feed, current)
    if not asset:
        return ""
    found(asset["Version"])
    folder = DATA / "update"   # holds only what was checked: Velopack takes the update from here
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    package = fetch(f"{RELEASES}/download/farm-v{asset['Version']}/{asset['FileName']}")
    if hashlib.sha256(package).hexdigest() != asset["SHA256"].lower():
        raise ValueError("the download does not match the signed release")
    (folder / asset["FileName"]).write_bytes(package)
    (folder / "releases.win.json").write_bytes(feed)
    manager = velopack.UpdateManager(str(folder))
    package = manager.check_for_updates()
    manager.download_updates(package)
    manager.wait_exit_then_apply_updates(package, True, True)   # silent, and started again
    return asset["Version"]


# ---- Windows: administrator, one at a time, start at login
def administrator() -> bool:
    return bool(ctypes.windll.shell32.IsUserAnAdmin())


RUNNING = []   # the mark that this program runs for this user (a named mutex), while it has it


def only_one() -> bool:
    """Takes that mark; False when another one has it."""
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.CreateMutexW.restype = ctypes.c_void_p
    RUNNING.append(ctypes.c_void_p(kernel32.CreateMutexW(None, False, "Local\\" + NAME)))
    if ctypes.get_last_error() == 183:   # it exists already
        let_go()
    return bool(RUNNING)


def let_go() -> None:
    while RUNNING:
        ctypes.windll.kernel32.CloseHandle(RUNNING.pop())


def start_as_administrator() -> bool:
    """Starts this program again as an administrator (Windows asks) and makes room for it; False when
    that was refused."""
    let_go()
    if ctypes.windll.shell32.ShellExecuteW(None, "runas", ME[0], subprocess.list2cmdline(ME[1:] + sys.argv[1:]), None, 1) > 32:
        return True
    return not only_one()


def starts_at_login() -> bool:
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN) as key:
            winreg.QueryValueEx(key, NAME)
        return True
    except FileNotFoundError:   # not in that list, or a user who has no such list yet
        return subprocess.run(["schtasks", "/query", "/tn", NAME], capture_output=True, creationflags=QUIET).returncode == 0


def start_at_login(on: bool) -> None:
    """Among the user's own programs to start; as an administrator a task of Windows' scheduler
    instead, as Windows starts no program with those rights from that list (and asks nothing then)."""
    import winreg
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, RUN) as key:   # made when this user has none yet
        try:
            winreg.DeleteValue(key, NAME)
        except FileNotFoundError:
            pass
        if on and not administrator():
            winreg.SetValueEx(key, NAME, 0, winreg.REG_SZ, f'"{sys.executable}"')
    subprocess.run(["schtasks", "/delete", "/tn", NAME, "/f"], capture_output=True, creationflags=QUIET)
    if on and administrator():   # no time limit, also on a battery: the scheduler's defaults stop it after three days
        task = (f"Register-ScheduledTask -Force -TaskName '{NAME}' -Action (New-ScheduledTaskAction -Execute '{sys.executable.replace(chr(39), chr(39) * 2)}') "
                "-Trigger (New-ScheduledTaskTrigger -AtLogOn -User $env:USERNAME) "
                "-Principal (New-ScheduledTaskPrincipal -UserId $env:USERNAME -LogonType Interactive -RunLevel Highest) "
                "-Settings (New-ScheduledTaskSettingsSet -ExecutionTimeLimit 0 -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries)")
        subprocess.run(["powershell", "-NoProfile", "-Command", task], capture_output=True, check=True, creationflags=QUIET)


# ---- the settings window: a program of its own (this one started with --settings), next to the one at the icon
def kinds() -> dict:
    """What a source can be: the drivers, by their name."""
    return {d["name"]: d for d in drivers()}


class Source:
    """The window of one source; `source` is what it holds once OK is pressed, None until then."""

    def __init__(self, parent, source: dict):
        import tkinter as tk
        from tkinter import ttk
        self.was, self.source, self.kinds = source, None, kinds()
        self.top = tk.Toplevel(parent)
        self.top.title(t("source"))
        self.top.transient(parent)
        self.top.resizable(False, False)
        self.top.geometry(f"+{parent.winfo_rootx() + 40}+{parent.winfo_rooty() + 40}")
        frame = ttk.Frame(self.top, padding=12)
        frame.grid()
        self.kind = tk.StringVar(value=next((name for name, d in self.kinds.items() if d["id"] == source.get("driver")), next(iter(self.kinds))))
        self.text = {field: tk.StringVar(value=source.get(field, "")) for field in ("name", "address", "user", "password")}
        wanted = source.get("read", source.get("contracts"))
        self.reads = {what: tk.BooleanVar(value=wanted is None or what in wanted or before in wanted) for what, before in READS.items()}
        self.entry = {field: ttk.Entry(frame, textvariable=text, width=44, show="•" if field == "password" else "") for field, text in self.text.items()}
        boxes = ttk.Frame(frame)
        self.box = {what: ttk.Checkbutton(boxes, text=t(what), variable=read, command=self.check) for what, read in self.reads.items()}
        for box in self.box.values():
            box.pack(side="left", padx=(0, 12))
        self.hint, self.login = (ttk.Label(frame, foreground="grey", wraplength=330, justify="left") for _ in range(2))
        rows = [("kind", ttk.Combobox(frame, textvariable=self.kind, values=list(self.kinds), state="readonly")), ("name", self.entry["name"]),
                ("address", self.entry["address"]), ("", self.hint), ("user", self.entry["user"]), ("password", self.entry["password"]),
                ("", self.login), ("reads", boxes)]
        for row, (label, widget) in enumerate(rows):
            ttk.Label(frame, text=label and t(label)).grid(row=row, column=0, sticky="w", padx=(0, 12))
            widget.grid(row=row, column=1, sticky="ew", pady=3)
        buttons = ttk.Frame(frame)
        buttons.grid(row=len(rows), column=0, columnspan=2, sticky="e", pady=(12, 0))
        self.ok = ttk.Button(buttons, text="OK", command=self.done, default="active")
        self.ok.pack(side="left", padx=(0, 6))
        ttk.Button(buttons, text=t("cancel"), command=self.top.destroy).pack(side="left")
        self.top.bind("<Return>", lambda _: self.ok.invoke())
        self.top.bind("<Escape>", lambda _: self.top.destroy())
        self.shape()
        self.kind.trace_add("write", lambda *_: self.shape(chosen=True))
        self.text["address"].trace_add("write", lambda *_: self.check())
        self.entry["name"].focus_set()
        self.top.wait_visibility()
        self.top.grab_set()   # the settings window waits for this one

    def shape(self, chosen: bool = False) -> None:
        """Only what the kind has can be filled in; a kind just chosen is read in full."""
        driver = self.kinds[self.kind.get()]
        login = driver["login"]
        self.hint["text"] = t(driver["over"], driver["port"])
        self.login["text"] = t(login) if login in ("pin", "token", "userOrKey") else ""
        for field, wanted in (("user", login in ("user", "userOrKey")), ("password", login != "none")):
            self.entry[field].state(["!disabled" if wanted else "disabled"])
        for what, read in self.reads.items():
            read.set(what in driver["reads"] and (chosen or read.get()))
            self.box[what].state(["!disabled" if what in driver["reads"] and len(driver["reads"]) > 1 else "disabled"])
        self.check()

    def check(self) -> None:
        """OK once there is an address, where the kind cannot do without, and something to read."""
        complete = (self.text["address"].get().strip() or self.kinds[self.kind.get()]["address"] == "optional") and any(read.get() for read in self.reads.values())
        self.ok.state(["!disabled" if complete else "disabled"])

    def done(self) -> None:
        driver = self.kinds[self.kind.get()]
        told = {field: text.get().strip() for field, text in self.text.items() if self.entry[field].instate(["!disabled"])}
        reads = [what for what in driver["reads"] if self.reads[what].get()]
        new = {"name": told["name"], "driver": driver["id"], "address": told["address"], "user": told.get("user"), "password": told.get("password"),
               "read": reads if reads != driver["reads"] else None, "contracts": None}   # all of them: as the file has it without
        # what the file held besides (written by hand) stays
        self.source = {k: v for k, v in new.items() if v} | {k: v for k, v in self.was.items() if k not in new}
        self.top.destroy()


class Settings:
    """The settings as a window: the sources and the access code. Save writes the settings file,
    which the program at the icon follows."""

    def __init__(self):
        import tkinter as tk
        from tkinter import messagebox, ttk
        self.root = tk.Tk()
        self.root.title(t("window"))
        self.root.resizable(False, False)
        if sys.platform == "win32":
            self.root.iconbitmap(default=HERE / "farm_app.ico")   # of a source's window too
        self.root.report_callback_exception = lambda kind, error, trace: messagebox.showerror(NAME, str(error) or kind.__name__)
        try:
            self.config = read()
        except (OSError, ValueError) as e:
            self.config = {}
            messagebox.showwarning(NAME, t("unreadable", CONFIG, e))
        self.sources, self.dialog = list(self.config.get("sources", [])), None
        self.token = tk.StringVar(value=self.config.get("token", ""))
        frame = ttk.Frame(self.root, padding=12)
        frame.grid()
        frame.columnconfigure(0, weight=1)
        ttk.Label(frame, text=t("sources")).grid(sticky="w")
        self.list = ttk.Treeview(frame, columns=("name", "kind", "address"), show="headings", height=6, selectmode="browse")
        for column, width in (("name", 150), ("kind", 170), ("address", 200)):
            self.list.heading(column, text=t(column), anchor="w")
            self.list.column(column, width=width)
        self.list.grid(columnspan=2, sticky="ew", pady=3)
        self.list.bind("<<TreeviewSelect>>", lambda _: self.selected())
        self.list.bind("<Double-1>", lambda _: self.change())
        buttons = ttk.Frame(frame)
        buttons.grid(columnspan=2, sticky="w")
        ttk.Button(buttons, text=t("add"), command=self.edit).pack(side="left")
        self.on_one = [ttk.Button(buttons, text=t(text), command=command) for text, command in (("change", self.change), ("remove", self.remove))]
        for button in self.on_one:
            button.pack(side="left", padx=(6, 0))
        ttk.Label(frame, text=t("token")).grid(sticky="w", pady=(18, 3))
        ttk.Entry(frame, textvariable=self.token).grid(row=4, column=0, sticky="ew")
        ttk.Button(frame, text=t("new"), command=lambda: self.token.set(secrets.token_urlsafe(24))).grid(row=4, column=1, sticky="e", padx=(6, 0))
        ttk.Label(frame, text=t("local"), foreground="grey").grid(columnspan=2, sticky="w", pady=3)
        buttons = ttk.Frame(frame)
        buttons.grid(columnspan=2, sticky="e", pady=(12, 0))
        ttk.Button(buttons, text=t("save"), command=self.save, default="active").pack(side="left", padx=(0, 6))
        ttk.Button(buttons, text=t("cancel"), command=self.root.destroy).pack(side="left")
        self.root.bind("<Escape>", lambda _: self.root.destroy())
        self.fill()
        self.root.eval("tk::PlaceWindow . center")
        self.root.attributes("-topmost", True)   # in front of what the user was in: the icon's own program started it
        self.root.after(500, lambda: self.root.attributes("-topmost", False))

    def fill(self, chosen: int | None = None) -> None:
        names = {d["id"]: name for name, d in kinds().items()}
        self.list.delete(*self.list.get_children())
        for i, s in enumerate(self.sources):
            self.list.insert("", "end", iid=i, values=(s.get("name", ""), names.get(s.get("driver"), s.get("driver", "")), s.get("address", "")))
        if chosen is not None:
            self.list.selection_set(chosen)
        self.selected()

    def selected(self) -> int | None:
        """The chosen source; the buttons that take one work only when there is one."""
        chosen = self.list.selection()
        for button in self.on_one:
            button.state(["!disabled" if chosen else "disabled"])
        return int(chosen[0]) if chosen else None

    def edit(self, index: int | None = None) -> None:
        """A source in its own window: a new one, or the one at `index`."""
        self.dialog = Source(self.root, {} if index is None else self.sources[index])
        self.root.wait_window(self.dialog.top)
        if self.dialog.source:
            index = len(self.sources) if index is None else index
            self.sources[index:index + 1] = [self.dialog.source]
            self.fill(index)

    def change(self) -> None:
        if (index := self.selected()) is not None:
            self.edit(index)

    def remove(self) -> None:
        del self.sources[self.selected()]
        self.fill()

    def save(self) -> None:
        write({**self.config, "token": self.token.get().strip(), "sources": self.sources})
        self.root.destroy()


def open_settings() -> None:
    subprocess.Popen(ME + ["--settings"])


def settings() -> None:
    """The settings window; when it is open already, that one comes to the front."""
    if sys.platform == "win32":
        ctypes.windll.shcore.SetProcessDpiAwareness(1)   # sharp on a screen that enlarges
        ctypes.windll.user32.FindWindowW.restype = ctypes.c_void_p
        if window := ctypes.windll.user32.FindWindowW(None, t("window")):
            ctypes.windll.user32.ShowWindow(ctypes.c_void_p(window), 9)   # back from the taskbar
            ctypes.windll.user32.SetForegroundWindow(ctypes.c_void_p(window))
            return
    Settings().root.mainloop()


# ---- the icon and its menu
class App:
    def __init__(self, service: Service, first_run: bool):
        import pystray
        from PIL import Image
        self.service, self.version, self.sources = service, service.version, None
        self.stop, self.asked = threading.Event(), threading.Event()   # asked: for an update, in the menu
        self.login = starts_at_login()
        if first_run or self.login:   # also after a restart as an administrator: as a task then
            self.set_login(True)
        self.colour = Image.open(HERE / "farm_app.ico")
        self.colour.load()
        self.grey = self.colour.convert("LA").convert("RGBA")   # when a source does not answer
        item = pystray.MenuItem
        self.icon = pystray.Icon(NAME, self.colour, NAME, pystray.Menu(lambda: (
            item(f"{NAME} {self.version}".strip(), None, enabled=False),
            *(item(("✓ " if ok else "✗ ") + text[:80], None, enabled=False) for ok, text in self.sources or []),
            item(t("none"), None, enabled=False, visible=not self.sources),
            pystray.Menu.SEPARATOR,
            item(t("settings"), open_settings, default=True),
            item(t("help"), lambda: webbrowser.open(HELP)),
            item(t("login"), lambda: self.set_login(not self.login), checked=lambda _: self.login),
            item(t("update"), self.asked.set, enabled=bool(self.version)),
            pystray.Menu.SEPARATOR,
            item(t("quit"), self.quit))))
        if first_run:   # where the icon is, then what to fill in
            threading.Thread(target=lambda: (ctypes.windll.user32.MessageBoxW(None, t("running"), NAME, 0x40), open_settings()), daemon=True).start()

    def set_login(self, on: bool) -> None:
        try:
            start_at_login(on)
        except (OSError, subprocess.CalledProcessError) as e:
            logging.error("start at login: %s", e)
        self.login = starts_at_login()

    def quit(self) -> None:
        self.stop.set()
        self.icon.stop()

    def run(self) -> None:
        self.icon.run(self.work)
        self.service.stop()

    def work(self, icon) -> None:
        icon.visible = True
        check = time.monotonic()   # for an update: now, then once a day
        while not self.stop.is_set():
            try:
                if self.service.changed() and not self.load():
                    return self.quit()
                self.show(icon)
                if self.version and (self.asked.is_set() or time.monotonic() >= check):
                    check = time.monotonic() + 24 * 3600
                    if self.update(icon):
                        return self.quit()   # Velopack waits for this program to end
            except Exception:
                logging.exception("failed")
            self.stop.wait(2)

    def load(self) -> bool:
        """Starts the service on the settings as they are now; False when this program started
        again as an administrator instead, for a source that takes one."""
        if self.service.wants_administrator() and not administrator() and start_as_administrator():
            return False
        self.service.load()   # refused: the source says itself what it lacks
        return True

    def show(self, icon) -> None:
        sources = self.service.sources()
        if sources == self.sources:
            return
        self.sources = sources
        logging.info("sources: %s", "; ".join(("ok " if ok else "NOT ") + text for ok, text in sources) or "none")
        well = sum(ok for ok, _ in sources)
        icon.title = f"{NAME}: " + (t("answering", well, len(sources)) if sources else t("none"))
        icon.icon = self.colour if well == len(sources) else self.grey
        icon.update_menu()

    def update(self, icon) -> bool:
        """Looks for a newer version, by itself or asked in the menu; True when one is being installed."""
        asked = self.asked.is_set()
        self.asked.clear()

        def tell(text: str) -> None:
            logging.info("update: %s", text)
            if asked:
                icon.notify(text[:250])
        try:
            version = update(self.version, lambda version: tell(t("installing", version)))
        except Exception as e:   # no internet, no release yet, a feed the release key did not sign
            tell(t("failed", str(e) or type(e).__name__))
            return False
        if not version:
            tell(t("newest"))
        return bool(version)


def main() -> None:
    import velopack
    first = []
    # the installer's own calls (installed, updated, uninstalling) are handled in here and end the program
    velopack.App().set_auto_apply_on_startup(False).on_first_run(lambda *version: first.append(version)) \
        .on_before_uninstall_fast_callback(lambda *version: start_at_login(False)).run()
    if "--settings" in sys.argv or not only_one():   # started again while it runs: for its settings too
        return settings()
    DATA.mkdir(parents=True, exist_ok=True)
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(message)s",
                        handlers=[logging.handlers.RotatingFileHandler(DATA / "farm.log", maxBytes=1_000_000, backupCount=1, encoding="utf-8")])
    sys.excepthook = lambda *error: logging.critical("stopped", exc_info=error)
    app = App(Service(installed_version()), bool(first))
    logging.info("started: version %s%s", app.version or "not installed", ", as administrator" if administrator() else "")
    app.run()
    logging.info("stopped")


if __name__ == "__main__":
    main()
