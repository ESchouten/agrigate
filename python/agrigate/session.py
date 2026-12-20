"""A session with one source on the farm (core/session_c.h): the farm's management server, a
robot, a feeding station. What it knows is read per contract, the same whatever the source is:

    from agrigate.session import Session
    with Session("t4c", "192.168.1.10", "user", "password") as farm:
        for robot in farm.milk()["robots"]:        # core/milk_c.h describes every field
            print(robot["name"], robot["state"])
        for cow in farm.cow()["animals"]:          # core/cow_c.h
            print(cow["number"], cow["name"], cow["reproduction"])
    with Session("astronaut", "10.4.1.101", on_event=print) as robot:
        robot.identity()["places"]                 # core/identity_c.h: which animal is where
        robot.events(after=0)

A T4C server also takes the farm's licence key instead of a login: Session("t4c", address, "", key).

What to say and what the answers mean is in the drivers (drivers/, C++), the same code as in
the apps; this module only moves their bytes: HTTP requests, or UDP datagrams on a thread of its
own for a source that tells by itself, or a snapshot copy of a file on this computer. A server that also tells which animal is where by itself
(fullsense) is listened to over a WebSocket on such a thread. It reads only.
"""
from __future__ import annotations

import ctypes
import http.client
import json
import os
import re
import shutil
import socket
import string
import subprocess
import tempfile
import threading
import time
import urllib.parse

from websockets.exceptions import WebSocketException
from websockets.sync.client import connect

from .core import LOGIN_REJECTED, OK, UNEXPECTED, UNREACHABLE, UNSUPPORTED, drivers, lib as _lib, text  # noqa: F401

SECRET = ("token", "password", "license")   # answer fields left out of a recording
IDENTITY_SECONDS = 10   # a server that has to be asked: how often for which animal is where
STREAM_AGAIN = 10, 300  # a stream or a capture that is not there: tried again after so many seconds, twice as long each time, at most
STREAM_SILENT = 40      # a stream that said nothing for so long is gone (core/session_c.h)
FILE_SECONDS = 3600     # a file is not read again sooner: each read is a snapshot of its drive
ADMIN_LINKS = ("usbpcap", "file")   # on Windows only an administrator reads these
# Windows: a program without a console window gets none for the commands it runs either
QUIET = subprocess.CREATE_NO_WINDOW if os.name == "nt" and not ctypes.windll.kernel32.GetConsoleWindow() else 0


class SessionError(Exception):
    def __init__(self, result: int, message: str):
        super().__init__(message or ["", "no answer from the source", "user name or password rejected",
                                     "unexpected answer", "the driver does not serve this"][result])
        self.result = result


def _captures(address: str) -> list:
    """What a "usbpcap" link reads (core/session_c.h): a capture file to play back, or per USB
    root hub the command that captures it."""
    hub = re.sub(r":\d+$", "", address)
    if os.path.isfile(hub):
        return [hub]
    cmd = shutil.which("USBPcapCMD") or os.path.join(os.environ.get("ProgramW6432") or os.environ.get("ProgramFiles", r"C:\Program Files"), "USBPcap", "USBPcapCMD.exe")
    try:
        hubs = re.findall(r"interface \{value=([^}]+)\}", subprocess.run([cmd, "--extcap-interfaces"], capture_output=True, text=True, creationflags=QUIET).stdout)
    except OSError as e:
        raise SessionError(UNREACHABLE, f"USBPcap is not installed ({cmd}): {e}") from None
    if not hubs:
        raise SessionError(UNREACHABLE, "USBPcap finds no USB root hub")
    # at most 256 bytes of a packet: a serial adapter's are small, a disk's are not. Its smallest
    # buffer: it hands on what it captured when the buffer is full, and a cow is only a few bytes
    return [[cmd, "-d", h, "-A", "-s", "256", "-b", "4096", "-o", "-"] for h in ([hub] if hub else hubs)]


def _file(link: dict, address: str) -> bytes:
    """What a "file" link reads (core/session_c.h): the file at the address, in that folder, or
    where the link says it is on one of this computer's drives. On Windows a snapshot copy of it:
    the program that keeps it has it open."""
    name = link["file"].rsplit("\\", 1)[-1]
    places = [address, os.path.join(address, name)] if address else [f"{drive}:\\{link['file']}" for drive in string.ascii_uppercase]
    path = next((p for p in places if os.path.isfile(p)), None)
    if not path:
        raise SessionError(UNREACHABLE, f"no {name} " + (f"at {address}" if address else f"on this computer ({link['file']}): give its folder as the address"))
    if os.name != "nt":
        with open(path, "rb") as f:
            return f.read()
    with tempfile.TemporaryDirectory() as folder:
        copy = os.path.join(folder, name)
        try:
            made = subprocess.run(["esentutl", "/y", "/vss", path, "/d", copy], capture_output=True, text=True, errors="replace", creationflags=QUIET)
        except OSError as e:
            raise SessionError(UNREACHABLE, f"no snapshot of {path}: {e}") from None
        if made.returncode or not os.path.isfile(copy):
            raise SessionError(UNREACHABLE, f"no snapshot of {path} (it takes an administrator, and a drive of this computer): " + " ".join(made.stdout.split())[-300:])
        with open(copy, "rb") as f:
            return f.read()


def _packets(stream):
    """The packets of a pcap stream: after its 24-byte header, each with 16 bytes before it that end in its length."""
    stream.read(24)
    while len(head := stream.read(16)) == 16:
        yield stream.read(int.from_bytes(head[8:12], "little"))


def now_ms() -> int:
    return int(time.time() * 1000)


def _hide(value):
    if isinstance(value, dict):
        return {k: "..." if any(s in k.lower() for s in SECRET) else _hide(v) for k, v in value.items()}
    return [_hide(v) for v in value] if isinstance(value, list) else value


class Session:
    """One source. `contracts`: what is read from it ("milk", "cow", "identity"): what its driver
    serves, or only those of them given, so that what another source already tells is not read twice.
    on_event: called with each new identity event, on the thread that found it. With on_event or
    refresh, a server that tells by itself which animal is where (a link with "stream") is listened to
    once a read has logged in; identity() then asks it nothing, only when the stream is not there.
    refresh: read every contract again every so many seconds, on a thread of its own, for latest();
    identity every IDENTITY_SECONDS.
    recording: a list that gets every request and its answer, logins and passwords left out (to
    see what a real server says)."""

    def __init__(self, driver: str, address: str, user: str = "", password: str = "", timeout: float = 15,
                 recording: list | None = None, on_event=None, refresh: float = 0, contracts: list[str] | None = None):
        info = next((d for d in drivers() if d["id"] == driver), None)
        if not info:
            raise ValueError(f"no driver '{driver}': one of " + ", ".join(d["id"] for d in drivers()))
        if contracts is not None and (unknown := set(contracts) - set(info["contracts"])):
            raise ValueError(f"'{driver}' does not serve " + ", ".join(sorted(unknown)) + ": only " + ", ".join(info["contracts"]))
        self.driver, self.address, self.link = driver, address, info["links"][0]
        self.contracts = [c for c in info["contracts"] if contracts is None or c in contracts]
        if self.link["kind"] not in ("http", "udp", "usbpcap", "file"):
            raise ValueError(f"'{driver}' is reached over {self.link['kind']}: see agrigate.Robot")
        self.timeout, self.recording, self.on_event = timeout, recording, on_event
        self.notes = ""   # what the last read had to leave out
        self._captures = _captures(address) if self.link["kind"] == "usbpcap" else []
        self._capturing = []       # the capture programs that run
        self._capture_error = ""   # what the one that stopped last said
        self._s = _lib().session_open(driver.encode(), address.encode(), user.encode(), password.encode())
        self._lock = threading.RLock()      # one call at a time in the driver
        self._reading = threading.RLock()   # one read at a time: what is told meanwhile comes in between its requests
        self._telling = threading.RLock()   # the events in their order, whichever thread found them
        self._seen = 0
        self._latest = {c: (self._known(c), "not read yet") for c in self.contracts}
        self._stop = threading.Event()
        self._sock = self._stream = None
        self._threads = []   # the link's own
        self.listening = False   # a stream tells now
        if self.link["kind"] == "udp":
            host, _, port = address.partition(":")
            self._to = (host, int(port or self.link["port"]))
            self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._sock.bind(("0.0.0.0", 0))
            self._sock.settimeout(0.1)
            self._threads = [threading.Thread(target=self._listen, name=f"{driver} {address}", daemon=True)]
        elif self._captures:
            self._threads = [threading.Thread(target=self._read_capture, args=(capture,), name=f"{driver} {address}", daemon=True) for capture in self._captures]
        elif refresh:
            self._threads = [threading.Thread(target=self._refresh, args=(max(refresh, FILE_SECONDS) if self.link["kind"] == "file" else refresh,), name=f"{driver} {address}", daemon=True)]
        if self.link.get("stream") and "identity" in self.contracts and (refresh or on_event):
            self._stream = threading.Thread(target=self._follow, name=f"{driver} {address} stream", daemon=True)
            self._stream.start()
        for thread in self._threads:
            thread.start()

    # ---- the contracts
    def milk(self) -> dict:
        """The milking robots, read now (core/milk_c.h)."""
        return self.read("milk")

    def cow(self) -> dict:
        """The herd, read now (core/cow_c.h)."""
        return self.read("cow")

    def identity(self) -> dict:
        """Which animal is at each place (core/identity_c.h)."""
        return self.read("identity")

    def events(self, after: int = 0) -> dict:
        """The identity events after event `after`."""
        with self._lock:
            return json.loads(text(_lib().identity_events_json, self._s, int(after)))

    def read(self, contract: str) -> dict:
        with self._reading:
            self._run(getattr(_lib(), contract + "_read"))
            known = self._known(contract)
        if contract == "identity":
            self._tell()
        return known

    def setup(self, user: str, password: str) -> None:
        """Make the server's own user for Agrigate (drivers() says which have "setup"), logged in
        as a user who may make users. The one call that writes to a source (core/session_c.h)."""
        with self._reading:
            self._run(lambda s: _lib().session_setup(s, user.encode(), password.encode()))

    def _run(self, start) -> None:
        L = _lib()
        with self._lock:
            L.session_tick(self._s, now_ms())
            started = start(self._s)
            request = text(L.session_request_json, self._s)
        if started != OK:
            raise SessionError(started, "")
        if self.link["kind"] == "file":
            content = _file(self.link, self.address)
            with self._lock:
                L.session_incoming(self._s, content, len(content), now_ms())
        while request:
            status, body = self._send(json.loads(request))
            with self._lock:
                L.session_response(self._s, status, body, len(body))
                request = text(L.session_request_json, self._s)
        with self._lock:
            self.notes, result = text(L.session_last_error, self._s), L.session_result(self._s)
        if result != OK:
            raise SessionError(result, "; ".join(filter(None, (self.notes, self._capture_error))))

    def latest(self, contract: str) -> tuple[dict, str]:
        """What is known now, without waiting for the source: (data, what is wrong or ""). For a
        source that has to be asked that is what the last read (every `refresh` seconds; a file every
        FILE_SECONDS) gave."""
        if self.listening and contract == "identity":
            return self._known(contract), ""
        if self.link["kind"] in ("http", "file"):
            return self._latest[contract]
        try:
            return self.read(contract), ""
        except SessionError as e:
            return self._known(contract), str(e)

    def _known(self, contract: str) -> dict:
        with self._lock:
            return json.loads(text(getattr(_lib(), contract + "_json"), self._s))

    def _tell(self):
        if not self.on_event:
            return
        with self._telling:
            new = self.events(self._seen)
            self._seen = new["last"]
            for e in new["events"]:
                try:
                    self.on_event(self, e)
                except Exception:
                    pass

    # ---- http
    def _refresh(self, every: float):
        # which animal is where is asked every IDENTITY_SECONDS, as it is about now; the rest every `every`
        full = 0.0
        while not self._stop.is_set():
            due = time.monotonic() >= full
            for contract in self.contracts:
                if not due and contract != "identity":
                    continue
                try:
                    result = self.read(contract), ""
                except SessionError as e:
                    result = self._known(contract), str(e)
                self._latest[contract] = result
            if due:
                full = time.monotonic() + every
            self._stop.wait(min(every, IDENTITY_SECONDS) if "identity" in self.contracts else every)

    def _send(self, r: dict) -> tuple[int, bytes]:
        # http.client, not urllib: urllib changes a header's case ("licensekey" -> "Licensekey") and
        # a T4C server then fails; the driver's headers go out exactly as it wrote them
        u = urllib.parse.urlsplit(r["url"])
        conn_type = http.client.HTTPSConnection if u.scheme == "https" else http.client.HTTPConnection
        body = r["body"].encode()
        try:
            conn = conn_type(u.hostname, u.port, timeout=self.timeout)
            try:
                conn.putrequest(r["method"], (u.path or "/") + ("?" + u.query if u.query else ""), skip_accept_encoding=True)
                for k, v in r["headers"].items():
                    conn.putheader(k, v)
                if body:
                    conn.putheader("Content-Length", str(len(body)))
                conn.endheaders(body or None)
                answer = conn.getresponse()
                status, body = answer.status, answer.read()
            finally:
                conn.close()
        except OSError:   # no route, refused, timeout
            status, body = 0, b""
        if self.recording is not None:
            try:
                said = _hide(json.loads(body))
            except ValueError:
                said = body.decode(errors="replace")
            self.recording.append({"request": r["method"] + " " + r["url"], "status": status, "answer": said})
        return status, body

    # ---- a stream next to http
    def _follow(self):
        L, wait = _lib(), STREAM_AGAIN[0]
        while not self._stop.wait(1):   # until a read has logged in
            with self._lock:
                ask = text(L.session_stream_json, self._s) if self._s else ""
            if not ask:
                continue
            ask = json.loads(ask)
            try:   # no pings: the driver says "still here" itself, and silence ends the stream
                with connect(ask["url"], additional_headers=ask["headers"], open_timeout=self.timeout, ping_interval=None, close_timeout=1) as stream:
                    self._carry(stream, ask["url"])
            except (OSError, WebSocketException):   # not there (any more), or a server without it: it is asked as ever
                pass
            with self._lock:
                if not self._s:
                    return
                if self.listening:
                    wait = STREAM_AGAIN[0]
                    self._latest["identity"] = self._known("identity"), ""
                self.listening = False
                L.session_link_down(self._s)
            self._stop.wait(wait)
            wait = min(2 * wait, STREAM_AGAIN[1])

    def _carry(self, stream, url: str) -> None:
        """Moves the stream's messages until it is gone or silent."""
        L, heard, buf = _lib(), time.monotonic(), ctypes.create_string_buffer(2048)
        while not self._stop.is_set() and time.monotonic() - heard < STREAM_SILENT:
            out = []
            with self._lock:
                if not self._s:
                    return
                L.session_tick(self._s, now_ms())
                while (n := L.session_outgoing(self._s, buf, len(buf))) > 0:
                    out.append(buf.raw[:n].decode())
            for message in out:
                stream.send(message)
            try:
                said = stream.recv(0.1)
            except TimeoutError:
                said = None
            if said is not None:
                data = said.encode() if isinstance(said, str) else said
                with self._lock:
                    L.session_incoming(self._s, data, len(data), now_ms())
                if self.recording is not None:
                    self.recording.append({"stream": url, "answer": data.decode(errors="replace")})
                heard, self.listening = time.monotonic(), True
            self._tell()   # also what a tick found

    # ---- udp
    def _flush(self):
        L, buf = _lib(), ctypes.create_string_buffer(2048)
        while True:
            with self._lock:
                n = L.session_outgoing(self._s, buf, len(buf))
            if n <= 0:
                return
            try:
                self._sock.sendto(buf.raw[:n], self._to)
            except OSError:
                pass   # the source is not there (now): the driver tries again on its own

    def _listen(self):
        L = _lib()
        while not self._stop.is_set():
            with self._lock:
                L.session_tick(self._s, now_ms())
            self._flush()
            try:
                data, (host, _) = self._sock.recvfrom(65535)
            except (socket.timeout, ConnectionResetError):
                continue
            except OSError:
                time.sleep(0.2)
                continue
            if host != self._to[0]:
                continue
            with self._lock:
                L.session_incoming(self._s, data, len(data), now_ms())
            self._tell()

    # ---- usbpcap
    def _read_capture(self, capture):
        """Plays a capture file back, or keeps a root hub's capture program running: one that stops
        (no administrator, the hub gone) is started again, a little later each time."""
        if isinstance(capture, str):
            with open(capture, "rb") as stream:
                return self._hand_in(stream)
        wait = STREAM_AGAIN[0]
        while not self._stop.is_set():
            try:
                with subprocess.Popen(capture, stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=QUIET) as running:
                    self._capturing.append(running)
                    if self._stop.is_set():   # closed meanwhile
                        running.terminate()
                    if self._hand_in(running.stdout):
                        wait = STREAM_AGAIN[0]
                    said = " ".join(running.stderr.read().decode(errors="replace").split())[-300:]
                self._capturing.remove(running)
            except OSError as e:
                said = str(e)
            self._capture_error = f"USBPcapCMD stopped ({capture[2]}): {said or 'it did not say why'}"
            self._stop.wait(wait)
            wait = min(2 * wait, STREAM_AGAIN[1])

    def _hand_in(self, stream) -> bool:
        """Hands in the packets of a pcap stream until it ends; whether there were any."""
        L, any_ = _lib(), False
        for packet in _packets(stream):
            with self._lock:
                if not self._s or self._stop.is_set():
                    break
                L.session_incoming(self._s, packet, len(packet), now_ms())
            any_, self._capture_error = True, ""
            self._tell()
        return any_

    def close(self) -> None:
        if not self._s:
            return
        self._stop.set()
        for running in list(self._capturing):
            running.terminate()
        for thread in (*self._threads, self._stream):
            if thread:
                thread.join(2)
        if self._sock:
            _lib().session_stop(self._s)
            self._flush()
            self._sock.close()
        with self._reading, self._lock:
            _lib().session_close(self._s)
            self._s = None

    def __enter__(self):
        return self

    def __exit__(self, *exc) -> None:
        self.close()
