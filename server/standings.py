"""The server owns the clock, sport rating and identifiers of published laps."""

import sqlite3
import time

SCHEMA = """
PRAGMA journal_mode=WAL;
PRAGMA foreign_keys=ON;
CREATE TABLE IF NOT EXISTS drivers (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    rating INTEGER NOT NULL DEFAULT 75 CHECK(rating BETWEEN 0 AND 100),
    starts INTEGER NOT NULL DEFAULT 0,
    wins INTEGER NOT NULL DEFAULT 0,
    skill INTEGER NOT NULL DEFAULT 1200 CHECK(skill BETWEEN 100 AND 4000),
    rated INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS laps (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    driver TEXT NOT NULL REFERENCES drivers(id),
    circuit INTEGER NOT NULL, car INTEGER NOT NULL,
    weather INTEGER NOT NULL, assists INTEGER NOT NULL,
    seconds REAL NOT NULL, week INTEGER NOT NULL,
    recording BLOB NOT NULL,
    generation INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS times ON laps(circuit,car,weather,assists,week,seconds);
CREATE TABLE IF NOT EXISTS outcomes (
    game TEXT PRIMARY KEY,
    first TEXT NOT NULL REFERENCES drivers(id),
    second TEXT NOT NULL REFERENCES drivers(id),
    winner INTEGER NOT NULL,
    ended INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS points (
    game TEXT PRIMARY KEY REFERENCES outcomes(game),
    initial_first INTEGER NOT NULL, initial_second INTEGER NOT NULL, change INTEGER NOT NULL
);
"""
# Generation zero accepted client-supplied trajectories in an earlier build.
# Preserve them on disk, but keep them out of verified boards and downloads.
GENERATION = 1  # Must match sim/RunInputs.hpp
CATEGORY = f"generation={GENERATION} AND circuit=? AND car=? AND weather=? AND assists=?"


def week():
    # Same Monday 00:00 UTC turnover as sim/Campaign.hpp.
    return (int(time.time()) + 3 * 86400) // (7 * 86400)


class Standings:
    """All calls are serialized by the coordinator, including HTTP readers."""

    def __init__(self, path):
        self.db = sqlite3.connect(path, check_same_thread=False)
        self.db.executescript(SCHEMA)
        if "generation" not in {row[1] for row in self.db.execute("PRAGMA table_info(laps)")}:
            self.db.execute("ALTER TABLE laps ADD COLUMN generation INTEGER NOT NULL DEFAULT 0")
        fields = {row[1] for row in self.db.execute("PRAGMA table_info(drivers)")}
        if "skill" not in fields:
            self.db.execute("ALTER TABLE drivers ADD COLUMN skill INTEGER NOT NULL DEFAULT 1200")
        if "rated" not in fields:
            self.db.execute("ALTER TABLE drivers ADD COLUMN rated INTEGER NOT NULL DEFAULT 0")
        self.db.execute("CREATE INDEX IF NOT EXISTS rankings ON drivers(skill) WHERE rated>0")
        self.trim()

    def trim(self):
        # Only a personal best and its fastest submission this week are needed.
        current = week()
        with self.db:
            self.db.execute("""
                DELETE FROM laps WHERE generation=? AND week != ? AND id NOT IN (
                    SELECT FIRST_VALUE(id) OVER (
                        PARTITION BY driver,circuit,car,weather,assists ORDER BY seconds,id)
                    FROM laps WHERE generation=?)
            """, (GENERATION, current, GENERATION))
        self.trimmed = current

    def register(self, driver, name):
        with self.db:
            self.db.execute("""
                INSERT INTO drivers(id,name) VALUES(?,?)
                ON CONFLICT(id) DO UPDATE SET name=excluded.name
            """, (driver, name))

    def stats(self, driver):
        row = self.db.execute("SELECT rating,starts,wins,skill,rated FROM drivers WHERE id=?", (driver,)).fetchone()
        return dict(zip(("rating", "starts", "wins", "skill", "rated"), row or (75, 0, 0, 1200, 0)))

    def score(self, game, drivers, winner, points, ranked=False):
        # Behaviour and competitive strength are independent. A decisive
        # ranked duel transfers Elo points. Early withdrawals still affect
        # sporting reputation. Retrying a result cannot pay or debit twice.
        with self.db:
            added = self.db.execute("INSERT OR IGNORE INTO outcomes VALUES(?,?,?,?,?)",
                                    (game, *drivers, winner, int(time.time())))
            if not added.rowcount:
                row = self.db.execute("SELECT change FROM points WHERE game=?", (game,)).fetchone()
                return row[0] if row else 0
            delta = 0
            ranked = bool(ranked and winner in (0, 1))
            if ranked:
                a, b = [self.stats(driver)["skill"] for driver in drivers]
                expected = 1 / (1 + 10 ** ((b - a) / 400))
                delta = round(32 * (int(winner == 0) - expected))
                delta = max(100 - a, b - 4000, min(4000 - a, b - 100, delta))
                self.db.execute("INSERT INTO points VALUES(?,?,?,?)", (game, a, b, delta))
            for i, driver in enumerate(drivers):
                self.db.execute("""
                    UPDATE drivers SET rating=MAX(0,MIN(100,rating+?)), starts=starts+1,
                        wins=wins+?, skill=skill+?, rated=rated+? WHERE id=?
                """, (points[i], int(i == winner), -delta if i else delta, int(ranked), driver))
            return delta

    def publish(self, key, driver, name, data, seconds):
        current = week()
        if current != self.trimmed:
            self.trim()
        self.register(driver, name)
        with self.db:
            previous = self.db.execute(
                "SELECT id,seconds,week FROM laps WHERE " + CATEGORY + " AND driver=?",
                (*key, driver)).fetchall()
            if any(w == current and t <= seconds for _, t, w in previous):
                return False
            for row, t, w in previous:
                if t > seconds or w == current:
                    self.db.execute("DELETE FROM laps WHERE id=?", (row,))
            self.db.execute("""
                INSERT INTO laps(driver,circuit,car,weather,assists,seconds,week,recording,generation)
                VALUES(?,?,?,?,?,?,?,?,?)
            """, (driver, *key, seconds, current, data, GENERATION))
            # An equal time submitted in a later week keeps the newer ghost.
            self.db.execute("DELETE FROM laps WHERE " + CATEGORY +
                            " AND driver=? AND seconds=? AND week!=?", (*key, driver, seconds, current))
        return True

    def board(self, driver, key, weekly, offset, league_offset=0):
        args = (*key, week()) if weekly else key
        query = """
            WITH pb AS (
                SELECT id,driver,seconds,ROW_NUMBER() OVER (
                    PARTITION BY driver ORDER BY seconds,id) AS recording
                FROM laps WHERE """ + CATEGORY + (" AND week=?" if weekly else "") + """
            ), ranks AS (
                SELECT id,driver,seconds,ROW_NUMBER() OVER (ORDER BY seconds,id) AS place
                FROM pb WHERE recording=1
            )
        """
        size, place = self.db.execute(query + """
            SELECT COUNT(*),MAX(CASE WHEN driver=? THEN place ELSE 0 END) FROM ranks
        """, (*args, driver)).fetchone()
        start = min(offset, (max(1, size) - 1) // 20 * 20)
        rows = self.db.execute(query + """
            SELECT r.id,d.name,r.seconds,r.place,d.rating FROM ranks r
            JOIN drivers d ON d.id=r.driver ORDER BY r.place LIMIT 20 OFFSET ?
        """, (*args, start))
        stats = self.stats(driver)
        skill_rank, competitors = self.db.execute("""
            SELECT 1+COUNT(CASE WHEN skill>? THEN 1 END), COUNT(*) FROM drivers WHERE rated>0
        """, (stats["skill"],)).fetchone()
        league_start = min(league_offset, (max(competitors, 1) - 1) // 20 * 20)
        # Equal Elo means equal rank. The remaining columns provide
        # deterministic pagination without revealing any account key.
        ranked = self.db.execute("""
            SELECT RANK() OVER (ORDER BY skill DESC), name, skill, rating, wins, starts, rated, id=?
            FROM drivers WHERE rated>0
            ORDER BY skill DESC, rating DESC, rated DESC, id LIMIT 20 OFFSET ?
        """, (driver, league_start))
        league = [dict(place=p, name=n, skill=s, rating=r, wins=w, starts=t, rated=c, mine=own)
                  for p, n, s, r, w, t, c, own in ranked]
        return dict(stats, skill_rank=skill_rank if stats["rated"] else 0, competitors=competitors,
                    league_offset=league_start, league=league,
                    rank=place or 0, total=size, offset=start, items=[
            dict(id=i, name=name, seconds=t, place=p, rating=r) for i, name, t, p, r in rows])

    def ghost(self, row):
        found = self.db.execute("SELECT recording FROM laps WHERE id=? AND generation=?",
                                (row, GENERATION)).fetchone()
        return found[0] if found else None
