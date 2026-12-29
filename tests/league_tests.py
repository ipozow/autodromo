"""Run with the private league dylib. All connections stay on loopback."""

import argparse
import base64
import http.client
import json
import os
import re
import select
import signal
import time
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from urllib.parse import quote
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "server"))
from autodromo import Host, Engine, Handler  # noqa: E402
from duels import Grid, Reject  # noqa: E402
from standings import Standings  # noqa: E402

KEY = "c=0&m=0&w=0&a=0"
ACCEL = (1, 0, 0, 0, 0, 0, 0, 0, 0, 0)


class DelayedLink(Handler):
    """Inject an uplink and a downlink delay outside the simulation lock."""

    def route(self):
        if not self.path.startswith("/v1/sync/"):
            return super().route()
        self.number = getattr(self, "number", 0) + 1
        # Deterministic 32-50 ms transit, with a longer tail every 37th
        # update on a persistent connection. Both seats still share time.
        n = self.number
        time.sleep(.016 + (7 * n % 11) / 1000)
        reply = super().route()
        time.sleep(.016 + (5 * n % 9) / 1000 + (.042 if n % 37 == 0 else 0.))
        self.server.delays += 1
        self.server.spikes += n % 37 == 0
        return reply


class InterruptedLink(DelayedLink):
    """Lose accepted replies without rolling back the server-side action."""

    def reply(self, value, status=200):
        if status == 200 and isinstance(value, dict) and "room" in value:
            phase = None
            if self.path.startswith("/v1/join?"):
                phase = "join"
            elif (self.path.startswith("/v1/sync/") and value["opponent"] and not value["countdown"]
                  and value["sequence"] > 10):
                phase = "launch"
            if phase:
                key = (value["room"], value["seat"], phase)
                with self.server.lock:
                    if key not in self.server.lost:
                        self.server.lost.add(key)
                        self.close_connection = True
                        return
        super().reply(value, status)


class League(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.path = Path(self.tmp.name) / "test.sqlite3"
        self.server = Host(("127.0.0.1", 0), engine, self.path)
        self.thread = threading.Thread(target=self.server.serve_forever, args=(.03,))
        self.thread.start()

    def tearDown(self):
        self.server.shutdown()
        self.thread.join()
        self.server.server_close()
        self.tmp.cleanup()

    def request(self, target, data=None, seat=1, code=200, port=None):
        conn = http.client.HTTPConnection("127.0.0.1", port or self.server.server_port, timeout=8)
        headers = {"Authorization": f"Bearer {seat:064x}"} if seat else {}
        try:
            conn.request("POST" if data is not None else "GET", "/v1/" + target, data, headers)
            result = conn.getresponse()
            body = result.read()
            self.assertEqual(result.status, code, target)
            return json.loads(body) if result.getheader("Content-Type") == "application/json" else body
        finally:
            conn.close()

    def test_relocatable_kit(self):
        work = Path(self.tmp.name) / "Prueba con espacios"
        work.mkdir()
        archive = work / "host.zip"
        subprocess.run([sys.executable, ROOT / "tools/league_kit.py", "--build",
                        options.library.resolve().parent, "--output", archive], check=True)
        with zipfile.ZipFile(archive) as files:
            self.assertFalse(any(".sqlite" in n or n.endswith((".ghost", ".pyc")) for n in files.namelist()))
        subprocess.run(["/usr/bin/unzip", "-q", archive], cwd=work, check=True)
        folder = work / "Autodromo-Liga"
        data = work / "Perfiles"
        env = dict(os.environ, AUTODROMO_LEAGUE_DATA=str(data))
        process = subprocess.Popen([folder / "Iniciar.command", "--port", "0"], cwd=work,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
        try:
            output = b""
            deadline = time.monotonic() + 8
            while process.poll() is None and time.monotonic() < deadline:
                if select.select([process.stdout], [], [], .2)[0]:
                    block = os.read(process.stdout.fileno(), 4096)
                    if not block:
                        break
                    output += block
                    ready = re.search(rb"http://127[.]0[.]0[.]1:([0-9]+)\n", output)
                    if ready:
                        break
            else:
                self.fail(output)
            self.assertIsNone(process.poll(), output)
            self.assertRegex(output, rb"http://127[.]0[.]0[.]1:[0-9]+")
            port = int(ready[1])
            for circuit in range(3):
                join = "join?" + KEY.replace("c=0", f"c={circuit}") + "&name=Mar"
                room = self.request(join, b"", port=port)["room"]
                self.assertTrue(self.request("leave/" + room, b"", port=port)["left"])
            submission = self.request("lap?" + KEY + "&name=Mar", fixture, port=port)
            self.assertTrue(submission["stored"])
            self.assertTrue((data / "league.sqlite3").is_file())
            self.assertFalse(list(folder.rglob("*.sqlite3*")))
        finally:
            if process.poll() is None:
                process.send_signal(signal.SIGINT)
            try:
                process.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.communicate()
                self.fail("The standalone host did not release its connections")
        self.assertEqual(process.returncode, 0)

    def test_ghost_service(self):
        board = "board?" + KEY + "&week=0"
        lap = "lap?" + KEY + "&name=" + quote("M. Díaz")
        self.request(board, seat=0, code=401)
        self.assertEqual(self.request(board)["total"], 0)
        self.request("lap?" + KEY + "&name=__", fixture, code=400)
        self.request(lap, canonical, code=422)  # a ghost is not a run of controls
        self.request(lap, fixture[:-8], code=422)
        self.request(lap.replace("m=0", "m=1"), fixture, code=422)
        verified = self.request(lap, fixture)
        self.assertTrue(verified["stored"])
        self.assertFalse(self.request(lap, fixture)["stored"])
        self.assertEqual(self.request(board, seat=2)["rank"], 0)
        self.request(lap, fixture, seat=2)
        b = self.request(board, seat=2)
        self.assertEqual((b["rank"], b["total"]), (2, 2))
        self.assertEqual(b["items"][0]["name"], "M. Díaz")
        self.assertEqual(b["items"][0]["seconds"], verified["seconds"])
        self.assertEqual(self.request("ghost/" + str(b["items"][0]["id"])), canonical)
        self.request("ghost/9999999", code=404)
        self.assertEqual(self.request(board.replace("week=0", "week=1"))["total"], 2)

    def test_invitation(self):
        create = "meeting?" + KEY + "&name=Mar&invite=new"
        first = self.request(create, b"")
        code = first["invite"]
        self.assertRegex(code, r"^[0-9]{8}$")
        self.assertEqual(first["room"], self.request(create, b"")["room"])
        card = "invitation/" + code
        visit = create.replace("Mar", "Sol").replace("new", code)
        self.request(card, code=409)
        self.assertEqual(self.request(card, seat=2), {"category": [0, 0, 0, 0]})
        board = "board?" + KEY + "&week=0"
        self.assertFalse(self.request(board, seat=3)["openings"])
        public = self.request("join?" + KEY + "&name=Paz", b"", seat=3)
        self.assertNotEqual(public["room"], first["room"])
        self.assertEqual(self.request(board, seat=2)["openings"][0]["waiting"], 1)
        self.request(visit.replace(code, "42"), b"", seat=2, code=400)
        self.request(visit.replace("w=0", "w=1"), b"", seat=2, code=410)
        rival = self.request(visit, b"", seat=2)
        self.assertEqual((rival["room"], rival["opponent"]), (first["room"], "Mar"))
        self.assertEqual(self.request(visit, b"", seat=2)["room"], first["room"])
        self.request(card, seat=4, code=410)
        self.request(visit, b"", seat=4, code=410)
        self.request("join?" + KEY + "&name=Sol", b"", seat=2, code=409)
        result = self.request("leave/" + first["room"], b"")
        self.assertEqual((result["eligible"], result["change"]), (0, 0))
        for seat in (1, 2):
            info = self.request(board, seat=seat)
            self.assertEqual((info["starts"], info["wins"], info["rating"], info["skill"]), (0, 0, 75, 1200))

    def test_invitation_cancel(self):
        create = "meeting?" + KEY + "&name=Mar&invite=new"
        with patch("duels.secrets.randbelow", side_effect=(3, 3, 4312)):
            first = self.request(create, b"")
            other = self.request(create, b"", seat=2)
        self.assertEqual((first["invite"], other["invite"]), ("00000003", "00004312"))
        self.request("leave/" + first["room"], b"")
        self.request("invitation/00000003", seat=3, code=410)
        self.assertEqual(self.request("invitation/00004312", seat=3)["category"], [0, 0, 0, 0])

    def test_open_races(self):
        join = "join?" + KEY + "&name=Mar"
        own = self.request(join, b"")
        request = "board?" + KEY + "&week=0"
        self.assertFalse(self.request(request)["openings"])
        waiting = self.request(request, seat=2)["openings"]
        self.assertEqual(waiting, [dict(category=[0, 0, 0, 0], waiting=1, compatible=1)])
        self.request(join.replace("m=0", "m=3"), b"", seat=3)
        self.assertEqual(len(self.request(request, seat=2)["openings"]), 2)
        match = self.request(join.replace("Mar", "Sol"), b"", seat=2)
        self.assertEqual(match["room"], own["room"])
        self.assertEqual(self.request(request, seat=3)["openings"], [])
        self.assertEqual(self.request(request, seat=4)["openings"][0]["category"], [0, 3, 0, 0])

    def test_reconnecting_queue(self):
        db = Standings(":memory:")
        self.addCleanup(db.db.close)
        grid = Grid(engine, db)
        self.addCleanup(grid.close)
        key = (0, 0, 0, 0)
        room = grid.join("a", "Mar", key, 0.)["room"]
        self.assertFalse(grid.openings("b", 3.))
        rival = grid.join("b", "Sol", key, 3.)["room"]
        self.assertNotEqual(room, rival)
        grid.sync("a", room, 4., 5, ACCEL)
        grid.refresh(4.1)
        self.assertEqual(grid.sync("b", rival, 4.2, 8, ACCEL)["opponent"], "Mar")
        self.assertFalse(grid.openings("c", 4.2))

    def test_ladder_ties_and_pages(self):
        db = Standings(":memory:")
        self.addCleanup(db.db.close)
        for i in range(25):
            db.register(str(i), f"Mar {i}")
            db.db.execute("UPDATE drivers SET starts=1, rated=1, skill=? WHERE id=?", (1720 - i//3, str(i)))
        db.db.commit()
        key = (1, 2, 0, 0)
        start = db.board("23", key, False, 0)
        self.assertEqual((start["competitors"], start["skill_rank"]), (25, 22))
        self.assertEqual(len(start["league"]), 20)
        rest = db.board("23", key, False, 0, 20)
        self.assertEqual(rest["league_offset"], 20)
        rows = start["league"] + rest["league"]
        self.assertEqual([row["place"] for row in rows], [1 + 3*(i//3) for i in range(25)])
        self.assertEqual([row["name"] for row in rows if row["mine"]], ["Mar 23"])
        self.assertTrue(all("id" not in row for row in rows))
        self.assertEqual(len(set(row["name"] for row in rows)), 25)

    def test_pairing(self):
        join = "join?" + KEY + "&name=Mar"
        first = self.request(join, b"")
        self.assertEqual(self.request(join, b"")["room"], first["room"])
        self.request(join.replace("c=0", "c=1"), b"", code=409)
        other = self.request(join.replace("m=0", "m=2"), b"", seat=3)
        self.assertNotEqual(other["room"], first["room"])
        second = self.request(join.replace("Mar", "Sol"), b"", seat=2)
        self.assertEqual((second["opponent"], second["room"]), ("Mar", first["room"]))
        channel = "sync/" + first["room"]
        body = json.dumps(dict(seq=12, input=ACCEL))
        self.request(channel, body, seat=3, code=404)
        self.request(channel, b'{"position":0}', code=400)
        self.request(channel, json.dumps(dict(seq=1, input=[8]*10)), code=400)
        self.request(channel, body)
        response = self.request(channel, body.replace("12", "11"))
        self.assertEqual(response["sequence"], 12)
        self.assertGreater(response["countdown"], 0)
        self.assertEqual(len(base64.b64decode(response["packet"])), 1072)
        self.request("leave/" + first["room"], b"")
        self.request("leave/" + first["room"], b"")
        result = self.request(channel, body, seat=2)
        self.assertEqual(struct.unpack_from("<ffff", base64.b64decode(result["packet"])),
                         (1, 0, 1, 1))
        self.assertEqual(result["wins"], 1)
        self.assertEqual(self.request(channel, body)["rating"], 65)
        self.assertTrue(self.request("leave/" + other["room"], b"", seat=3)["left"])
        self.assertEqual(self.request("board?" + KEY + "&week=0", seat=3)["starts"], 0)

    def test_real_client(self):
        if not client:
            self.skipTest("Pass --client to exercise the app transport")
        subprocess.run([str(client), str(ROOT / "assets"), str(self.tmp.name),
                        f"http://127.0.0.1:{self.server.server_port}"], check=True, timeout=40)

    def test_classified_race(self):
        if not options.finish:
            self.skipTest("Pass --finish for a full real-time race")
        if options.jitter:
            self.server.RequestHandlerClass = InterruptedLink if options.reconnect else DelayedLink
            self.server.lost = set()
            self.server.delays = self.server.spikes = 0
        count = options.pairs
        processes = []
        deadline = time.monotonic() + 150
        try:
            for i in range(count):
                folder = Path(self.tmp.name) / f"duel-{i}"
                folder.mkdir()
                processes.append(subprocess.Popen([
                    str(client), str(ROOT / "assets"), str(folder),
                    f"http://127.0.0.1:{self.server.server_port}", "--shared" if count > 1 else "--finish"]))
                # Confirm each pairing before adding the next two pilots.
                # Every process expects to hold its own car in seat zero.
                limit = time.monotonic() + 8
                while True:
                    with self.server.lock:
                        active = sum(r.start is not None and r.ended is None
                                     for r in self.server.grid.rooms.values())
                    if active == i + 1:
                        break
                    self.assertIsNone(processes[-1].poll(), f"Pair {i + 1} left before the grid")
                    self.assertLess(time.monotonic(), limit, f"Missing grid {i + 1}")
                    time.sleep(.02)
            print(f"{count} live rooms, {2 * count} connected pilots", flush=True)
            for process in processes:
                self.assertEqual(process.wait(timeout=max(.1, deadline - time.monotonic())), 0)
        finally:
            for process in processes:
                if process.poll() is None:
                    process.kill()
                process.wait()
        if options.jitter:
            print(f"Delayed {self.server.delays} sync responses, {self.server.spikes} spikes", flush=True)
            self.assertGreater(self.server.delays, 1000 * count)
            self.assertGreater(self.server.spikes, 20 * count)
            if options.reconnect:
                self.assertEqual(len(self.server.lost), 4 * count)
                print(f"Recovered {len(self.server.lost)} missing replies", flush=True)
        with sqlite3.connect(self.path) as db:
            self.assertEqual(db.execute("SELECT COUNT(*) FROM outcomes").fetchone(), (count,))
            self.assertEqual(db.execute("SELECT COUNT(*) FROM points").fetchone(), (count,))
            self.assertEqual(db.execute(
                "SELECT skill,rating,wins,starts,rated,COUNT(*) FROM drivers GROUP BY 1,2,3,4,5 ORDER BY skill"
            ).fetchall(), [(1184, 79, 0, 1, 1, count), (1216, 79, 1, 1, 1, count)])
        board = self.request("board?" + KEY + "&week=0")
        self.assertEqual(board["competitors"], count * 2)
        self.assertEqual([r["place"] for r in board["league"]], [1] * count + [1 + count] * count)

    def test_player_ui(self):
        if not options.game:
            self.skipTest("Pass --game to drive two full Metal game instances")
        subprocess.run([str(options.game), str(options.game.parent / "generated"), str(self.tmp.name),
                        f"http://127.0.0.1:{self.server.server_port}"], check=True, timeout=120)

    def test_expiry(self):
        # Exercise timeouts without relying on scheduling or artificial sleeps.
        db = Standings(":memory:")
        grid = Grid(engine, db)
        try:
            key = (0, 0, 0, 0)
            game = grid.join("a", "Mar", key, 0)["room"]
            grid.join("b", "Sol", key, .5)
            grid.sync("a", game, 4.4, 1, ACCEL)
            grid.sync("b", game, 5., 1, ACCEL)
            moved = grid.sync("a", game, 5.4, 2, ACCEL)
            packet = base64.b64decode(moved["packet"])
            self.assertGreater(struct.unpack_from("<f", packet, 16)[0], -18.)
            grid.sync("b", game, 12., 2, ACCEL)
            grid.refresh(15.5)
            self.assertEqual(db.stats("a")["rating"], 65)
            self.assertEqual(db.stats("b")["wins"], 1)
            grid.refresh(120.)
            self.assertRaises(Reject, grid.sync, "a", game, 121.)
        finally:
            grid.close()
            db.db.close()

    def test_no_ranking_for_parked_cars(self):
        db = Standings(":memory:")
        self.addCleanup(db.db.close)
        grid = Grid(engine, db)
        self.addCleanup(grid.close)
        key = (0, 0, 0, 0)
        for attempt in range(2):
            t = 60. * attempt
            room = grid.join("a", "Mar", key, t)["room"]
            grid.join("b", "Sol", key, t)
            for seq in range(1, 8):
                for driver in ("a", "b"):
                    info = grid.sync(driver, room, t + seq * 5, seq, (0,) * 10)
                    self.assertFalse(info["eligible"])
            if not attempt:
                grid.refresh(t + 46.)
                for driver in ("a", "b"):
                    self.assertEqual(db.stats(driver)["rating"], 65)
                    self.assertEqual(db.stats(driver)["wins"], 0)
            else:
                grid.sync("a", room, t + 35.1)
                self.assertEqual(db.stats("a")["rating"], 55)
            for driver in ("a", "b"):
                self.assertEqual(db.stats(driver)["skill"], 1200)
                self.assertEqual(db.stats(driver)["rated"], 0)
                self.assertEqual(db.stats(driver)["starts"], attempt + 1)

    def test_ranked_outcomes(self):
        db = Standings(":memory:")
        self.addCleanup(db.db.close)
        db.register("a", "Alex")
        db.register("b", "Blanca")
        key = (0, 0, 0, 0)
        self.assertEqual(db.board("b", key, False, 0)["competitors"], 0)
        self.assertEqual(db.score("one", ("a", "b"), 1, (4, -5), True), -16)
        self.assertEqual(db.stats("a")["skill"], 1184)
        self.assertEqual(db.stats("b")["skill"], 1216)
        self.assertEqual(db.stats("a")["rating"], 79)
        self.assertEqual(db.stats("b")["rating"], 70)
        self.assertEqual(db.score("one", ("a", "b"), 1, (4, -5), True), -16)
        self.assertEqual(db.stats("a")["starts"], 1)
        for rank, driver in enumerate(("b", "a"), 1):
            table = db.board(driver, key, False, 0)
            self.assertEqual((table["competitors"], table["skill_rank"]), (2, rank))
        self.assertEqual(db.score("left", ("a", "b"), 0, (0, -10)), 0)
        self.assertEqual(db.stats("a")["skill"], 1184)
        self.assertGreater(db.score("upset", ("a", "b"), 0, (4, 4), True), 16)
        self.assertEqual(db.stats("a")["skill"] + db.stats("b")["skill"], 2400)
        self.assertEqual(db.stats("b")["rated"], 2)

    def test_tiered_search(self):
        db = Standings(":memory:")
        self.addCleanup(db.db.close)
        grid = Grid(engine, db)
        self.addCleanup(grid.close)
        for pilot, value in (("a", 1200), ("b", 1580), ("c", 1530), ("d", 2850)):
            db.register(pilot, pilot)
            db.db.execute("UPDATE drivers SET skill=? WHERE id=?", (value, pilot))
        db.db.commit()
        key = (0, 0, 0, 0)
        a = grid.join("a", "Mar", key, 0.)["room"]
        b = grid.join("b", "Sol", key, .1)["room"]
        self.assertNotEqual(a, b)
        c = grid.join("c", "Sur", key, .2)
        self.assertEqual((c["room"], c["opponent"], c["opponent_skill"]), (b, "Sol", 1580))
        d = grid.join("d", "Paz", key, .3)["room"]
        for at in (5., 10., 11.9):
            self.assertFalse(grid.sync("a", a, at, int(at*2), ACCEL)["opponent"])
            self.assertFalse(grid.sync("d", d, at, int(at*2), ACCEL)["opponent"])
            grid.refresh(at)
        grid.refresh(12.1)
        first = grid.sync("a", a, 12.2, 40, ACCEL)
        alias = grid.sync("d", d, 12.2, 40, ACCEL)
        self.assertEqual((first["opponent"], alias["opponent"]), ("Paz", "Mar"))
        self.assertEqual(first["room"], alias["room"])
        self.assertNotEqual(first["seat"], alias["seat"])
        self.assertRaises(Reject, grid.sync, "b", d, 12.3, 41, ACCEL)
        # Both cars must reach the 100 m board before a result is rated.
        for i in range(1, 66):
            at = 15.9 + i * .48
            pedals = ACCEL if i <= 16 else (0, 1) + (0,)*8
            grid.sync("a", a, at, 50+i, pedals)
            status = grid.sync("d", d, at, 50+i, pedals)
            self.assertEqual(bool(status["eligible"]), at >= 46.1)
        grid.sync("d", d, 48.)
        final = grid.sync("a", a, 48.1, 150, ACCEL)
        self.assertGreater(final["change"], 16)
        self.assertEqual(final["skill"], 1200 + final["change"])
        grid.refresh(120.)
        self.assertFalse(grid.redirects)

    def test_pre_verification_archive(self):
        # Legacy runs had client-selected poses. They stay on disk, but a
        # faster old time must neither block a verified lap nor be retrievable.
        archive = self.path.with_name("legacy.sqlite3")
        db = sqlite3.connect(archive)
        db.executescript("""
            CREATE TABLE laps(
                id INTEGER PRIMARY KEY AUTOINCREMENT, driver TEXT, circuit INTEGER, car INTEGER,
                weather INTEGER, assists INTEGER, seconds REAL, week INTEGER, recording BLOB);
            INSERT INTO laps VALUES (7,'old',0,0,0,0,10,1,X'42');
        """)
        db.close()
        table = Standings(archive)
        key = (0, 0, 0, 0)
        try:
            self.assertIsNone(table.ghost(7))
            self.assertEqual(table.board("old", key, False, 0)["total"], 0)
            self.assertTrue(table.publish(key, "old", "Mar", b"new", 81))
            self.assertEqual(table.board("old", key, False, 0)["items"][0]["seconds"], 81)
            self.assertEqual(table.db.execute("SELECT recording FROM laps WHERE id=7").fetchone(), (b"B",))
        finally:
            table.db.close()

    def test_week_and_pagination(self):
        db = Standings(":memory:")
        key = (0, 0, 0, 0)
        with patch("standings.week", return_value=42):
            for i in range(27):
                db.publish(key, str(i), "Mar", b"ok", 80 + i)
            top = db.board("25", key, False, 20)
            self.assertEqual((len(top["items"]), top["rank"]), (7, 26))
        with patch("standings.week", return_value=43):
            self.assertEqual(db.board("25", key, True, 0)["total"], 0)
            db.publish(key, "26", "Rio", b"new", 120)
            self.assertEqual(db.board("26", key, False, 0)["rank"], 27)
            self.assertEqual(db.board("26", key, True, 0)["rank"], 1)
            db.publish(key, "26", "Rio", b"fast", 77)
            self.assertEqual(db.board("26", key, False, 0)["rank"], 1)
        db.db.close()


if __name__ == "__main__":
    args = argparse.ArgumentParser()
    args.add_argument("library", type=Path)
    args.add_argument("exchange", type=Path)
    args.add_argument("--client", type=Path)
    args.add_argument("--game", type=Path)
    args.add_argument("--finish", action="store_true", help="Run a real-time ranked race")
    args.add_argument("--jitter", action="store_true", help="Add variable network delays during --finish")
    args.add_argument("--reconnect", action="store_true", help="Drop each join and first racing reply once during --jitter")
    args.add_argument("--pairs", type=int, choices=range(1, 9), default=1,
                      help="Concurrent ranked duels on one host during --finish")
    options = args.parse_args()
    if options.reconnect and not options.jitter:
        args.error("--reconnect requires --jitter")
    if options.pairs > 1 and not options.finish:
        args.error("--pairs requires --finish")
    if options.jitter and not options.finish:
        args.error("--jitter requires --finish")
    if options.finish and not options.client:
        args.error("--finish requires --client")
    engine = Engine(options.library, ROOT / "assets")
    client = options.client
    with tempfile.TemporaryDirectory() as folder:
        file = Path(folder) / "fixture.ghost"
        subprocess.run([str(options.exchange), str(ROOT / "assets"), str(file)], check=True)
        canonical = file.read_bytes()
        fixture = Path(str(file) + ".inputs").read_bytes()
    unittest.main(argv=[__file__], verbosity=2)
