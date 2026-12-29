"""Check the read-only Spanish debrief using record books written by the game."""
from contextlib import closing
import csv
import json
from pathlib import Path
import sqlite3
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import telemetria as lap

DRIVER = ROOT / "build/compat/exchange_tests"


class TelemetryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        work = tempfile.TemporaryDirectory(prefix="Autódromo · pruebas ")
        cls.addClassCleanup(work.cleanup)
        cls.folder = Path(work.name)
        db = cls.folder / "partida de prueba"
        subprocess.run([DRIVER, ROOT / "assets", "--records", db], check=True)
        cls.path = db / "Autodromo.sqlite3"
        cls.original = cls.path.read_bytes()

    @classmethod
    def tearDownClass(cls):
        if cls.path.read_bytes() != cls.original:
            raise AssertionError("The report must not update the record book")

    def test_all_cars_and_tracks(self):
        with closing(lap.connect(self.path)) as db:
            items = lap.laps(db)
            self.assertEqual(len(items), 4)
            self.assertEqual({item["car"] for item in items}, set(range(4)))
            self.assertEqual({item["circuit"] for item in items}, {0, 1, 2})
            self.assertEqual({item["weather"] for item in items}, {0, 1, 2})
            for item in items:
                names, splits, points = lap.extract(db, item["lap"])
                self.assertEqual(names, lap.labels(item))
                self.assertEqual(splits[0], item["elapsed"])
                self.assertAlmostEqual(splits[0], sum(splits[1:]), places=6)
                self.assertEqual(points[0][0:2], [0, 0])
                self.assertAlmostEqual(points[-1][0], splits[0], places=4)
                self.assertGreater(points[-1][1], 1700)
                self.assertLess(abs(len(points)-splits[0]*120), 2.01)
                self.assertGreater(max(row[2] for row in points), 90)
                self.assertGreater(max(row[3] for row in points), .75)
                # The automated wet laps stay below half pedal. Require a
                # representative braking zone and exact saved pedal samples.
                self.assertGreater(max(row[4] for row in points), .15)
                tape = db.execute("SELECT tape FROM ghosts WHERE lap=?", (item["lap"],)).fetchone()[0]
                self.assertEqual(len(tape), len(points) * 232)
                for i in range(0, len(points), 101):
                    self.assertEqual(points[i][4], struct.unpack_from("<f", tape, 232*i + 56)[0])
                    self.assertEqual(points[i][3], struct.unpack_from("<f", tape, 232*i + 124)[0])
                self.assertEqual(len(points[-1]), len(lap.FIELDS))
                if item["car"] == 3:
                    self.assertEqual({row[5] for row in points}, {1})

    def test_read_only_and_no_implicit_creation(self):
        with closing(lap.connect(self.path)) as db:
            with self.assertRaises(sqlite3.OperationalError):
                db.execute("DELETE FROM selection")
            with self.assertRaises(ValueError):
                lap.extract(db, -1)
        missing = self.folder / "missing.sqlite3"
        with self.assertRaises(sqlite3.OperationalError):
            lap.connect(missing)
        self.assertFalse(missing.exists())

    def test_integrity(self):
        with closing(lap.connect(self.path)) as db:
            row = dict(db.execute("SELECT g.*,l.elapsed,l.s1,l.s2,l.s3,l.corners " + lap.JOIN +
                                  " AND g.car=0").fetchone())
        for change in (dict(assisted=1), dict(tape=row["tape"][:-8]), dict(format=6),
                       dict(tape=b"x"+row["tape"][1:]), dict(s1=0)):
            with self.assertRaises(ValueError):
                lap.decode({**row, **change})
        # Even a consistent checksum must not admit a nonfinite number.
        row["tape"] = struct.pack("<f", float("nan")) + row["tape"][4:]
        row["checksum"] = lap.checksum(row)
        with self.assertRaises(ValueError):
            lap.decode(row)

    def test_private_export(self):
        folder = self.folder / "exportación"
        command = [ROOT / "tools/Telemetria.command", "--database", self.path,
                   "--out", folder, "--lap", "1"]
        subprocess.run(command, check=True)
        page = (folder / "Telemetria.html").read_text(encoding="utf-8")
        self.assertNotIn(str(self.folder), page)
        self.assertNotIn("__LAP_JSON__", page)
        meta = json.loads(page.split('<script type="application/json" id="data">')[1].split('</script>')[0])
        self.assertEqual(set(meta), {"names", "splits", "samples"})
        self.assertEqual(meta["names"], ["Bahía Clara", "Bruma S6", "Tormenta", "Sin ayudas"])
        self.assertIn("default-src 'none'", page)
        with (folder / "vuelta.csv").open() as source:
            text = csv.reader(source)
            self.assertEqual(next(text), list(lap.FIELDS))
            data = list(text)
            self.assertEqual(len(data), len(meta["samples"]))
            for sample, values in zip(meta["samples"], data):
                self.assertEqual(len(sample), len(values))
                self.assertLessEqual(max(abs(x-float(y)) for x, y in zip(sample, values)), .000051)
        self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
        self.assertEqual(page, (folder / "Telemetria.html").read_text(encoding="utf-8"))


if __name__ == "__main__":
    if len(sys.argv)>1 and not sys.argv[1].startswith("-"):
        DRIVER = Path(sys.argv.pop(1)).resolve()
    unittest.main()
