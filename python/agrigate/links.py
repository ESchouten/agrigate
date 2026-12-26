"""How a farm's sources are reached: a program's hands for the core, which says what there is to do
(core/agrigate.h, "the host"). A request, a file, or a line that stays open: Bluetooth, a WebSocket,
UDP, this computer's own USB traffic. And what a source wants kept until the next time."""
from __future__ import annotations

import asyncio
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
from pathlib import Path

from .core import taken

SECRET = ("token", "password", "license")   # what is left out of a recording
# Windows: a program without a console window gets none for the commands it runs either
QUIET = subprocess.CREATE_NO_WINDOW if os.name == "nt" and not ctypes.windll.kernel32.GetConsoleWindow() else 0


KEPT = Path(os.environ.get("APPDATA") or os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config") / "agrigate" / "kept.json"
_keeping = threading.Lock()


def kept(source: str) -> dict:
    """What is kept for a source ("discovery 00:12:FF:..") until the next time: "memory", what its driver
    wants to know then, "login", what it gave in the place of the password, and "address", where it was found."""
    try:
        return json.loads(KEPT.read_text(encoding="utf-8")).get(source, {})
    except (OSError, ValueError):
        return {}


def stored(name: str) -> dict | None:
    """What was read the last time, of a source that has it stored ("crv/herd.json")."""
    try:
        return json.loads((KEPT.parent / name).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def _write(path: Path, text: str) -> None:
    """Whole, or as it was: also when the power goes. Only for its own user: a login may be in it."""
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        new = path.with_suffix(".new")
        new.unlink(missing_ok=True)
        with open(os.open(new, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="utf-8") as f:
            f.write(text)
        os.replace(new, path)
    except OSError:
        pass   # the next connection takes longer, no more


def keep(source: str, **what) -> None:
    with _keeping:
        try:
            everything = json.loads(KEPT.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            everything = {}
        everything[source] = {**everything.get(source, {}), **what}
        _write(KEPT, json.dumps(everything, indent=1))


class Carrier:
    """Carries the bytes of one source, on a thread of its own. tell: the core's side of it
    (agrigate_next, agrigate_answer, ... of this source)."""

    def __init__(self, tell, name: str, recording: list | None = None, store: str = ""):
        self._tell, self.name, self._recording, self._store = tell, name, recording, store
        self._line = None
        self._thread = self.start(self._carry)

    def start(self, work, *args) -> threading.Thread:
        """Does this next to it, on a thread of its own."""
        thread = threading.Thread(target=work, args=args, name=self.name, daemon=True)
        thread.start()
        return thread

    def _carry(self) -> None:
        while True:
            task = json.loads(taken(self._tell("next", 250)) or "{}")
            do = task.get("do")
            if do == "end":
                return
            if do in ("request", "file"):   # apart: a line's messages do not wait for it
                self.start(self._fetch, task)
            elif do == "open":
                self._line = self._line or LINES[task["line"]["kind"]](self)
                self._line.open(task["line"])
            elif do == "send":
                self._line.send(task["text"] if "text" in task else bytes.fromhex(task["hex"]))
            elif do == "close":
                self._line.close()
            elif do == "keep":
                keep(self.name, memory=task["memory"])
            elif do == "login":
                keep(self.name, login=task["login"])
            elif do == "store":
                _write(KEPT.parent / self._store, json.dumps(task["stored"], ensure_ascii=False, indent=1))

    def join(self) -> None:
        self._thread.join()

    def _fetch(self, task: dict) -> None:
        status, body = (request if task["do"] == "request" else file)(task)
        if self._recording is not None and task["do"] == "request" and not task.get("secret"):
            self._recording.append({"request": f"{task['method']} {task['url']}", "status": status, "answer": shown(body)})
        self._tell("answer", task.get("id", 0), status, body, len(body))

    # what a line says
    def opened(self) -> None:
        self._tell("opened")

    def received(self, data: bytes, text: bool = False) -> None:
        if text and self._recording is not None:
            self._recording.append({"line": self.name, "answer": shown(data)})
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
            said = answer.read()
            if task.get("whole"):
                said = json.dumps({"location": answer.getheader("Location", ""), "cookies": answer.headers.get_all("Set-Cookie", []), "body": said.decode(errors="replace")}).encode()
            return answer.status, said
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
        self._source.start(self._listen, line)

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
        self._source.start(self._listen, self._socket)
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
        self._closed = False
        if line["hub"] and os.path.isfile(line["hub"]):
            self._source.start(self._play, line["hub"])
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
                self._source.start(self._capture, hub, [program, "-d", hub, "-A", "-s", "256", "-b", "4096", "-o", "-"])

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


class Bluetooth:
    """A machine's serial line over Bluetooth LE (bleak; classic Bluetooth only in the apps): bytes to `rx`,
    notifications from `tx`."""

    def __init__(self, source: Carrier):
        self._source, self._now = source, None   # the loop and the queue of the connection there is, or that is being made

    def open(self, line: dict) -> None:
        self._now = now = (asyncio.new_event_loop(), asyncio.Queue())
        self._source.start(lambda: now[0].run_until_complete(self._talk(line, now)))

    async def _talk(self, line: dict, now: tuple) -> None:
        from bleak import BleakClient
        why, ble, (_, out) = "the connection dropped", line["ble"], now
        try:
            address = await self._where(line)
            async with BleakClient(address, lambda _: out.put_nowait(None), timeout=10) as robot:
                await robot.start_notify(ble["tx"], lambda _, data: self._now is now and self._source.received(bytes(data)))
                if self._now is now:
                    if address != line["address"]:
                        keep(self._source.name, address=address)
                    self._source.opened()
                    while (data := await out.get()) is not None:
                        await robot.write_gatt_char(ble["rx"], data, response=False)
        except Exception as e:   # bleak's own, and each system's
            why = str(e) or type(e).__name__
        if self._now is now:   # not closed here
            self._now = None
            self._source.closed(why)

    async def _where(self, line: dict) -> str:
        """Its address; else where it was before, or the nearest there is (of that name)."""
        wanted = line["address"] or ""
        if re.fullmatch(r"([0-9a-fA-F]{2}[:-]){5}[0-9a-fA-F]{2}|[0-9a-fA-F-]{36}", wanted):
            return wanted
        if before := kept(self._source.name).get("address"):
            keep(self._source.name, address=None)   # until it answers there: else the next try looks for it
            return before
        if found := await _scan(line, wanted):
            return found[0]["address"]
        raise OSError("no robot found: is Bluetooth on, are you near, and is no other app connected to it?")

    def send(self, data: bytes) -> None:
        self._put(data)

    def close(self) -> None:
        self._put(None)
        self._now = None

    def _put(self, data: bytes | None) -> None:
        if self._now:
            loop, out = self._now
            try:
                loop.call_soon_threadsafe(out.put_nowait, data)
            except RuntimeError:
                pass   # it just ended


async def _scan(bluetooth: dict, name: str = "", seconds: float = 6) -> list[dict]:
    from bleak import BleakScanner
    found = []
    for address, (device, said) in (await BleakScanner.discover(timeout=seconds, return_adv=True)).items():
        called = said.local_name or device.name or ""
        known = address.lower().replace("-", ":").startswith(bluetooth["prefix"]) or bluetooth["ble"]["service"] in [u.lower() for u in said.service_uuids]
        if name.lower() in called.lower() if name else known:   # a Mac gives no real address, so there the name may be all there is
            found.append({"address": address, "name": called, "signal": said.rssi})
    return sorted(found, key=lambda f: -f["signal"])


def nearby(bluetooth: dict) -> list[dict]:
    """The machines in reach now, the strongest first: [{"address", "name", "signal" (dBm)}]. bluetooth: as a driver has it."""
    return asyncio.run(_scan(bluetooth))


LINES = {"bluetooth": Bluetooth, "websocket": WebSocket, "udp": Udp, "usbpcap": UsbPcap}
