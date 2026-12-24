"""Test of the app as it is installed on Windows (workflow ci), with a release key made here and releases laid out as
on GitHub:

    python tests/test_windows_app.py "native/composeApp/build/compose/binaries/main/app/Agrigate"

It is installed, reads a file that is in use, updates itself, starts when the user signs in, shows its window when it is
started again, and goes when it is removed. It installs for the user it runs as.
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
sys.path.insert(0, str(ROOT / "drivers" / "dairyplan" / "tests"))
from dpdairy import dpdairy

TMP = Path(tempfile.mkdtemp())
APP = Path(os.environ["LOCALAPPDATA"]) / "Agrigate"
EXE = APP / "current" / "Agrigate.exe"
KEPT = Path.home() / ".config" / "agrigate"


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


def released(built: Path) -> tuple:
    """The app's installer as 9.0.1, and the address of a server here where 9.0.2 is released."""
    key, header = keys()
    app, site = TMP / "app", TMP / "site"
    shutil.copytree(built, app)
    with_key(app, header)
    vpk = shutil.which("vpk") or str(Path.home() / ".dotnet" / "tools" / "vpk.exe")
    packing = [subprocess.Popen([vpk, "pack", "--packId", "Agrigate", "--packTitle", "Agrigate", "--packVersion", version, "--packDir", str(app), "--mainExe", EXE.name,
                                 "--runtime", "win-x64", "--delta", "None", "--outputDir", str(TMP / version), "--yes"]) for version in ("9.0.1", "9.0.2")]
    assert [p.wait() for p in packing] == [0, 0]
    release, latest = site / "download" / "v9.0.2", site / "latest" / "download"
    for folder in (release, latest):
        folder.mkdir(parents=True)
    shutil.copy(next((TMP / "9.0.2").glob("*-full.nupkg")), release)
    signed = subprocess.check_output([sys.executable, str(ROOT / "firmware" / "sign_release.py"), "--feed", str(TMP / "9.0.2" / "releases.win.json"), "--key", str(key)])
    (latest / "releases.win.signed.json").write_bytes(signed)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(site)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return next((TMP / "9.0.1").glob("*Setup.exe")), f"http://127.0.0.1:{server.server_port}"


def settings(herd: Path) -> None:
    """As the app keeps them: a farm that is always on, for the programs of this computer."""
    KEPT.mkdir(parents=True, exist_ok=True)
    (KEPT / "settings.json").write_text(json.dumps({"settings": json.dumps({
        "connections": [
            {"id": "herd", "driver": "dairyplan", "address": str(herd)}, {"id": "gate", "driver": "vc3"},
            {"id": "robot", "driver": "astronaut", "address": "127.0.0.1:9", "name": "Robot 1"}],
        "onboarded": True, "alwaysOn": True, "serving": True, "apiPort": 8097})}))


def test(built: Path) -> None:
    setup, releases = released(built)
    subprocess.check_call([str(setup), "--silent"])
    quiet("taskkill", "/f", "/im", EXE.name)   # if the installer started it

    herd = TMP / "herd"
    herd.mkdir()
    (herd / "DpDairy.dat").write_bytes(dpdairy())
    settings(herd)
    with open(herd / "DpDairy.dat", "r+b"):   # in use, as DairyPlan has it
        subprocess.Popen([str(EXE), "--hidden"], env=dict(os.environ, AGRIGATE_UPDATES=releases))
        wait(lambda: "9.0.2" in (APP / "current" / "sq.version").read_text(), 300, "the app did not update itself")
        wait(lambda: get("/api")["service"] == "agrigate", 90, "the app does not answer")
        herd_read = wait(lambda: get("/api/animals")["animals"], 60, "the herd was not read")
        assert "BERTHA 4" in [a["name"] for a in herd_read], herd_read
    sources = {s["id"]: s for s in wait(lambda: get("/api/sources")["sources"])}
    assert list(sources) == ["herd", "gate", "robot"] and sources["robot"]["name"] == "Robot 1", sources
    assert "USBPcap" in wait(lambda: get("/api/sources")["sources"][1]["message"]), "no word of USBPcap, which a runner has not"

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

    subprocess.run([str(APP / "Update.exe"), "--uninstall", "--silent"])
    wait(lambda: not EXE.exists(), 60, "not removed")
    wait(lambda: quiet("schtasks", "/query", "/tn", "Agrigate").returncode, 30, "it still starts by itself")


if __name__ == "__main__":
    try:
        test(Path(sys.argv[1]).resolve())
        print("ok")
    finally:
        for log in (KEPT / "agrigate.log", APP / "velopack.log", APP.parent / "velopack.log"):
            if log.exists():
                print(f"---- {log}\n" + log.read_text(encoding="utf-8", errors="replace")[-6000:])
