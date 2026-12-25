"""Check real measurement excerpts and malformed reports."""
import contextlib
import csv
import gzip
import io
import itertools
from pathlib import Path
import sys
import tempfile
import unittest
import xml.etree.ElementTree as xml


project = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(project / "tools"))
from grafico import plot
from escalas import TRIAL, audit, quality, trial_check
from medir import export_sheet, read, steering_return, timing_sheet, verify_matching, verify_race, verify_trial


class Reports(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.source = self.root / "referencia.csv.gz"
        with gzip.open(self.log("nativo-paquete"), "rb") as file, gzip.open(self.source, "wb") as dest:
            dest.writelines(itertools.islice(file, 65))  # header and 64 frames
        self.front = list(read(self.source))
        self.cabin = list(itertools.islice(read(self.log("nativo-cabina")), 64))

    def log(self, name):
        return project / "tests" / "fixtures" / "panorama" / (name + ".csv.gz")

    def test_same_simulation(self):
        self.assertEqual(len(self.front), 64)
        self.assertNotEqual(self.front[0]["camera"], self.cabin[0]["camera"])
        with contextlib.redirect_stdout(io.StringIO()) as output:
            verify_matching(self.cabin, self.source)
        self.assertIn("54 campos", output.getvalue())

    def test_steering_release(self):
        rows = [dict(frame=i, callback_time_s=i / 60, presented_time_s=(i + 2) / 60,
                     steer_rad=-.1 if 57 <= i <= 73 else 0.) for i in range(1, 161)]
        self.assertAlmostEqual(steering_return(rows), 150.)
        rows[73]["presented_time_s"] = 0
        self.assertAlmostEqual(steering_return(rows), 1000 / 6)
        for frame, angle in ((71, .01), (81, -.01)):
            with self.subTest(frame=frame), self.assertRaises(ValueError):
                altered = [dict(row) for row in rows]
                altered[frame - 1]["steer_rad"] = angle
                steering_return(altered)
        for row in rows[73:84]:
            row["presented_time_s"] = 0
        with self.assertRaises(ValueError):
            steering_return(rows)

    def test_race_phases(self):
        base = dict(circuit=2, car=2, race_laps=1, lap=1, difficulty=1, mixed_grid=1,
                    full_grid=0, race_position=4, paused=False, wrong_way=False, rivals_main=2)
        rows = [dict(base, race_phase=1, elapsed_s=-2),
                dict(base, race_phase=2, elapsed_s=0),
                dict(base, race_phase=2, elapsed_s=94, race_position=3),
                dict(base, race_phase=3, elapsed_s=205, best_s=205, last_s=205, race_position=2)]
        rows.append(dict(rows[-1]))
        self.assertEqual(verify_race(rows), rows[1:3])
        for index, key, value in ((0, "race_phase", 2), (0, "race_position", 5),
                                  (1, "car", 1), (1, "mixed_grid", 0), (1, "difficulty", 0),
                                  (2, "elapsed_s", -1), (2, "paused", True), (2, "wrong_way", True),
                                  (3, "race_position", 3), (4, "best_s", 250)):
            with self.subTest(index=index, field=key):
                altered = [dict(row) for row in rows]
                altered[index][key] = value
                with self.assertRaises(ValueError):
                    verify_race(altered)
        with self.assertRaises(ValueError):
            verify_race(rows[:3])

    def test_personal_ghost(self):
        first = dict(trial_phase=2, ghost_active=True, ghost_draw=1, ghost_mirror=0, lap=1,
                     best_s=120., last_s=0., reference_s=120., ghost_mode=1)
        later = dict(first, lap=2, last_s=124.)
        previous = dict(later, ghost_mode=0, reference_s=124.)
        verify_trial([first, later, previous])
        verify_trial([dict(previous, ghost_draw=0, ghost_mirror=1)])
        for invalid in (dict(first, ghost_mode=0), dict(first, lap=0), dict(first, ghost_draw=0),
                        dict(later, reference_s=124.), dict(later, ghost_mode=2),
                        dict(previous, reference_s=120.), dict(previous, last_s=0.)):
            with self.subTest(frame=invalid), self.assertRaises(ValueError):
                verify_trial([invalid])

    def test_changed_signals(self):
        for channel in ("load_rl_n", "travel_rr_m", "ghost_m", "elapsed_s", "delta_s"):
            with self.subTest(channel=channel):
                altered = [dict(row) for row in self.front]
                altered[9][channel] += .001
                with self.assertRaisesRegex(ValueError, f"{channel}, envío 10"):
                    verify_matching(altered, self.source)

    def test_missing_frames(self):
        with self.assertRaisesRegex(ValueError, "más envíos"):
            verify_matching(self.front[:-1], self.source)
        with self.assertRaisesRegex(ValueError, "antes del envío 65"):
            verify_matching(self.front + self.front[:1], self.source)

    def test_scale_reports(self):
        path = self.log("escalas")
        reference = path.with_name("calidad.csv")
        with contextlib.redirect_stdout(io.StringIO()) as output:
            size = audit(path, True)
            quality(reference, size, True)
        self.assertIn("32 lotes de 720", output.getvalue())
        self.assertIn("MSL", output.getvalue())
        with self.assertRaisesRegex(ValueError, "cabecera"):
            audit(path, False)
        with self.assertRaisesRegex(ValueError, "inesperado"):
            quality(reference, size, False)
        truncated = self.root / "truncado.csv"
        truncated.write_text("\n".join(reference.read_text().splitlines()[:-1]) + "\n")
        with self.assertRaisesRegex(ValueError, "faltan capturas"):
            quality(truncated, size, True)

    def test_scale_events(self):
        with gzip.open(self.log("escalas"), "rt") as source:
            rows = [{k: float(r[k]) for k in TRIAL} for r in itertools.islice(csv.DictReader(source), 720)]
        trial_check(rows)
        for key, value in (("circuit", 0), ("lap", 1), ("ghost_active", 0),
                           ("elapsed_s", 0), ("inset_turn", 16), ("inset_ghost", 2)):
            with self.subTest(key=key), self.assertRaises(ValueError):
                altered = [dict(r) for r in rows]
                altered[45][key] = value
                trial_check(altered)
        with self.assertRaisesRegex(ValueError, "faltan miniaturas"):
            trial_check([dict(r, inset_ghost=0) for r in rows])

    def test_sector_and_corner_sheet(self):
        rows = []
        seen = set()
        with gzip.open(self.log("paquete-salida"), "rt") as source:
            for r in csv.DictReader(source):
                key = (r["lap"], r["sector"], r["turn"])
                if r["lap"] == "0" or key in seen:
                    continue
                seen.add(key)
                rows.append({k: float(r[k]) for k in ("frame", "lap", "sector", "sector1_s", "sector2_s",
                                                       "turn", "turn_s", "turn_delta_s", "elapsed_s", "last_s")})
                if r["lap"] == "3":
                    break
        report = timing_sheet(rows)
        self.assertEqual(report[0], ("Vuelta", 197903, 198917, 1014))
        for i in range(1, 4):
            self.assertEqual(report[0][i], sum(r[i] for r in report[1:4]))
        self.assertEqual(min(report[4:], key=lambda r: r[-1]), ("C11", 3902, 3822, -80))
        self.assertEqual(max(report[4:], key=lambda r: r[-1]), ("C14", 4721, 4868, 147))
        dest = self.root / "parciales.csv"
        export_sheet(dest, (self.source, None), report)
        self.assertEqual(dest.read_bytes(), self.log("paquete-salida").with_name(dest.name).read_bytes())
        with self.assertRaisesRegex(ValueError, "otro archivo"):
            export_sheet(dest, (None, dest), report)
        for key in ("turn_delta_s", "turn_s", "sector1_s", "turn"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                altered = [dict(r) for r in rows]
                next(r for r in altered if r["turn"] == 14 and r["lap"] == 2)[key] += .001
                timing_sheet(altered)

    def test_graph(self):
        path = self.root / "datos.svg"
        def labels(rows):
            plot(path, rows)
            return "".join(xml.parse(path).getroot().itertext())
        offscreen = labels(self.front)
        self.assertIn("Sin medición de FPS de pantalla", offscreen)
        self.assertNotIn("FPS presentados", offscreen)
        panel = list(itertools.islice(read(self.log("panel-auto")), 64))
        self.assertIn("FPS presentados", labels(panel))
        with self.assertRaisesRegex(ValueError, "mezcla"):
            plot(path, self.front + panel)
        with self.assertRaisesRegex(ValueError, "faltan intervalos"):
            plot(path, [dict(r, display_interval_ms=0) for r in panel])
        with self.assertRaisesRegex(ValueError, "sin ventana"):
            verify_matching(panel, self.source)


if __name__ == "__main__":
    unittest.main()
