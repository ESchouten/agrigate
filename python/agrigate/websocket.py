"""A WebSocket to a server on the farm network: text messages both ways (RFC 6455), for a server that
tells by itself next to its requests ("stream" in core/session_c.h). Only what that needs, without
a package of its own."""
from __future__ import annotations

import base64
import hashlib
import os
import socket
import ssl
import struct
import urllib.parse

TEXT, CLOSE, PING, PONG = 1, 8, 9, 10
MESSAGE_MAX = 4 * 1024 * 1024


class WebSocket:
    """Opens [url] with [headers]; OSError when the server is not there, refuses it or ends it."""

    def __init__(self, url: str, headers: dict, timeout: float):
        u = urllib.parse.urlsplit(url)
        self._in, self._parts = b"", []
        self._sock = socket.create_connection((u.hostname, u.port or (443 if u.scheme == "wss" else 80)), timeout=timeout)
        try:
            if u.scheme == "wss":
                self._sock = ssl.create_default_context().wrap_socket(self._sock, server_hostname=u.hostname)
            key = base64.b64encode(os.urandom(16)).decode()
            head = {"Host": u.netloc, "Upgrade": "websocket", "Connection": "Upgrade", "Sec-WebSocket-Key": key, "Sec-WebSocket-Version": "13", **headers}
            self._sock.sendall((f"GET {u.path or '/'} HTTP/1.1\r\n" + "".join(f"{k}: {v}\r\n" for k, v in head.items()) + "\r\n").encode())
            while b"\r\n\r\n" not in self._in:
                self._read()
                if len(self._in) > 65536:
                    raise ConnectionError("no answer to the WebSocket request")
            answer, _, self._in = self._in.partition(b"\r\n\r\n")
            status, *lines = answer.decode("latin-1").split("\r\n")
            said = {k.strip().lower(): v.strip() for k, _, v in (line.partition(":") for line in lines)}
            accept = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
            if status.split(" ")[1:2] != ["101"] or said.get("sec-websocket-accept") != accept:
                raise ConnectionError(f"no WebSocket: {status}")
        except BaseException:
            self._sock.close()
            raise

    def _read(self) -> None:
        data = self._sock.recv(65536)
        if not data:
            raise ConnectionError("the server closed the WebSocket")
        self._in += data

    def _send(self, kind: int, data: bytes) -> None:
        mask, n = os.urandom(4), len(data)
        size = bytes([0x80 | n]) if n < 126 else b"\xfe" + struct.pack(">H", n) if n < 65536 else b"\xff" + struct.pack(">Q", n)
        self._sock.sendall(bytes([0x80 | kind]) + size + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def send(self, text: bytes) -> None:
        self._send(TEXT, text)

    def _frame(self):
        """(last of its message, kind, data) of the first whole frame that came in, else None."""
        b = self._in
        if len(b) < 2:
            return None
        n, at = b[1] & 0x7F, 2
        if n >= 126:
            at = 4 if n == 126 else 10
            if len(b) < at:
                return None
            n = int.from_bytes(b[2:at], "big")
        if n > MESSAGE_MAX:
            raise ConnectionError("a message too long")
        if len(b) < at + n:
            return None
        self._in = b[at + n:]
        return bool(b[0] & 0x80), b[0] & 0x0F, b[at:at + n]

    def receive(self, timeout: float) -> list[bytes]:
        """The messages that came in, after waiting at most `timeout` seconds for something."""
        messages, frame = [], self._frame()
        if frame is None:
            self._sock.settimeout(timeout)
            try:
                self._read()
            except socket.timeout:
                return messages
            finally:
                self._sock.settimeout(15)   # for sending
            frame = self._frame()
        while frame is not None:
            last, kind, data = frame
            if kind == CLOSE:
                raise ConnectionError("the server closed the WebSocket")
            if kind == PING:
                self._send(PONG, data)
            elif kind != PONG:
                self._parts.append(data)
                if sum(map(len, self._parts)) > MESSAGE_MAX:
                    raise ConnectionError("a message too long")
                if last:
                    messages.append(b"".join(self._parts))
                    self._parts = []
            frame = self._frame()
        return messages

    def close(self) -> None:
        try:
            self._send(CLOSE, b"")
        except OSError:
            pass
        self._sock.close()
