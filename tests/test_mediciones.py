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
from fps import measure, distribution, display_summary
from escalas import TRIAL, audit, quality, trial_check
from medir import (CLASSIFICATION, CPU_PACED, CURRENT, ENDURANCE, PAVED, SERIAL, TIMELINE, PACED, SCHEDULED, SWEPT, GRANDSTANDS, MIRRORS, PASSES, PICKUP, TOURING, WET_PASSES, WHEEL_STATE, export_sheet,
                   race_report, read, steering_return, stint_report, timing_sheet, verify_matching, verify_race, verify_trial, wheel_report)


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

    def test_weather_damage_and_intervention_audit(self):
        csv_path = self.root / "arco.csv"
        row = dict.fromkeys(TOURING, 0)
        row.update(self.front[0])
        row.update(car=3, weather=1, aids=11, interventions=8, battery_fraction=.82, power_kw=-76,
                   world_draws=3, mirror_batches=0, inset_batches=0, damage_fl=.75)

        def write(**changes):
            with csv_path.open("w", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=TOURING)
                writer.writeheader()
                writer.writerow(dict(row, **changes))
        write()
        reference = list(read(csv_path))
        self.assertEqual(reference[0]["power_kw"], -76)
        write(damage_rr=.2)
        with self.assertRaisesRegex(ValueError, "damage_rr"):
            verify_matching(reference, csv_path)
        for key, value in (("car", 0), ("weather", 3), ("aids", 1), ("interventions", 1),
                           ("interventions", 4), ("battery_fraction", 1.01), ("damage_drive", -.01),
                           ("sideslip_rad", 2), ("retired", 1), ("damage_rr", 1.2)):
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                write(**{key: value})
                list(read(csv_path))

    def write_vehicle_sample(self, fields, **changes):
        path = self.root / "wheels.csv"
        row = dict.fromkeys(CURRENT, 0)
        row.update(self.front[0])
        row.update(car=2, world_draws=3, mirror_batches=0, inset_batches=0, gpu_hz=1000000,
                   tire_fl_c=42, tire_fr_c=48, tire_rl_c=63, tire_rr_c=72,
                   brake_fl_c=364, brake_fr_c=321, brake_rl_c=179, brake_rr_c=165,
                   deflation_rl=.375, pickup_rl=.125, damage_rl=.8, peak_delta_v_m_s=9.25)
        row.update(dict.fromkeys(WET_PASSES, .25))
        row.update(changes)
        with path.open("w", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=fields)
            writer.writeheader()
            writer.writerow({k: row[k] for k in fields})
        return path

    def test_wheel_report_and_gpu_profile(self):
        rows = list(read(self.write_vehicle_sample(CURRENT)))
        profiled = self.write_vehicle_sample(CURRENT + ["gpu_hz"] + WET_PASSES)
        self.assertEqual(next(read(profiled))["wet_ms"], .25)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            verify_matching(rows, profiled)
            wheel_report(rows + [dict(rows[0], tire_rl_c=95, brake_rl_c=651, peak_delta_v_m_s=12.5)])
        self.assertIn("12.50 m/s", output.getvalue())
        rear = next(line for line in output.getvalue().splitlines() if line.strip().startswith("RL"))
        self.assertEqual(rear.split(), ["RL", "63.0–95.0", "179.0–651.0", "37.5%", "12.5%"])
        for key in WHEEL_STATE + PICKUP:
            changed = self.write_vehicle_sample(CURRENT, **{key: rows[0][key]+.01})
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, f"{key}, envío 1"):
                verify_matching(rows, changed)

    def test_wheel_ranges_and_older_headers(self):
        current = list(read(self.write_vehicle_sample(CURRENT)))
        for fields in (GRANDSTANDS, GRANDSTANDS + ["gpu_hz"] + PASSES,
                       TOURING, TOURING + ["gpu_hz"] + PASSES, TOURING + ["gpu_hz"] + WET_PASSES):
            with self.subTest(columns=len(fields)):
                path = self.write_vehicle_sample(fields)
                old = list(read(path))
                self.assertNotIn("peak_delta_v_m_s", old[0])
                with contextlib.redirect_stdout(io.StringIO()):
                    verify_matching(old, path)
                with self.assertRaisesRegex(ValueError, "térmicos"):
                    verify_matching(current, path)
        for key, value in (("tire_fl_c", -1), ("tire_rr_c", 300.1), ("brake_fr_c", 1501),
                           ("brake_rl_c", -1), ("deflation_fl", 1.01), ("deflation_rr", -.01),
                           ("tire_rl_c", float("nan")), ("peak_delta_v_m_s", -.01)):
            path = self.write_vehicle_sample(CURRENT, **{key: value})
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, key):
                list(read(path))
        self.assertNotIn("mirror_views", list(read(self.write_vehicle_sample(MIRRORS[:-1])))[0])
        with self.assertRaisesRegex(ValueError, "cabecera"):
            list(read(self.write_vehicle_sample(CURRENT[:-2])))

    def test_stint_and_climate(self):
        sample = dict(fuel_l=18, litres_hour=135, wear_fl=.28, kpa_rl=237, clutch=.7,
                      grime=.15, dynamic_weather=1, water_film=.32, cloud_cover=.82, rain=.9,
                      mu_fl=1.33, mu_rr=.81, swept_fl=.52, compound=4, range_m=21400, energy_per_lap=3.4, incidents=2)
        data = list(read(self.write_vehicle_sample(CURRENT, **sample)))
        self.assertTrue(all(key in data[0] for key in ENDURANCE))
        for key, value in sample.items():
            self.assertEqual(data[0][key], value)
        older = self.write_vehicle_sample(PAVED)
        self.assertFalse("fuel_l" in next(read(older)))
        with self.assertRaisesRegex(ValueError, "resistencia"):
            verify_matching(data, older)
        for key, value in dict(fuel_l=49, litres_hour=-1, kpa_fr=-4, kpa_rr=777, wear_rr=1.1,
                               clutch=-.1, yellow=2, local_yellow=1, pit_remaining_s=1,
                               pit_stops=.5, sporting_penalty_s=3, qualifying_s=-1, race_grid=7,
                               water_film=2, cloud_cover=-1, dynamic_weather=-1, tumbling=3, mu_fl=6, mu_fr=-1, swept_fr=1.1, swept_rl=-.01,
                               range_m=-2, incidents=.5, compound=5, pit_compound=5, depleted=-1).items():
            with self.subTest(key=key), self.assertRaises(ValueError):
                list(read(self.write_vehicle_sample(CURRENT, **{key: value})))
        old_strategy = self.write_vehicle_sample(CURRENT[:-len(SWEPT)])
        self.assertNotIn("swept_fl", next(read(old_strategy)))
        with self.assertRaisesRegex(ValueError, "agua desplazada"):
            verify_matching(data, old_strategy)
        with self.assertRaisesRegex(ValueError, "swept_fl"):
            verify_matching(data, self.write_vehicle_sample(CURRENT, **dict(sample, swept_fl=.31)))
        with self.assertRaisesRegex(ValueError, "kpa_rl"):
            verify_matching(data, self.write_vehicle_sample(CURRENT, **dict(sample, kpa_rl=219)))

    def test_budget_streaks(self):
        run = distribution([12, 18, 10, 17, 19, 16, 11])
        self.assertEqual(run["consecutive_over_budget"], 2)
        self.assertEqual(run["above_budget"], 3)
        self.assertEqual(run["p999_ms"], 19)
        with self.assertRaises(ValueError):
            distribution([10, float("nan"), 11])

    def test_queued_deadline(self):
        base = dict(wake_ms=.1, ready_ms=10, target_time_s=0, presented_time_s=-1)
        trace = next(read(self.write_vehicle_sample(SCHEDULED, **base)))
        breakdown = dict(prepare_ms=.08, record_ms=.09, commit_ms=.03, thread_ms=.19,
                         encode_cpu_ms=.2, queued_ms=.24)
        scheduled = next(read(self.write_vehicle_sample(PACED, **base, **breakdown)))
        self.assertEqual(scheduled["queued_ms"], .24)
        timed = next(read(self.write_vehicle_sample(CPU_PACED, **base, **breakdown,
                                                    physics_thread_ms=.04, compound=4, pit_compound=4)))
        self.assertEqual(timed["physics_thread_ms"], .04)
        with self.assertRaisesRegex(ValueError, "CPU"):
            list(read(self.write_vehicle_sample(CPU_PACED, **base, **breakdown, physics_thread_ms=-1)))
        trace.update(race_phase=2, retired=0, paused=0, gpu_ms=5, output_w=1920, output_h=1080,
                     internal_w=1920, internal_h=1080)
        rows = [dict(trace, frame=i+1) for i in range(6)]
        self.assertTrue(measure(rows, 1, 5, False, True)["passes"])
        rows[-1]["ready_ms"] = 34
        result = measure(rows, 1, 5, False, True)
        self.assertFalse(result["passes"])
        self.assertEqual(result["late_two_frames"], 1)
        self.assertEqual(result["slow_frames"][0]["frame"], 6)
        with self.assertRaises(ValueError):
            measure(rows, 1, 5, False)
        for change in (dict(ready_ms=0), dict(wake_ms=11), dict(target_time_s=1), dict(presented_time_s=1)):
            with self.assertRaisesRegex(ValueError, "ready_ms"):
                list(read(self.write_vehicle_sample(SCHEDULED, **dict(base, **change))))

    def test_frame_budget(self):
        data = next(read(self.write_vehicle_sample(SERIAL, serial_ms=8., target_time_s=0, presented_time_s=-1)))
        self.assertEqual(data["serial_ms"], 8.)
        for changes in (dict(serial_ms=0), dict(serial_ms=5, target_time_s=1),
                        dict(serial_ms=5, presented_time_s=0)):
            with self.subTest(changes=changes), self.assertRaisesRegex(ValueError, "serial_ms"):
                list(read(self.write_vehicle_sample(SERIAL, **changes)))
        base = dict(gpu_ms=6, thermal="NOMINAL", footprint_mib=302, output_w=1920, output_h=1080,
                    internal_w=1920, internal_h=1080, race_phase=2, paused=0, retired=0)
        rows = [dict(base, serial_ms=t, target_time_s=0, presented_time_s=-1) for t in (31, 7, 9, 14)]
        report = measure(rows, 1, 3, False)
        self.assertNotIn("display_fps", report)
        self.assertTrue(report["passes"])
        rows[-1]["serial_ms"] = 16.67
        self.assertFalse(measure(rows, 1, 3, False)["passes"])
        timeline = dict(queued_ms=.14, notify_ms=.26, resume_ms=.018, prepare_ms=.08, record_ms=.09,
                        commit_ms=.03, thread_ms=.19, encode_cpu_ms=.2)
        trace = next(read(self.write_vehicle_sample(TIMELINE, serial_ms=8., target_time_s=0,
                                                   presented_time_s=-1, **timeline)))
        for key, value in timeline.items():
            self.assertEqual(trace[key], value)
        for i, row in enumerate(rows):
            row.update(timeline, frame=i+1, station_m=64, simulation_s=.123, physics_ms=.04)
        rows[-1]["notify_ms"] = 9.21
        report = measure(rows, 1, 3, False)
        self.assertEqual(report["worst_frame"]["frame"], 4)
        self.assertEqual(report["slow_frames"], [report["worst_frame"]])
        self.assertEqual(report["peak_delay"]["notify_ms"], 9.21)
        with self.assertRaises(ValueError):
            measure(rows, 1, 3, True)
        screen = [dict(base, target_time_s=1+i*.01, presented_time_s=1.02+i*.01) for i in range(5)]
        self.assertAlmostEqual(measure(screen, 1, 4, True)["display_fps"], 100.)
        rolling = [dict(base, target_time_s=1+i*.01, presented_time_s=1.02+i*.01)
                   for i in range(102)]
        for row in rolling:
            row["callback_time_s"] = row["target_time_s"]-.01
        result = measure(rolling, 1, 101, True)
        self.assertAlmostEqual(result["slowest_60_intervals_fps"], 100.)
        self.assertAlmostEqual(result["callback_to_present"]["mean_ms"], 30.)
        self.assertTrue(result["passes"])
        rolling[20]["presented_time_s"] = 0
        rolling[22]["internal_w"] = rolling[23]["internal_w"] = 960
        sample = measure(rolling, 1, 101, True)
        self.assertAlmostEqual(sample["slowest_60_intervals_fps"], 60/.61)
        self.assertEqual(sample["resolution_changes"], 2)
        self.assertEqual(sample["resolutions"]["960x1080"], 2)
        self.assertFalse(sample["passes"])
        summary = display_summary(dict(adaptive=True, system="Mac", frames=101, warmup=1,
                                       scenes={"front": sample}))
        self.assertIn("front.svg  ·  Fuera de plazo", summary)
        self.assertIn("100 visibles · 1 descartados", summary)
        self.assertIn("máximo terminó en el envío 22", summary)
        self.assertIn("960x1080 (2)", summary)
        self.assertIn("98,36 FPS", summary)
        screen[3]["presented_time_s"] = 0
        report = measure(screen, 1, 4, True)
        self.assertFalse(report["passes"])
        self.assertEqual(report["dropped"], 1)
        self.assertEqual(report["dropped_frames"], [4])
        self.assertEqual(report["slow_frames"][0]["frame"], 5)
        self.assertAlmostEqual(report["slow_frames"][0]["display_interval_ms"], 20)
        self.assertEqual(report["intervals"]["above_budget"], 1)
        for row in screen:
            row["presented_time_s"] = 0
        with self.assertRaisesRegex(ValueError, "sin presentaciones"):
            measure(screen, 1, 4, True)

    def test_tread_pickup(self):
        rows = list(read(self.write_vehicle_sample(CURRENT)))
        for fields in (CLASSIFICATION, CLASSIFICATION + ["gpu_hz"] + WET_PASSES):
            path = self.write_vehicle_sample(fields)
            old = list(read(path))
            self.assertNotIn("pickup_fl", old[0])
            with contextlib.redirect_stdout(io.StringIO()) as output:
                wheel_report(old)
            self.assertNotIn("Residuos", output.getvalue())
            with self.assertRaisesRegex(ValueError, "residuos"):
                verify_matching(rows, path)
        for key in PICKUP:
            for value in (-.01, 1.01, float("nan")):
                with self.subTest(key=key, value=value), self.assertRaisesRegex(ValueError, key):
                    list(read(self.write_vehicle_sample(CURRENT, **{key: value})))

    def test_independent_mirror_views(self):
        for mirrors in (1, 2, 3):
            path = self.write_vehicle_sample(CURRENT, camera=1, mirror_views=mirrors,
                                             world_draws=3*(1+mirrors), mirror_batches=mirrors)
            self.assertEqual(list(read(path))[0]["mirror_views"], mirrors)
        for count, camera in ((4, 1), (0, 1), (2, 0), (1.5, 1)):
            with self.subTest(count=count), self.assertRaisesRegex(ValueError, "mirror_views"):
                list(read(self.write_vehicle_sample(CURRENT, camera=camera, mirror_views=count, mirror_batches=2)))

    def test_race_classification(self):
        self.assertNotIn("race_crossing_s", list(read(self.write_vehicle_sample(MIRRORS)))[0])
        base = dict(trial_phase=0, race_phase=2, race_position=4, race_laps=1, lap=1,
                    sector=0, elapsed_s=32, track_cuts=2, penalty_s=2.1, rivals_main=1, rival_triangles=100,
                    ghost_active=0, ghost_mirror=0, ghost_draw=0, paused=0, wrong_way=0)
        def sample(**changes):
            return list(read(self.write_vehicle_sample(CURRENT, **(base | changes))))[0]

        reflected = sample(rivals_main=0, rivals_reflected=2, weather=2)
        self.assertEqual(reflected["rival_triangles"], 100)
        with self.assertRaisesRegex(ValueError, "tráfico"):
            sample(rivals_main=0, rivals_reflected=2, rival_triangles=0)
        with self.assertRaisesRegex(ValueError, "tráfico"):
            sample(rivals_main=0, rivals_reflected=0)
        grid = sample(race_phase=1, elapsed_s=-1, track_cuts=0, penalty_s=0)
        mid = sample()
        pending = sample(race_crossing_s=205, elapsed_s=206.1, classification_pending=1)
        finish = sample(race_phase=3, race_crossing_s=205, elapsed_s=207.1, best_s=0, last_s=207.1,
                        race_position=5)
        self.assertEqual(verify_race([grid, mid, pending, finish]), [mid])
        with self.assertRaisesRegex(ValueError, "incoherente"):
            verify_race([grid, mid, pending, dict(finish, race_crossing_s=205.1)])
        for invalid in (dict(track_cuts=2.5), dict(track_cuts=0), dict(penalty_s=1.9),
                        dict(penalty_s=2.04), dict(classification_pending=1), dict(race_phase=3),
                        dict(race_crossing_s=31), dict(race_phase=3, race_crossing_s=31),
                        dict(race_crossing_s=31, classification_pending=1, elapsed_s=35)):
            with self.subTest(changes=invalid), self.assertRaises(ValueError):
                sample(**invalid)

    def test_classified_report(self):
        base = dict(circuit=2, car=2, race_laps=3, lap=1, difficulty=1, mixed_grid=1,
                    full_grid=0, race_position=4, paused=False, wrong_way=False, rivals_main=2,
                    rival_triangles=3000, race_crossing_s=0, track_cuts=0, penalty_s=0)
        rows = [dict(base, race_phase=1, elapsed_s=-2),
                dict(base, race_phase=2, elapsed_s=0),
                dict(base, race_phase=2, elapsed_s=202, lap=2),
                dict(base, race_phase=2, elapsed_s=400, lap=3, race_position=2),
                dict(base, race_phase=3, elapsed_s=591, lap=3, race_position=3, track_cuts=1,
                     race_crossing_s=590, penalty_s=1, classification_pending=0, rival_triangles=0,
                     best_s=198, last_s=191)]
        active = verify_race(rows)
        with contextlib.redirect_stdout(io.StringIO()) as stream:
            race_report(active, rows[-1])
        report = stream.getvalue()
        self.assertIn("P3/6", report)
        self.assertIn("tiempo oficial 591.000 s", report)
        self.assertIn("3000 triángulos", report)
        with contextlib.redirect_stdout(io.StringIO()) as stream:
            race_report(active, dict(rows[-1], race_grid=5, qualifying_s=187.95, pit_stops=1,
                                     penalty_s=4.5, sporting_penalty_s=3.5))
        self.assertIn("Salida P5 · clasificación 187.950 s · paradas 1", stream.getvalue())
        self.assertIn("Atajos 1 (+1.0 s) · sanción deportiva +3.5 s", stream.getvalue())
        self.assertIn("tiempo oficial 594.500 s", stream.getvalue())
        for changes in (dict(best_s=460), dict(last_s=0), dict(last_s=593),
                        dict(retired=1, race_crossing_s=0), dict(best_s=-1)):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                verify_race(rows[:-1] + [dict(rows[-1], **changes)])

    def test_stint_report(self):
        base = dict(lap=1, car=1, fuel_l=4.22, battery_fraction=.43, water_film=.45,
                    compound=2, wear_fl=.12, wear_fr=.13, wear_rl=.05, wear_rr=.08,
                    last_s=0., pit_service=0, local_yellow=0)
        active = [base, dict(base, wear_fr=.24, pit_service=1),
                  dict(base, lap=2, last_s=56.15, compound=3, fuel_l=36., local_yellow=1),
                  dict(base, lap=2, last_s=57.15, compound=3, fuel_l=35.87)]
        with contextlib.redirect_stdout(io.StringIO()) as stream:
            stint_report(active, dict(last_s=61.95))
            stint_report([dict(base, car=3), dict(base, car=3, compound=4)], dict(last_s=66.))
        lines = stream.getvalue().splitlines()
        self.assertIn("V1 · 57.150 s · Blando · desgaste 24.0% · agua 45.0% · 4.22 l · boxes", lines[1])
        self.assertIn("V2 · 61.950 s · Lluvia", lines[2])
        self.assertIn("35.87 l · amarilla local", lines[2])
        self.assertIn("Blando → Turismo", lines[-1])
        self.assertIn("43.0%", lines[-1])
        self.assertNotIn("4.22 l", lines[-1])

    def test_race_phases(self):
        base = dict(circuit=2, car=2, race_laps=1, lap=1, difficulty=1, mixed_grid=1,
                    full_grid=0, race_position=4, paused=False, wrong_way=False, rivals_main=2)
        rows = [dict(base, race_phase=1, elapsed_s=-2),
                dict(base, race_phase=2, elapsed_s=0),
                dict(base, race_phase=2, elapsed_s=94, race_position=3),
                dict(base, race_phase=3, elapsed_s=205, best_s=205, last_s=205, race_position=2)]
        rows.append(dict(rows[-1]))
        self.assertEqual(verify_race(rows), rows[1:3])
        impacts = [dict(r, peak_delta_v_m_s=3 if i else 0) for i, r in enumerate(rows)]
        self.assertEqual(verify_race(impacts), impacts[1:3])
        impacts[2]["peak_delta_v_m_s"] = 1
        with self.assertRaisesRegex(ValueError, "impacto"):
            verify_race(impacts)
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
        paced = [dict(r, ready_ms=17 if i == 1 else 8.4, wake_ms=.1) for i, r in enumerate(self.front)]
        scheduled = labels(paced)
        self.assertIn(f"1 de {len(paced)} fuera de plazo", scheduled)
        self.assertIn(f'Envío {int(paced[1]["frame"])} · 17,000 ms', scheduled)
        self.assertIn("Sin medición de FPS de pantalla", scheduled)
        self.assertNotIn("FPS presentados", scheduled)
        with self.assertRaisesRegex(ValueError, "mezcla"):
            plot(path, paced + self.front)
        panel = list(itertools.islice(read(self.log("panel-auto")), 64))
        self.assertIn("FPS presentados", labels(panel))
        # A gap that started in warmup must not affect the measured range.
        trimmed = [dict(r, frame=i+1, presented_time_s=3+i*.01,
                        display_interval_ms=90 if not i else 10) for i, r in enumerate(panel[:5])]
        self.assertIn("100,00 FPS presentados", labels(trimmed))
        trimmed[1]["presented_time_s"] = 0
        trimmed[2]["display_interval_ms"] = 20
        self.assertIn("Envío 3 · 20,000 ms", labels(trimmed))
        self.assertIn("1 sin presentar", labels(trimmed))
        with self.assertRaisesRegex(ValueError, "mezcla"):
            plot(path, self.front + panel)
        with self.assertRaisesRegex(ValueError, "faltan intervalos"):
            plot(path, [dict(r, display_interval_ms=0) for r in panel])
        with self.assertRaisesRegex(ValueError, "sin ventana"):
            verify_matching(panel, self.source)

    def test_graph_conditions(self):
        path = self.root / "conditions.svg"
        def render(rows):
            plot(path, rows)
            return xml.parse(path).getroot()

        for track, name in enumerate(("BAHÍA CLARA", "MOUNT PANORAMA", "SPA-FRANCORCHAMPS")):
            root = render([dict(r, circuit=track) for r in self.front])
            self.assertIn(name, root[0].text)
        legacy = [{k: v for k, v in r.items() if k != "circuit"} for r in self.front]
        self.assertIn("BAHÍA CLARA", render(legacy)[0].text)
        with self.assertRaisesRegex(ValueError, "circuito"):
            render([dict(self.front[0], circuit=0), dict(self.front[1], circuit=2)])

        sample = next(read(self.write_vehicle_sample(CURRENT, car=3, weather=2, circuit=2,
                                                     length_m=7004, aids=15)))
        rows = [dict(sample, frame=i, power_kw=power, interventions=active, sideslip_rad=slip)
                for i, (power, active, slip) in enumerate(((250,2,.06),(0,0,0),(-90,12,-.08)), 1)]
        ev = render(rows)
        labels = " ".join(ev.itertext())
        for item in ("Arco E", "Tormenta", "TCS · 1–1", "ESC · 3–3", "ABS · 3–3", "Deriva", "Batería", "kW"):
            self.assertIn(item, labels)
        # Regeneration and left-hand slip must survive as negative samples.
        for header in ("Deriva", "Batería"):
            chart = next(g for g in ev.findall("{*}g/{*}g") if g.get("aria-label", "").startswith(header))
            line = chart.find("{*}polyline")
            ys = [float(pair.split(",")[1]) for pair in line.get("points").split()]
            self.assertEqual(len(ys), 3)
            self.assertLess(ys[0], ys[1])
            self.assertLess(ys[1], ys[2])
        ice = render([dict(r, car=2, power_kw=0, battery_fraction=0, aids=1, interventions=0) for r in rows])
        self.assertNotIn("Batería", " ".join(ice.itertext()))


if __name__ == "__main__":
    unittest.main()
