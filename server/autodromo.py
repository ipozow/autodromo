#!/usr/bin/env python3
"""Optional private league host for Autódromo. Binds only to loopback."""

import argparse
import hashlib
import json
import math
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit, parse_qs

from duels import Grid, Reject
from engine import Engine, MAX_INPUTS
from standings import Standings


class Host(ThreadingHTTPServer):
    request_queue_size = 64
    daemon_threads = False

    def __init__(self, address, engine, database):
        super().__init__(address, Handler)
        self.engine = engine
        self.lock = threading.RLock()
        self.standings = Standings(database)
        self.grid = Grid(engine, self.standings)
        self.slots = threading.BoundedSemaphore(48)
        self.uploads = threading.BoundedSemaphore(3)

    def process_request(self, request, address):
        if not self.slots.acquire(blocking=False):
            self.shutdown_request(request)
            return
        request.settimeout(12)
        super().process_request(request, address)

    def process_request_thread(self, request, address):
        try:
            super().process_request_thread(request, address)
        finally:
            self.slots.release()

    def service_actions(self):
        with self.lock:
            self.grid.refresh(time.monotonic())

    def server_close(self):
        super().server_close()
        self.grid.close()
        self.standings.db.close()


def identity(value):
    if not re.fullmatch(r"Bearer [0-9a-f]{64}", value):
        raise Reject(401)
    return hashlib.sha256(value[7:].encode("ascii")).hexdigest()


def number(query, k, maximum):
    value = query.get(k, [])
    if len(value) != 1 or not re.fullmatch(r"[0-9]{1,9}", value[0]) or int(value[0]) > maximum:
        raise Reject(400)
    return int(value[0])


def category(query):
    return tuple(number(query, key, size) for key, size in zip("cmwa", (2, 3, 2, 1)))


def command(data):
    doc = json.loads(data)
    if not isinstance(doc, dict) or set(doc) != {"seq", "input"}:
        raise Reject(400)
    seq, values = doc["seq"], doc["input"]
    if type(seq) is not int or not 0 <= seq < (1 << 31):
        raise Reject(400)
    if not isinstance(values, list) or len(values) != 10:
        raise Reject(400)
    for i, x in enumerate(values):
        if type(x) not in (int, float) or not -1 <= x <= 1 or not math.isfinite(x):
            raise Reject(400)
        if i not in (2, 6) and x < 0:
            raise Reject(400)
        if i > 2 and x != int(x):
            raise Reject(400)
    return seq, tuple(values)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        # Never log bearer credentials, names or query parameters.
        pass

    def reply(self, value, status=200):
        binary = isinstance(value, bytes)
        data = value if binary else json.dumps(value, separators=(",", ":")).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/octet-stream" if binary else "application/json")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("X-Content-Type-Options", "nosniff")
        if self.close_connection:
            self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(data)

    def dispatch(self):
        try:
            try:
                result = self.route()
            except (ValueError, UnicodeError, OverflowError, RecursionError):
                raise Reject(400) from None
        except Reject as error:
            self.close_connection = True
            self.reply({"error": error.status}, error.status)
            return
        self.reply(result)

    def body(self, maximum):
        sizes = self.headers.get_all("Content-Length", [])
        if len(sizes) != 1 or not re.fullmatch("[0-9]{1,10}", sizes[0]):
            raise Reject(411)
        n = int(sizes[0])
        if n > maximum:
            raise Reject(413)
        data = self.rfile.read(n)
        if len(data) != n:
            raise Reject(400)
        return data

    def route(self):
        host = self.server
        if len(self.path) > 512 or "Transfer-Encoding" in self.headers:
            raise Reject(400)
        driver = identity(self.headers.get("Authorization", ""))
        url = urlsplit(self.path)
        path = url.path
        q = parse_qs(url.query, strict_parsing=True, max_num_fields=10, errors="strict")
        if self.command == "GET":
            if "Content-Length" in self.headers and self.headers["Content-Length"] != "0":
                raise Reject(400)
            with host.lock:
                if path == "/v1/board":
                    board = host.standings.board(driver, category(q), number(q, "week", 1),
                                                 number(q, "offset", 10000000) if "offset" in q else 0,
                                                 number(q, "ladder", 10000000) if "ladder" in q else 0)
                    board["openings"] = host.grid.openings(driver, time.monotonic())
                    return board
                if re.fullmatch("/v1/invitation/[0-9]{8}", path):
                    room = host.grid.invited(path.rsplit("/", 1)[1], driver, time.monotonic())
                    return {"category": list(room.key)}
                if re.fullmatch("/v1/ghost/[0-9]{1,16}", path):
                    data = host.standings.ghost(int(path.split("/")[-1]))
                    if data:
                        return data
            raise Reject(404)
        if path in ("/v1/lap", "/v1/join", "/v1/meeting"):
            def pilot():
                if len(q.get("name", [])) != 1 or not host.engine.valid(q["name"][0]):
                    raise Reject(400)
                return category(q), q["name"][0]

            if path != "/v1/lap":
                self.body(0)
                key, name = pilot()
                invite = None
                if path == "/v1/meeting":
                    values = q.get("invite", [])
                    if len(values) != 1 or not re.fullmatch("new|[0-9]{8}", values[0]):
                        raise Reject(400)
                    invite = values[0]
                with host.lock:
                    return host.grid.join(driver, name, key, time.monotonic(), invite)
            if not host.uploads.acquire(blocking=False):
                raise Reject(503)
            try:
                data = self.body(MAX_INPUTS)
                key, name = pilot()
                # Native replay releases the GIL and never holds the live
                # grid lock. Only a server-generated recording is retained.
                verified = host.engine.verify(key, data)
                if not verified:
                    raise Reject(422)
                seconds, recording = verified
                with host.lock:
                    stored = host.standings.publish(key, driver, name, recording, seconds)
                return {"stored": stored, "seconds": seconds}
            finally:
                host.uploads.release()
        match = re.fullmatch("/v1/(sync|leave)/([0-9a-f]{24})", path)
        if match:
            args = command(self.body(512)) if match[1] == "sync" else ()
            if not args:
                self.body(0)
            with host.lock:
                return host.grid.sync(driver, match[2], time.monotonic(), *args)
        raise Reject(404)

    do_GET = dispatch
    do_POST = dispatch


def main():
    root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--assets", type=Path, default=root / "assets")
    parser.add_argument("--library", type=Path, default=root / "build/compat/librace_host.dylib")
    parser.add_argument("--database", type=Path, default=root / "build/league.sqlite3")
    args = parser.parse_args()
    engine = Engine(args.library, args.assets)
    with Host(("127.0.0.1", args.port), engine, args.database) as server:
        print(f"Autódromo  http://127.0.0.1:{server.server_port}", flush=True)
        try:
            server.serve_forever(poll_interval=.1)
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
