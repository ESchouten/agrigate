"""Test of the app as it is installed on Windows (workflow ci), with a release key made here and releases laid out as
on GitHub:

    python tests/test_windows_app.py "native/composeApp/build/compose/binaries/main/app/Agrigate"

Agrigate Clean as it was released last updates to the app, that has another name. Then Agrigate Farm as it was released
last is installed, and updates itself to the app; the app takes over its settings, removes it, starts when the user
signs in, reads a file that is in use, updates itself, and goes when it is removed.
It installs for the user it runs as.
"""
import ctypes
import functools
import http.server
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "drivers" / "dairyplan" / "tests")]
import last_farm
from dpdairy import dpdairy

RELEASES = "https://github.com/ESchouten/agrigate/releases/download/"
CLEAN, FARM = RELEASES + "v1.6.245/agrigate-clean-1.6.245-windows.exe", RELEASES + "farm-v1.6.249/agrigate-farm-1.6.249-windows.exe"
TMP = Path(tempfile.mkdtemp())
LOCAL, ROAMING = Path(os.environ["LOCALAPPDATA"]), Path(os.environ["APPDATA"])
APP, OLD = LOCAL / "AgrigateClean", LOCAL / "AgrigateFarm"
EXE, OLD_EXE = APP / "current" / "Agrigate.exe", OLD / "current" / "agrigate-farm.exe"
KEPT, OLD_SETTINGS = Path.home() / ".config" / "agrigate", ROAMING / "Agrigate Farm" / "farm_server.json"
RUN = r"HKCU\Software\Microsoft\Windows\CurrentVersion\Run"


def wait(what, seconds=60, why=""):
    """What it gives once it gives something."""
    end = time.monotonic() + seconds
    while True:
        try:
            if got := what():
                return got
        except (OSError, ValueError):
            pass
        assert time.monotonic() < end, why or "too late"
        time.sleep(0.5)


def get(path: str) -> dict:
    with urllib.request.urlopen("http://127.0.0.1:8097" + path, timeout=5) as answer:
        return json.loads(answer.read())


def quiet(*command) -> subprocess.CompletedProcess:
    return subprocess.run(command, capture_output=True, text=True, errors="replace")


def keys() -> tuple:
    """A release key: its private half as a file for the signer, its public half as the buttons' header."""
    key, header = TMP / "key.pem", TMP / "ReleaseKey.h"
    subprocess.check_call(["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(key)])
    public = subprocess.check_output(["openssl", "ec", "-in", str(key), "-pubout"], stderr=subprocess.DEVNULL, text=True)
    header.write_text("static const char kReleaseKey[] =\n" + "\n".join(f'    "{line}\\n"' for line in public.strip().splitlines()) + ";\n")
    return key, header


def with_key(app: Path, header: Path) -> None:
    """The app's release key is in one of its jars."""
    for jar in app.glob("app/*.jar"):
        with zipfile.ZipFile(jar) as old:
            if "ReleaseKey.h" not in old.namelist():
                continue
            with zipfile.ZipFile(TMP / "new.jar", "w", zipfile.ZIP_DEFLATED) as new:
                for item in old.infolist():
                    new.writestr(item, header.read_bytes() if item.filename == "ReleaseKey.h" else old.read(item))
        shutil.move(TMP / "new.jar", jar)
        return
    raise AssertionError("no release key in the app")


def released(built: Path) -> str:
    """The app as 9.0.1, in the last Agrigate Farm, and as 9.0.2: on a server here. Its address."""
    key, header = keys()
    app, site = TMP / "app", TMP / "site"
    shutil.copytree(built, app)
    with_key(app, header)
    vpk = shutil.which("vpk") or str(Path.home() / ".dotnet" / "tools" / "vpk.exe")
    packing = [subprocess.Popen([vpk, "pack", "--packId", "AgrigateClean", "--packTitle", "Agrigate", "--packVersion", version, "--packDir", str(app), "--mainExe", EXE.name,
                                 "--runtime", "win-x64", "--delta", "None", "--outputDir", str(TMP / version), "--yes"]) for version in ("9.0.1", "9.0.2")]
    assert [p.wait() for p in packing] == [0, 0]
    last_farm.pack(next((TMP / "9.0.1").glob("*Setup.exe")), "9.0.1", TMP / "farm")
    for made, app_name, release, feed in ((TMP / "farm", "farm", "download/farm-v9.0.1", "download/farm"), (TMP / "9.0.2", "clean", "download/v9.0.2", "latest/download")):
        for folder in (release, feed):
            (site / folder).mkdir(parents=True, exist_ok=True)
        shutil.copy(next(made.glob("*-full.nupkg")), site / release)
        signed = subprocess.check_output([sys.executable, str(ROOT / "firmware" / "sign_release.py"), "--feed", str(made / "releases.win.json"), "--app", app_name, "--key", str(key)])
        (site / feed / "releases.win.signed.json").write_bytes(signed)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(site)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    shutil.copy(header, TMP / "farm.h")
    return f"http://127.0.0.1:{server.server_port}"


def install(setup: str, program: str) -> None:
    urllib.request.urlretrieve(setup, TMP / "setup.exe")
    subprocess.check_call([str(TMP / "setup.exe"), "--silent"])
    quiet("taskkill", "/f", "/im", program)   # if the installer started it


def remove() -> None:
    subprocess.run([str(APP / "Update.exe"), "--uninstall", "--silent"])
    wait(lambda: not EXE.exists(), 60, "not removed")


def renamed() -> None:
    """Agrigate Clean becomes the app, by the updater it brought along: with its shortcuts, and started again."""
    def shortcuts() -> set:
        return {link.name for folder in (ROAMING / "Microsoft" / "Windows" / "Start Menu" / "Programs", Path.home() / "Desktop") for link in folder.rglob("Agrigate*.lnk")}

    install(CLEAN, "Agrigate Clean.exe")
    assert shortcuts() == {"Agrigate Clean.lnk"}, shortcuts()
    subprocess.run([str(APP / "Update.exe"), "--silent", "apply", "--package", str(next((TMP / "9.0.2").glob("*-full.nupkg")))], check=True)
    wait(lambda: EXE.name in quiet("tasklist").stdout, 60, "the app did not start by its new name")
    assert shortcuts() == {"Agrigate.lnk"} and not EXE.with_name("Agrigate Clean.exe").exists(), shortcuts()
    quiet("taskkill", "/f", "/im", EXE.name)
    remove()
    shutil.rmtree(KEPT, ignore_errors=True)


def test(built: Path) -> None:
    releases = released(built)
    renamed()
    install(FARM, OLD_EXE.name)
    shutil.copy(TMP / "farm.h", OLD / "current" / "_internal" / "ReleaseKey.h")

    herd = TMP / "herd"
    herd.mkdir()
    (herd / "DpDairy.dat").write_bytes(dpdairy())
    OLD_SETTINGS.parent.mkdir(parents=True, exist_ok=True)
    OLD_SETTINGS.write_text(json.dumps({"listen": "127.0.0.1:8097", "sources": [
        {"driver": "dairyplan", "address": str(herd)}, {"driver": "vc3"}, {"driver": "astronaut", "address": "127.0.0.1:9", "name": "Robot 1", "contracts": ["identity"]}]}))
    quiet("reg", "add", RUN, "/v", "Agrigate Farm", "/d", str(OLD_EXE), "/f")
    with open(herd / "DpDairy.dat", "r+b"):   # in use, as DairyPlan has it
        subprocess.Popen([str(OLD_EXE)], env=dict(os.environ, AGRIGATE_FARM_UPDATES=releases, AGRIGATE_UPDATES=releases))
        wait(lambda: "9.0.2" in (APP / "current" / "sq.version").read_text(), 300, "the app did not come, or did not update itself")
        wait(lambda: get("/api")["service"] == "agrigate", 90, "the app does not answer")
        herd_read = wait(lambda: get("/api/animals")["animals"], 60, "the herd was not read")
        assert "BERTHA 4" in [a["name"] for a in herd_read], herd_read
    sources = {s["driver"]: s for s in wait(lambda: get("/api/sources")["sources"])}
    assert list(sources) == ["dairyplan", "vc3", "astronaut"] and sources["astronaut"]["name"] == "Robot 1", sources
    assert "USBPcap" in wait(lambda: get("/api/sources")["sources"][1]["message"]), "no word of USBPcap, which a runner has not"

    # Agrigate Farm has gone, its settings are kept
    wait(lambda: not OLD_EXE.exists(), 60, "Agrigate Farm is still there")
    assert not OLD_SETTINGS.exists() and OLD_SETTINGS.with_name("farm_server.moved.json").exists()
    assert quiet("reg", "query", RUN, "/v", "Agrigate Farm").returncode and quiet("schtasks", "/query", "/tn", "Agrigate Farm").returncode

    # it starts when the user signs in: the runner is an administrator, so as a task, without a time limit
    task = wait(lambda: quiet("schtasks", "/query", "/tn", "Agrigate", "/xml").stdout, 60, "it does not start by itself")
    for part in (str(EXE), "--hidden", "HighestAvailable", "<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>", "<LogonTrigger>"):
        assert part in task, task

    # without a window, until it is started again: then the one that runs shows it
    window = lambda: ctypes.windll.user32.IsWindowVisible(ctypes.c_void_p(ctypes.windll.user32.FindWindowW(None, "Agrigate") or None))
    ctypes.windll.user32.FindWindowW.restype = ctypes.c_void_p
    assert not window()
    subprocess.run([str(EXE)], timeout=60, check=True)
    wait(window, 60, "no window")

    remove()
    wait(lambda: quiet("schtasks", "/query", "/tn", "Agrigate").returncode, 30, "it still starts by itself")


if __name__ == "__main__":
    try:
        test(Path(sys.argv[1]).resolve())
        print("ok")
    finally:
        for log in (OLD_SETTINGS.with_name("farm.log"), KEPT / "agrigate.log", APP / "velopack.log", OLD / "velopack.log", LOCAL / "velopack.log"):
            if log.exists():
                print(f"---- {log}\n" + log.read_text(encoding="utf-8", errors="replace")[-6000:])
