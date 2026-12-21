"""Tests of the farm service as a Windows program (python/farm_app.py).

    python3 tests/test_farm_app.py                      # its settings, their window and its signed updates
    python tests/test_farm_app.py dist/agrigate-farm    # on Windows, with the built program: also
                                                        # installed, run and updated for real
The second form (workflow farm) installs for the user it runs as and takes the program off again.
"""
import base64, ctypes, functools, gc, http.server, json, os, shutil, subprocess, sys, tempfile, threading, time, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))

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
    farm = farm_app.Service()
    assert farm.changed() and json.loads(farm_app.CONFIG.read_text()) == {"token": "", "sources": []}   # made the first time
    farm.load()
    assert not farm.changed() and farm.sources() == [] and not farm.wants_administrator()
    assert get("http://127.0.0.1:8099/api")["service"] == "agrigate"   # no token: this computer only

    farm_app.CONFIG.write_bytes(b'\xef\xbb\xbf{"listen": "127.0.0.1:8098", "sources": [{"name": "Robot 1", "driver": "astronaut", "address": "127.0.0.1:9"}, {"driver": "dairyplan", "address": "%s"}]}'
                                % str(TMP).replace("\\", "\\\\").encode())
    assert farm.changed() and farm.wants_administrator()   # DairyPlan's file is read from a snapshot
    farm.load()
    assert [s["driver"] for s in get("http://127.0.0.1:8098/api/sources")["sources"]] == ["astronaut", "dairyplan"]
    wait(lambda: farm.sources()[1][1].startswith("GEA DairyPlan C21: no answer (no DpDairy.dat"), why="the file that is not there is not told")
    assert farm.sources()[0] == (False, "Robot 1: no answer (no message from 127.0.0.1:9)")

    for wrong, why in (("{", "farm_server.json: "), ('{"sources": [{"driver": "astronaut", "address": "127.0.0.1:9"}, {"driver": "nope"}]}', "farm_server.json: no driver 'nope'")):
        farm_app.CONFIG.write_text(wrong)
        farm.load()
        (ok, text), = farm.sources()
        assert not ok and text.startswith(why), text
    farm.stop()


def test_the_settings_window_writes_the_settings_file():
    try:
        import tkinter, tkinter.messagebox
        tkinter.Tk().destroy()
    except Exception as e:   # a computer without a screen (CI on Linux): workflow farm runs it on Windows
        return print("   no window here:", e)
    farm_app.CONFIG = TMP / "window" / "farm_server.json"
    farm_app.write({"listen": "127.0.0.1:8095", "sources": [{"driver": "t4c", "address": "10.4.1.1", "password": "key", "contracts": ["milk", "cow"], "note": 0}]})
    w = farm_app.Settings()
    row = lambda i: tuple(w.list.item(i, "values"))
    assert row(0) == ("", "T4C", "10.4.1.1") and w.on_one[0].instate(["disabled"])   # nothing chosen yet: nothing to change

    def source(index, do):
        """Opens the window of a source and calls do(it) while the settings window waits for it."""
        w.dialog = None
        later = lambda: do(w.dialog) if w.dialog else w.root.after(20, later)
        w.root.after(20, later)
        w.edit(index)

    def robot(d):   # a new one: a robot that tells by itself has an address and nothing to log in with
        d.kind.set("Lely Discovery")   # found by itself, and lets Agrigate in by its PIN
        assert d.ok.instate(["!disabled"]) and d.entry["user"].instate(["disabled"]) and d.entry["password"].instate(["!disabled"]) and "PIN" in d.login["text"]
        d.kind.set("T4C")
        assert d.ok.instate(["disabled"]) and d.entry["user"].instate(["!disabled"])
        d.kind.set("Astronaut")
        assert d.entry["user"].instate(["disabled"]) and d.box["presence"].instate(["disabled"]) and d.reads["presence"].get() and not d.reads["machines"].get()
        d.text["name"].set("Robot 1")
        assert d.ok.instate(["disabled"])   # not without its address
        d.text["address"].set(" 10.4.1.101 ")
        d.ok.invoke()
    source(None, robot)
    assert w.sources[1] == {"name": "Robot 1", "driver": "astronaut", "address": "10.4.1.101"} and row(1) == ("Robot 1", "Astronaut", "10.4.1.101")
    assert w.selected() == 1 and w.on_one[0].instate(["!disabled"])

    def server(d):   # what the file holds is what the window shows; everything read = as the file has it without
        assert d.kind.get() == "T4C" and d.text["password"].get() == "key"
        assert [c for c, read in d.reads.items() if read.get()] == ["machines", "animals"] and d.box["presence"].instate(["!disabled"])
        d.reads["machines"].set(False), d.reads["animals"].set(False), d.check()
        assert d.ok.instate(["disabled"])   # nothing to read
        for read in d.reads.values():
            read.set(True)
        d.check()
        d.ok.invoke()
    source(0, server)
    assert w.sources[0] == {"driver": "t4c", "address": "10.4.1.1", "password": "key", "note": 0}   # and what the window does not know stays

    def gate(d):   # another kind: only what that one has is kept
        d.kind.set("GEA VC3")
        assert "administrator" in d.hint["text"] and d.ok.instate(["!disabled"])
        d.text["address"].set("")
        d.ok.invoke()
    source(0, gate)
    assert w.sources[0] == {"driver": "vc3", "note": 0}, w.sources[0]

    source(1, lambda d: (d.text["address"].set("elsewhere"), d.top.destroy()))   # closed without OK: nothing changes
    assert w.sources[1]["address"] == "10.4.1.101"
    w.list.selection_set(1)
    w.remove()
    assert len(w.sources) == 1 and w.selected() is None
    w.token.set(" secret ")
    w.save()
    assert farm_app.read() == {"listen": "127.0.0.1:8095", "sources": [{"driver": "vc3", "note": 0}], "token": "secret"}, farm_app.read()
    assert farm_app.Service().wants_administrator()

    # a file that cannot be read is told, and stays until Save
    farm_app.CONFIG.write_text("{")
    told = []
    tkinter.messagebox.showwarning = lambda *text: told.append(text)
    w = farm_app.Settings()
    assert "farm_server.json" in told[0][1] and w.sources == [] and farm_app.CONFIG.read_text() == "{"
    w.save()
    assert farm_app.read() == {"token": "", "sources": []}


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
        assert wait(lambda: get("http://127.0.0.1:8097/api"), why="1.0.2 does not answer")["version"] == "1.0.2"
        told = log.read_text(encoding="utf-8")
        assert "started: version 1.0.1" in told and "update: " in told, told
        # the settings file is followed
        settings.write_text('{"listen": "127.0.0.1:8096", "sources": [{"driver": "discovery"}]}')
        wait(lambda: get("http://127.0.0.1:8096/api"), why="the changed settings were not taken")
        # a runner has no Bluetooth: that is what is wrong, not something missing in the program
        wrong = wait(lambda: get("http://127.0.0.1:8096/api/sources")["sources"][0]["message"], 60, "no word of the robot that is not there")
        assert "module" not in wrong.lower(), wrong
        print("without Bluetooth:", wrong)
        # started at login: the runner is an administrator, so as a task without a time limit
        task = wait(lambda: subprocess.run(["schtasks", "/query", "/tn", farm_app.NAME, "/xml"], capture_output=True, text=True).stdout)
        assert str(exe) in task and "HighestAvailable" in task and "<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>" in task and "<LogonTrigger>" in task, task
        # its settings window, and a second one that only brings the first to the front
        subprocess.Popen([str(exe), "--settings"])
        wait(lambda: ctypes.windll.user32.FindWindowW(None, farm_app.t("window")), why="no settings window")
        subprocess.run([str(exe), "--settings"], timeout=30)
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
            gc.collect()   # a window is taken down on the thread that made it, not on one of the farm's later
    if len(sys.argv) > 1:
        installed(Path(sys.argv[1]).resolve()); print("ok installed, updated and taken off")
