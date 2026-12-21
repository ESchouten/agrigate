"""How a farm's sources are reached: a program's hands for the core, which says what there is to do
(core/agrigate.h, "the host"). A request, a file, or a line that stays open: a WebSocket, UDP, this
computer's own USB traffic."""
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

from .core import taken

ADMIN = ("usbpcap", "file")   # on Windows only an administrator reads these
SECRET = ("token", "password", "license")   # what is left out of a recording
# Windows: a program without a console window gets none for the commands it runs either
QUIET = subprocess.CREATE_NO_WINDOW if os.name == "nt" and not ctypes.windll.kernel32.GetConsoleWindow() else 0


class Carrier:
    """Carries the bytes of one source, on a thread of its own. tell: the core's side of it
    (agrigate_next, agrigate_answer, ... of this source)."""

    def __init__(self, tell, name: str, recording: list | None = None):
        self._tell, self._name, self._recording = tell, name, recording
        self._line = None
        self._thread = self._start(self._carry)

    def _start(self, work, *args) -> threading.Thread:
        thread = threading.Thread(target=work, args=args, name=self._name, daemon=True)
        thread.start()
        return thread

    def _carry(self) -> None:
        while True:
            task = json.loads(taken(self._tell("next", 250)) or "{}")
            do = task.get("do")
            if do == "end":
                return
            if do in ("request", "file"):   # apart: a line's messages do not wait for it
                self._start(self._fetch, task)
            elif do == "open":
                self._line = self._line or LINES[task["line"]["kind"]](self)
                self._line.open(task["line"])
            elif do == "send":
                self._line.send(task["text"] if "text" in task else bytes.fromhex(task["hex"]))
            elif do == "close":
                self._line.close()

    def join(self) -> None:
        self._thread.join()

    def _fetch(self, task: dict) -> None:
        status, body = (request if task["do"] == "request" else file)(task)
        if self._recording is not None and task["do"] == "request":
            self._recording.append({"request": f"{task['method']} {task['url']}", "status": status, "answer": shown(body)})
        self._tell("answer", status, body, len(body))

    # what a line says
    def opened(self) -> None:
        self._tell("opened")

    def received(self, data: bytes, text: bool = False) -> None:
        if text and self._recording is not None:
            self._recording.append({"line": self._name, "answer": shown(data)})
        self._tell("received", data, len(data))

    def closed(self, why: str) -> None:
        self._tell("closed", why.encode())


def shown(body: bytes):
    """An answer as a recording keeps it."""
    def hide(value):
        if isinstance(value, dict):
            return {k: "..." if any(s in k.lower() for s in SECRET) else hide(v) for k, v in value.items()}
        return [hide(v) for v in value] if isinstance(value, list) else value
    try:
        return hide(json.loads(body))
    except ValueError:
        return body.decode(errors="replace")


def request(task: dict) -> tuple[int, bytes]:
    # http.client, not urllib: urllib changes a header's case ("licensekey" -> "Licensekey") and a
    # T4C server then fails; the headers go out exactly as the core wrote them
    url, body = urllib.parse.urlsplit(task["url"]), task["body"].encode()
    kind = http.client.HTTPSConnection if url.scheme == "https" else http.client.HTTPConnection
    try:
        server = kind(url.hostname, url.port, timeout=task["timeoutMs"] / 1000)
        try:
            server.putrequest(task["method"], (url.path or "/") + ("?" + url.query if url.query else ""), skip_accept_encoding=True)
            for name, value in task["headers"].items():
                server.putheader(name, value)
            if body:
                server.putheader("Content-Length", str(len(body)))
            server.endheaders(body or None)
            answer = server.getresponse()
            return answer.status, answer.read()
        finally:
            server.close()
    except (OSError, http.client.HTTPException) as e:   # no route, refused, too late, not HTTP
        return 0, str(e).encode()


def file(task: dict) -> tuple[int, bytes]:
    address, name = task["address"], task["file"].rsplit("\\", 1)[-1]
    places = [address, os.path.join(address, name)] if address else [f"{drive}:\\{task['file']}" for drive in string.ascii_uppercase]
    path = next((p for p in places if os.path.isfile(p)), None)
    if not path:
        where = f"at {address}" if address else f"on this computer ({task['file']}): give its folder as the address"
        return 0, f"no {name} {where}".encode()
    try:
        if os.name != "nt":
            with open(path, "rb") as f:
                return 200, f.read()
        with tempfile.TemporaryDirectory() as folder:   # a snapshot: the program that keeps the file has it open
            copy = os.path.join(folder, name)
            made = subprocess.run(["esentutl", "/y", "/vss", path, "/d", copy], capture_output=True, text=True, errors="replace", creationflags=QUIET)
            if made.returncode or not os.path.isfile(copy):
                return 0, (f"no snapshot of {path} (it takes an administrator, and a drive of this computer): " + " ".join(made.stdout.split())[-300:]).encode()
            with open(copy, "rb") as f:
                return 200, f.read()
    except OSError as e:
        return 0, f"{path}: {e}".encode()


class WebSocket:
    def __init__(self, source: Carrier):
        self._source, self._line, self._socket = source, None, None

    def open(self, line: dict) -> None:
        self._line = line
        self._source._start(self._listen, line)

    def _listen(self, line: dict) -> None:
        from websockets.exceptions import WebSocketException
        from websockets.sync.client import connect
        try:   # no pings: the driver says "still here" itself, and the core ends a line that is silent
            with connect(line["url"], additional_headers=line["headers"], open_timeout=15, ping_interval=None, close_timeout=1) as self._socket:
                if self._line is line:
                    self._source.opened()
                    for message in self._socket:
                        self._source.received(message.encode() if isinstance(message, str) else message, text=True)
            why = "the server ended it"
        except (OSError, WebSocketException) as e:
            why = str(e)
        if self._line is line:   # not closed here
            self._source.closed(why)

    def send(self, message: str | bytes) -> None:
        from websockets.exceptions import WebSocketException
        try:
            self._socket.send(message)
        except (OSError, WebSocketException):
            pass   # gone: _listen says so

    def close(self) -> None:
        self._line = None
        if self._socket:
            self._socket.close()


class Udp:
    def __init__(self, source: Carrier):
        self._source, self._socket, self._to = source, None, None

    def open(self, line: dict) -> None:
        try:
            self._to = socket.gethostbyname(line["host"]), line["port"]
            self._socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._socket.bind(("0.0.0.0", 0))
            self._socket.settimeout(0.2)
        except OSError as e:
            return self._source.closed(str(e))
        self._source._start(self._listen, self._socket)
        self._source.opened()

    def _listen(self, own: socket.socket) -> None:
        while self._socket is own:
            try:
                data, (host, _) = own.recvfrom(65535)
            except (socket.timeout, ConnectionResetError):   # nothing yet; not there (Windows says so of the last send)
                continue
            except OSError:   # closed, or no network now
                time.sleep(0.2)
                continue
            if host == self._to[0]:
                self._source.received(data)

    def send(self, datagram: bytes) -> None:
        try:
            self._socket.sendto(datagram, self._to)
        except OSError:
            pass   # not there now: the driver says it again on its own

    def close(self) -> None:
        own, self._socket = self._socket, None
        if own:
            own.close()


class UsbPcap:
    """This computer's USB traffic (Windows, USBPcap), a capture per root hub; or a capture file, played
    back, in place of a hub."""

    def __init__(self, source: Carrier):
        self._source, self._running, self._closed = source, {}, False

    def open(self, line: dict) -> None:
        if line["hub"] and os.path.isfile(line["hub"]):
            self._source._start(self._play, line["hub"])
            return self._source.opened()
        program = shutil.which("USBPcapCMD") or os.path.join(os.environ.get("ProgramW6432") or os.environ.get("ProgramFiles", r"C:\Program Files"), "USBPcap", "USBPcapCMD.exe")
        try:
            listed = subprocess.run([program, "--extcap-interfaces"], capture_output=True, text=True, creationflags=QUIET).stdout
        except OSError as e:
            return self._source.closed(f"USBPcap is not installed ({program}): {e}")
        hubs = [line["hub"]] if line["hub"] else re.findall(r"interface \{value=([^}]+)\}", listed)
        if not hubs:
            return self._source.closed("USBPcap finds no USB root hub")
        self._source.opened()
        for hub in hubs:
            if hub not in self._running:
                self._running[hub] = None
                # at most 256 bytes of a packet: a serial adapter's are small, a disk's are not. Its smallest
                # buffer: it hands on what it captured when the buffer is full, and a cow is only a few bytes
                self._source._start(self._capture, hub, [program, "-d", hub, "-A", "-s", "256", "-b", "4096", "-o", "-"])

    def _capture(self, hub: str, command: list[str]) -> None:
        try:
            with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=QUIET) as running:
                self._running[hub] = running
                if self._closed:
                    running.terminate()
                self._hand_on(running.stdout)
                said = " ".join(running.stderr.read().decode(errors="replace").split())[-300:]
        except OSError as e:
            said = str(e)
        del self._running[hub]
        self._source.closed(f"USBPcapCMD stopped ({hub}): {said or 'it did not say why'}")

    def _play(self, path: str) -> None:
        with open(path, "rb") as capture:
            self._hand_on(capture)

    def _hand_on(self, stream) -> None:
        """The packets of a pcap stream: after its 24-byte header, each with 16 bytes before it, the length in them."""
        stream.read(24)
        while not self._closed and len(head := stream.read(16)) == 16:
            self._source.received(stream.read(int.from_bytes(head[8:12], "little")))

    def close(self) -> None:
        self._closed = True
        for running in list(self._running.values()):
            if running:
                running.terminate()


LINES = {"websocket": WebSocket, "udp": Udp, "usbpcap": UsbPcap}
