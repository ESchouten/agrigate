"""Tests of the farm service as a Windows program (python/farm_app.py).

    python3 tests/test_farm_app.py                      # its settings file and its signed updates
    python tests/test_farm_app.py dist/agrigate-farm    # on Windows, with the built program: also
                                                        # installed, run and updated for real
The second form (workflow farm) installs for the user it runs as and takes the program off again.
"""
import base64, functools, http.server, json, os, shutil, subprocess, sys, tempfile, threading, time, types, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))
try:
    import bleak  # noqa: the package also holds the Bluetooth robots
except ImportError:
    m = types.ModuleType("bleak"); m.BleakClient = m.BleakScanner = object; sys.modules["bleak"] = m

import farm_app
from cryptography.exceptions import InvalidSignature

TMP = Path(tempfile.mkdtemp())
FEED = {"Assets": [{"PackageId": "AgrigateFarm", "Version": v, "Type": kind, "FileName": f"AgrigateFarm-{v}-{kind.lower()}.nupkg", "SHA256": "AB", "Size": 1}
                   for v, kind in (("1.6.9", "Full"), ("1.6.10", "Full"), ("1.6.11", "Delta"))]}


def keys(name: str = "key") -> tuple:
    """A release key made here: its private half as a file for the signer, its public half as the buttons' header."""
    key, header = TMP / f"{name}.pem", TMP / f"{name}.h"
    subprocess.check_call(["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(key)])
    public = subprocess.check_output(["openssl", "ec", "-in", str(key), "-pubout"], stderr=subprocess.DEVNULL, text=True)
    header.write_text("static const char kReleaseKey[] =\n" + "\n".join(f'    "{line}\\n"' for line in public.strip().splitlines()) + ";\n")
    return key, header


def signed(feed: bytes, key: Path, app: str = "farm") -> bytes:
    """As a release signs it (firmware/sign_release.py)."""
    path = TMP / "releases.win.json"
    path.write_bytes(feed)
    return subprocess.check_output([sys.executable, str(ROOT / "firmware" / "sign_release.py"), "--feed", str(path), "--app", app, "--key", str(key)])


def get(url: str) -> dict:
    with urllib.request.urlopen(url, timeout=5) as r:
        return json.loads(r.read())


def wait(what, seconds: float = 20, why: str = ""):
    end = time.time() + seconds
    while time.time() < end:
        try:
            if found := what():
                return found
        except OSError:
            pass
        time.sleep(0.5)
    raise AssertionError(why or what)


def test_the_release_key_is_the_buttons():
    assert farm_app.KEY == ROOT / "firmware" / "src" / "ReleaseKey.h" and farm_app.release_key().curve.name == "secp256r1"


def test_only_a_feed_the_release_key_signed_for_this_program():
    key, header = keys()
    farm_app.KEY = header
    feed = json.dumps(FEED).encode()
    assert farm_app.verified_feed(signed(feed, key)) == feed
    other, _ = keys("other")
    changed = json.dumps(dict(json.loads(signed(feed, key)), feed=base64.b64encode(feed.replace(b"1.6.10", b"1.6.99")).decode())).encode()
    for wrong in (signed(feed, other), signed(feed, key, app="clean"), changed):   # another key, the desktop app's feed, a changed feed
        try:
            farm_app.verified_feed(wrong)
            raise AssertionError("taken")
        except InvalidSignature:
            pass


def test_the_newest_full_package_above_this_version():
    feed = json.dumps(FEED).encode()
    assert farm_app.newer(feed, "1.6.9")["FileName"] == "AgrigateFarm-1.6.10-full.nupkg"   # 10 is above 9, the delta is not taken
    assert farm_app.newer(feed, "1.6.10") is None and farm_app.newer(feed, "1.7.0") is None
    assert farm_app.newer(b'{"Assets": []}', "1.6.9") is None


def test_the_service_follows_its_settings_file():
    farm_app.CONFIG = TMP / "settings" / "farm_server.json"
    farm = farm_app.Farm()
    assert farm.changed() and json.loads(farm_app.CONFIG.read_text()) == {"token": "", "sources": []}   # made the first time
    farm.load()
    assert not farm.changed() and farm.sources() == [] and not farm.wants_administrator()
    assert get("http://127.0.0.1:8099/api/status")["service"] == "agrigate farm"   # no token: this computer only

    farm_app.CONFIG.write_bytes(b'\xef\xbb\xbf{"listen": "127.0.0.1:8098", "sources": [{"name": "Robot 1", "driver": "astronaut", "address": "127.0.0.1:9"}, {"driver": "dairyplan", "address": "%s"}]}'
                                % str(TMP).replace("\\", "\\\\").encode())
    assert farm.changed() and farm.wants_administrator()   # DairyPlan's file is read from a snapshot
    farm.load()
    assert [s["driver"] for s in get("http://127.0.0.1:8098/api/status")["sources"]] == ["astronaut", "dairyplan"]
    wait(lambda: farm.sources()[1][1].startswith("dairyplan: no DpDairy.dat"), why="the file that is not there is not told")
    assert farm.sources()[0] == (False, "Robot 1: no message from 127.0.0.1:9")

    for wrong, why in (("{", "farm_server.json: "), ('{"sources": [{"driver": "astronaut", "address": "127.0.0.1:9"}, {"driver": "nope"}]}', "farm_server.json: no driver 'nope'")):
        farm_app.CONFIG.write_text(wrong)
        farm.load()
        (ok, text), = farm.sources()
        assert not ok and text.startswith(why), text
    farm.stop()


def installed(dist: Path) -> None:
    """The built program with a release key made here: installed, then updated by itself from a
    release laid out as on GitHub, and taken off again."""
    key, header = keys("installed")
    app = TMP / "app"
    shutil.copytree(dist, app)
    shutil.copy(header, app / "_internal" / "ReleaseKey.h")
    vpk = shutil.which("vpk") or str(Path.home() / ".dotnet" / "tools" / "vpk.exe")
    for version in ("1.0.1", "1.0.2"):
        subprocess.check_call([vpk, "pack", "--packId", "AgrigateFarm", "--packTitle", farm_app.NAME, "--packVersion", version, "--packDir", str(app),
                               "--mainExe", "agrigate-farm.exe", "--runtime", "win-x64", "--delta", "None", "--outputDir", str(TMP / version), "--yes"])
    site = TMP / "site" / "download"
    (site / "farm").mkdir(parents=True)
    (site / "farm" / "releases.win.signed.json").write_bytes(signed((TMP / "1.0.2" / "releases.win.json").read_bytes(), key))
    (site / "farm-v1.0.2").mkdir()
    shutil.copy(TMP / "1.0.2" / "AgrigateFarm-1.0.2-full.nupkg", site / "farm-v1.0.2")
    releases = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(TMP / "site")))
    threading.Thread(target=releases.serve_forever, daemon=True).start()

    home = Path(os.environ["LOCALAPPDATA"]) / "AgrigateFarm"
    exe, log, settings = home / "current" / "agrigate-farm.exe", farm_app.DATA / "farm.log", farm_app.DATA / "farm_server.json"
    stop = lambda: subprocess.run(["taskkill", "/f", "/im", exe.name], capture_output=True)
    try:
        subprocess.check_call([str(TMP / "1.0.1" / "AgrigateFarm-win-Setup.exe"), "--silent"])
        assert exe.exists()
        stop()   # if the installer started it
        farm_app.DATA.mkdir(parents=True, exist_ok=True)
        settings.write_text('{"listen": "127.0.0.1:8097", "sources": []}')
        subprocess.Popen([str(exe)], env=dict(os.environ, VELOPACK_FIRSTRUN="true", AGRIGATE_FARM_UPDATES=f"http://127.0.0.1:{releases.server_port}"))
        # it finds 1.0.2, installs it and comes back
        wait(lambda: "1.0.2" in (home / "current" / "sq.version").read_text(), 180, "not updated to 1.0.2")
        wait(lambda: "started: version 1.0.2" in log.read_text(encoding="utf-8"), 60, "1.0.2 did not start")
        assert wait(lambda: get("http://127.0.0.1:8097/api/status"), why="1.0.2 does not answer")["service"] == "agrigate farm"
        told = log.read_text(encoding="utf-8")
        assert "started: version 1.0.1" in told and "update: " in told, told
        # the settings file is followed
        settings.write_text('{"listen": "127.0.0.1:8096", "sources": []}')
        wait(lambda: get("http://127.0.0.1:8096/api/status"), why="the changed settings were not taken")
        # started at login: the runner is an administrator, so as a task without a time limit
        task = wait(lambda: subprocess.run(["schtasks", "/query", "/tn", farm_app.NAME, "/xml"], capture_output=True, text=True).stdout)
        assert str(exe) in task and "HighestAvailable" in task and "<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>" in task and "<LogonTrigger>" in task, task
        # for a user who is no administrator: among that user's own programs to start
        stop()
        farm_app.administrator = lambda: False
        farm_app.start_at_login(True)
        assert farm_app.starts_at_login() and subprocess.run(["schtasks", "/query", "/tn", farm_app.NAME], capture_output=True).returncode
        farm_app.start_at_login(False)
        assert not farm_app.starts_at_login()
    finally:
        print(log.read_text(encoding="utf-8") if log.exists() else "no farm.log")
        stop()
        if (home / "Update.exe").exists():
            subprocess.run([str(home / "Update.exe"), "--uninstall", "--silent"])
    wait(lambda: not exe.exists(), 60, "not taken off")


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"):
            fn(); print("ok", name)
    if len(sys.argv) > 1:
        installed(Path(sys.argv[1]).resolve()); print("ok installed, updated and taken off")
