"""The farm service: a farm (farm.py) over HTTP, for other programs on the farm network, such as a
camera system that wants to know which cow it sees (docs/farm/API.md). It passes the API on as it is,
and answers the addresses of before it too (v2.py).

    agrigate serve farm.json

The settings are those of core/agrigate.h, with:
    "listen": "0.0.0.0:8099"   without it port 8099: for every computer when there is a token, else
                               for this computer only
    "token":  ""               what every request carries (Authorization: Bearer <token>); without
                               one only this computer is answered
Both the token and the sources' password can come from the environment instead (FARM_SERVER_TOKEN,
FARM_SERVER_PASSWORD), so that they do not have to be in the file. Whoever may ask may also tell a
machine what it can do, a manure robot to drive among it.
"""
from __future__ import annotations

import hmac
import ipaddress
import json
import os
import threading
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from . import v2
from .farm import WAIT, Farm, FarmError


class Server(ThreadingHTTPServer):
    """Answers from the start until close()."""
    daemon_threads = True

    def __init__(self, settings: dict, farm=Farm):
        self.token = settings.get("token") or os.environ.get("FARM_SERVER_TOKEN", "")
        password = os.environ.get("FARM_SERVER_PASSWORD", "")
        sources = [{**s, "password": s.get("password") or password} for s in settings.get("sources", [])]
        self.farm = farm(sources, name=settings.get("name", ""), version=settings.get("version", ""), refresh=settings.get("refreshSeconds", 300))
        try:   # without a token only this computer is answered, so only this computer is listened to
            host, _, port = (settings.get("listen") or ("0.0.0.0" if self.token else "127.0.0.1") + ":8099").rpartition(":")
            super().__init__((host or "0.0.0.0", int(port)), Handler)
        except Exception:
            self.farm.close()
            raise
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def close(self) -> None:
        self.shutdown()
        self.server_close()
        self.farm.close()

    def allows(self, headers, client: str) -> bool:
        if self.token:
            return hmac.compare_digest(headers.get("Authorization", "").encode(), b"Bearer " + self.token.encode())
        # this computer's own programs; not a web page from elsewhere that is open on it
        host = headers.get("Host", "")
        return local(client) and local(urllib.parse.urlsplit("//" + host).hostname) and headers.get("Origin") in (None, "http://" + host)


def local(host: str | None) -> bool:
    try:
        return host == "localhost" or ipaddress.ip_address(host).is_loopback
    except ValueError:
        return False


class Handler(BaseHTTPRequestHandler):
    server_version = "agrigate"

    def log_message(self, *args) -> None:   # quiet: a camera system asks often
        pass

    def answer(self, status: int, body: str) -> None:
        data = body.encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def refuse(self, status: int, error: str, message: str) -> None:
        self.answer(status, json.dumps({"error": error, "message": message}))

    def do_GET(self) -> None:
        if not self.server.allows(self.headers, self.client_address[0]):
            return self.refuse(401, "unauthorized", "Authorization: Bearer <token> needed" if self.server.token else "no token set: only this computer is answered")
        url = urllib.parse.urlsplit(self.path)
        path, query = url.path.rstrip("/") or "/api", {k: v[-1] for k, v in urllib.parse.parse_qs(url.query).items()}
        if path.endswith("/setup"):
            return self.refuse(403, "forbidden", "a source's user is made on this computer itself: agrigate setup")
        if self.command == "GET" and path == "/api/events" and "text/event-stream" in self.headers.get("Accept", ""):
            return self.stream(int(self.headers.get("Last-Event-ID") or query.get("after") or 0))
        try:
            before = v2.answer(self.server.farm, path, query) if self.command == "GET" else None
        except FarmError as e:
            return self.refuse(e.status, e.error, str(e))
        if before is not None:
            return self.answer(200, json.dumps(before, ensure_ascii=False))
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode(errors="replace")
        self.answer(*self.server.farm.ask(self.command, path + ("?" + url.query if url.query else ""), body))

    do_POST = do_GET

    def stream(self, after: int) -> None:
        """The events as server-sent events, for as long as the client listens."""
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            after = after or self.server.farm.call("GET", "/api")["lastEvent"]
            while True:
                news = self.server.farm.events(after, WAIT)
                for event in news["events"]:
                    self.wfile.write(f"id: {event['seq']}\ndata: {json.dumps(event, ensure_ascii=False)}\n\n".encode())
                self.wfile.write(b": still here\n\n")   # or the client is gone: the end
                self.wfile.flush()
                after = news["last"]
        except (OSError, FarmError):
            pass
