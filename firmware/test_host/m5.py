"""The simulated buttons (device.cpp) and the simulated robot next to them, for a test: put a finger on a
button, see what is on the screen, ask the API."""
import json
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "drivers", "discovery", "tests"))
from fake_robot import FakeRobot  # noqa: E402


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def until(what, seconds=15, why=""):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        got = what()
        if got:
            return got
        time.sleep(0.03)
    raise AssertionError(why() if callable(why) else why or "in vain")


class Barn:
    """The air of a barn with one simulated robot, that takes one connection at a time."""

    def __init__(self, **robot):
        self.robot, self.line, self.away, self.connections = FakeRobot(**robot), None, False, 0
        self.port = socket.create_server(("127.0.0.1", 0))
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        while True:
            line, _ = self.port.accept()
            if self.away:
                line.close()
                continue
            self.line, self.robot.on = line, line.sendall
            self.connections += 1
            try:
                while data := line.recv(4096):
                    try:
                        self.robot.write(data).send(None)
                    except StopIteration:
                        pass
            except OSError:
                pass
            self.robot.on, self.line = lambda data: None, None
            line.close()

    def drop(self):
        """The connection is lost."""
        self.line.shutdown(socket.SHUT_RDWR)


class M5:
    program = None    # build.buttons()
    pictures = None   # a folder: every screen that shows() waited for is kept there, as a picture for the guide

    def __init__(self, barn=None, state=None, env=None, **settings):
        self.barn = barn or Barn()
        self.folder = state or tempfile.mkdtemp()
        self.port = free_port()
        self.shown = 0
        if settings:
            with open(os.path.join(self.folder, "flash.json"), "w") as f:
                json.dump(settings, f)
        self.env = dict(os.environ, M5_STATE=self.folder, M5_ROBOT="127.0.0.1:%d" % self.barn.port.getsockname()[1], M5_PORT=str(self.port), **env or {})
        self.on()

    def on(self):
        self.log = open(os.path.join(self.folder, "log"), "a+")
        self.it = subprocess.Popen([M5.program], env=self.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log, text=True)

    def __enter__(self):
        return self

    def __exit__(self, *wrong):
        self.it.kill()
        self.it.wait()
        log = open(self.log.name).read()
        if wrong[0]:
            print("--- its screen:", getattr(self, "seen", None), "\n--- its log:\n" + log)
        else:
            assert "no room on the screen" not in log, log

    # ---- hands and eyes
    def tell(self, line):
        self.it.stdin.write(line + "\n")
        self.it.stdin.flush()
        return json.loads(self.it.stdout.readline())

    def press(self, button, seconds=0.1):
        time.sleep(0.1)   # nobody is faster: the screen is there just before the buttons are
        self.tell(f"down {button}")
        time.sleep(seconds)
        self.tell(f"up {button}")

    def hold(self, button):
        self.press(button, 1.7)

    def look(self):
        """The texts on the screen, without the icons."""
        texts = ("".join(c for c in t if not "\uf000" <= c <= "\uf8ff").strip() for t in self.tell("look")["texts"])
        self.seen = [t for t in texts if t]
        return self.seen

    def shows(self, *texts, seconds=15):
        """Waits until each of [texts] is somewhere on the screen, on one line or more."""
        until(lambda: (there := " ".join(self.look())) and all(t in there for t in texts), seconds, lambda: f"{texts} not on the screen: {self.seen}")
        if M5.pictures:
            self.shown += 1
            words = re.sub(r"\W+", "-", " ".join(texts))[:40]
            self.picture(os.path.join(M5.pictures, f"{threading.current_thread().name}-{self.shown:02}-{words}.png"))
        return self.seen

    def picture(self, path):
        raw = path + ".raw"
        self.tell("picture " + raw)
        with open(raw, "rb") as f:
            pixels = [v for v, in struct.iter_unpack("<H", f.read())]
        os.remove(raw)
        rows = b"".join(b"\0" + bytes(c for v in pixels[y:y + 320] for c in ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
                        for y in range(0, len(pixels), 320))
        with open(path, "wb") as f:
            f.write(b"\x89PNG\r\n\x1a\n")
            for kind, data in ((b"IHDR", struct.pack(">IIBBBBB", 320, 240, 8, 2, 0, 0, 0)), (b"IDAT", zlib.compress(rows)), (b"IEND", b"")):
                f.write(struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data)))

    def settings(self):
        with open(os.path.join(self.folder, "flash.json")) as f:
            return json.load(f)

    def crash(self):
        self.it.stdin.write("crash\n")
        self.it.stdin.flush()
        assert self.it.wait(5) == 43
        time.sleep(1)   # a restart takes a while
        self.on()

    def restarted(self):
        """It restarted by itself, and is on again."""
        assert self.it.wait(30) == 42
        self.on()
