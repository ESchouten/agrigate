"""The farm service (docs/farm/API.md) as a Windows program: an icon next to the clock that tells
how the farm's sources are doing, started when the user signs in, and kept up to date from this
repository's releases. Workflow farm builds its installer (PyInstaller, Velopack).

Its settings are farm_server.json in %APPDATA%\\Agrigate Farm (the icon's menu opens it); the
service starts again when that file changes. farm.log next to it tells what happened.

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

from agrigate.farm_server import serve
from agrigate.session import ADMIN_LINKS, drivers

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
QUIET = getattr(subprocess, "CREATE_NO_WINDOW", 0)   # no console window for a command this program runs

TEXTS = {   # English, Dutch
    "running": ("Agrigate Farm is running: its icon is next to the clock. Right-click it for the settings.",
                "Agrigate Farm draait: het icoon staat naast de klok. Klik er met rechts op voor de instellingen."),
    "answering": ("{} of {} sources answer", "{} van {} bronnen antwoorden"),
    "none": ("no sources yet: see Settings", "nog geen bronnen: zie Instellingen"),
    "settings": ("Settings…", "Instellingen…"),
    "help": ("Help", "Help"),
    "login": ("Start when I sign in", "Starten bij aanmelden"),
    "update": ("Check for updates", "Zoeken naar updates"),
    "quit": ("Quit", "Afsluiten"),
    "newest": ("This is the newest version.", "Dit is de nieuwste versie."),
    "installing": ("Installing version {}: back in a moment.", "Versie {} wordt geïnstalleerd: zo terug."),
    "failed": ("The update did not work: {}", "De update is niet gelukt: {}"),
}


def t(key: str, *values) -> str:
    dutch = sys.platform == "win32" and ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF == 0x13
    return TEXTS[key][dutch].format(*values)


# ---- the service on its settings file
class Farm:
    """The farm service on the settings file, started again when that file changes."""

    def __init__(self):
        self.error, self._read, self._httpd, self._service = "", None, None, None

    def changed(self) -> bool:
        """Whether the settings file changed since it was read; made when it is not there."""
        if not CONFIG.exists():
            CONFIG.parent.mkdir(parents=True, exist_ok=True)
            CONFIG.write_text(json.dumps({"token": "", "sources": []}, indent=1), encoding="utf-8")
        return CONFIG.stat().st_mtime_ns != self._read

    def config(self) -> dict:
        return json.loads(CONFIG.read_text(encoding="utf-8-sig"))   # Notepad may put a mark in front

    def wants_administrator(self) -> bool:
        """Whether the settings hold a source that only an administrator can read."""
        try:
            kinds = {d["id"]: d["links"][0]["kind"] for d in drivers()}
            return any(kinds.get(s.get("driver")) in ADMIN_LINKS for s in self.config().get("sources", []))
        except Exception:   # settings that cannot be read: load() tells
            return False

    def load(self) -> None:
        self.stop()
        self._read = CONFIG.stat().st_mtime_ns
        try:
            self._httpd, self._service = serve(self.config())
            threading.Thread(target=self._httpd.serve_forever, daemon=True).start()
            self.error = ""
        except Exception as e:   # whatever is wrong in the file is told, not fatal
            self.error = f"{CONFIG.name}: {e}"

    def stop(self) -> None:
        if self._httpd:
            self._httpd.shutdown()
            self._httpd.server_close()
            self._service.close()
            self._httpd = self._service = None

    def sources(self) -> list[tuple[bool, str]]:
        """Per source whether it answers, and its name with what is wrong."""
        if self.error:
            return [(False, self.error)]
        told = []
        for s in self._service.status_json()["sources"] if self._service else []:
            wrong = next((c["error"] for c in s["contracts"].values() if c["error"]), "")
            told.append((not wrong, (s["name"] or s["driver"]) + (": " + wrong if wrong else "")))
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


def start_as_administrator() -> bool:
    """Starts this program again as an administrator (Windows asks); whether it did."""
    arguments = sys.argv[1:] if getattr(sys, "frozen", False) else sys.argv
    return ctypes.windll.shell32.ShellExecuteW(None, "runas", sys.executable, subprocess.list2cmdline(arguments), None, 1) > 32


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


def starts_at_login() -> bool:
    import winreg
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN) as key:
        try:
            winreg.QueryValueEx(key, NAME)
            return True
        except FileNotFoundError:
            pass
    return subprocess.run(["schtasks", "/query", "/tn", NAME], capture_output=True, creationflags=QUIET).returncode == 0


def start_at_login(on: bool) -> None:
    """Among the user's own programs to start; as an administrator a task of Windows' scheduler
    instead, as Windows starts no program with those rights from that list (and asks nothing then)."""
    import winreg
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN, access=winreg.KEY_SET_VALUE) as key:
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


# ---- the icon and its menu
class App:
    def __init__(self, farm: Farm, first_run: bool):
        import pystray
        from PIL import Image
        self.farm, self.version, self.sources = farm, installed_version(), None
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
            item(t("settings"), lambda: subprocess.Popen(["notepad", str(CONFIG)]), default=True),
            item(t("help"), lambda: webbrowser.open(HELP)),
            item(t("login"), lambda: self.set_login(not self.login), checked=lambda _: self.login),
            item(t("update"), self.asked.set, enabled=bool(self.version)),
            pystray.Menu.SEPARATOR,
            item(t("quit"), self.quit))))
        if first_run:
            threading.Thread(target=ctypes.windll.user32.MessageBoxW, args=(None, t("running"), NAME, 0x40), daemon=True).start()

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
        self.farm.stop()

    def work(self, icon) -> None:
        icon.visible = True
        check = time.monotonic()   # for an update: now, then once a day
        while not self.stop.is_set():
            try:
                if self.farm.changed() and not self.load():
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
        if self.farm.wants_administrator() and not administrator():
            let_go()
            if start_as_administrator():
                return False
            only_one()   # no: the source says itself what it lacks
        self.farm.load()
        return True

    def show(self, icon) -> None:
        sources = self.farm.sources()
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
    DATA.mkdir(parents=True, exist_ok=True)
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(message)s",
                        handlers=[logging.handlers.RotatingFileHandler(DATA / "farm.log", maxBytes=1_000_000, backupCount=1, encoding="utf-8")])
    sys.excepthook = lambda *error: logging.critical("stopped", exc_info=error)
    farm = Farm()
    farm.changed()   # makes the settings file the first time
    if farm.wants_administrator() and not administrator() and start_as_administrator():
        return
    if not only_one():
        ctypes.windll.user32.MessageBoxW(None, t("running"), NAME, 0x40)
        return
    app = App(farm, bool(first))
    logging.info("started: version %s%s", app.version or "not installed", ", as administrator" if administrator() else "")
    app.run()
    logging.info("stopped")


if __name__ == "__main__":
    main()
