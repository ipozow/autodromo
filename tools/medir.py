#!/usr/bin/env python3
"""Audit Autódromo CSV files using the Python 3 standard library."""
import argparse
import collections
import csv
import gzip
import itertools
import math
import statistics
import sys
from pathlib import Path

if __package__:
    from .grafico import BUDGET_MS, CIRCUITS, displayed_intervals, plot
else:
    from grafico import BUDGET_MS, CIRCUITS, displayed_intervals, plot

LENGTH = 1802.08435
FIELDS = """frame interval_ms encode_cpu_ms physics_ms physics_steps gpu_ms footprint_mib draw_calls
triangles_all triangles_main visible_batches internal_w internal_h output_w output_h metal4fx
thermal presented_time_s display_interval_ms target_time_s slot_wait_ms metal_allocated_mib
simulation_s station_m offset_m kmh rpm steer_rad throttle brake slip gear camera msaa motion_blur
paused longitudinal_g lateral_g slip_ratio_rl slip_ratio_rr""".split()
TIMED = FIELDS + ["callback_time_s"]
RIDE = TIMED + """load_fl_n load_fr_n load_rl_n load_rr_n travel_fl_m travel_fr_m travel_rl_m
travel_rr_m heave_m pitch_rad roll_rad""".split()
TRIAL = RIDE + """circuit length_m half_width_m road_height_m road_pitch_rad road_roll_rad
trial_phase lap sector elapsed_s last_s best_s reference_s delta_s sector1_s sector2_s sector3_s
turn turn_s turn_delta_s ghost_mode ghost_active ghost_m ghost_draw ghost_mirror wrong_way""".split()
REVIEW = TRIAL + "bloom review_turn sheet completed still review_s review_delta_s".split()

INSET = REVIEW + "inset_turn inset_s inset_ghost".split()
LIGHT = INSET + ["light"]
PACED = LIGHT + ["preferred_latency"]
GROUPED = PACED + "world_draws mirror_batches inset_batches".split()
FILTERED = GROUPED + ["wire_batches"]
RACING = FILTERED + "race_phase race_position race_laps difficulty rivals_main rivals_rear rivals_shadow rival_triangles".split()
GRID = RACING + "car mixed_grid full_grid rivals_reflected".split()
GRANDSTANDS = GRID + "spectators_main spectator_triangles".split()
DAMAGE = "damage_front damage_rear damage_left damage_right damage_drive damage_fl damage_fr damage_rl damage_rr".split()
CONDITIONS = "weather aids interventions".split() + DAMAGE + """
battery_fraction power_kw yaw_rate_rad_s sideslip_rad impact retired""".split()
TOURING = GRANDSTANDS + CONDITIONS
WHEEL_ORDER = ("fl", "fr", "rl", "rr")
TIRE_TEMP = [f"tire_{side}_c" for side in WHEEL_ORDER]
BRAKE_TEMP = [f"brake_{side}_c" for side in WHEEL_ORDER]
DEFLATION = [f"deflation_{side}" for side in WHEEL_ORDER]
WHEEL_STATE = TIRE_TEMP + BRAKE_TEMP + DEFLATION + ["peak_delta_v_m_s"]
THERMAL = TOURING + WHEEL_STATE
MIRRORS = THERMAL + ["mirror_views"]
RULING = ["race_crossing_s", "penalty_s", "track_cuts", "classification_pending"]
CLASSIFICATION = MIRRORS + RULING
PICKUP = [f"pickup_{side}" for side in WHEEL_ORDER]
PAVED = CLASSIFICATION + PICKUP
WEAR = [f"wear_{side}" for side in WHEEL_ORDER]
PRESSURE = [f"kpa_{side}" for side in WHEEL_ORDER]
ENDURANCE = WEAR + PRESSURE + """fuel_l litres_hour clutch grime tumbling dynamic_weather rain water_film cloud_cover
race_grid qualifying_s yellow local_yellow pit_request pit_service pit_remaining_s pit_stops sporting_penalty_s""".split()
STINT = PAVED + ENDURANCE
FRICTION = [f"mu_{side}" for side in WHEEL_ORDER]
STRATEGY = FRICTION + """compound pit_compound range_m energy_per_lap goal_m forecast_film incidents depleted""".split()
SWEPT = [f"swept_{side}" for side in WHEEL_ORDER]
CURRENT = STINT + STRATEGY + SWEPT
SERIAL = CURRENT + ["serial_ms"]
DELAYS = ["queued_ms", "notify_ms", "resume_ms", "serial_ms"]
SCHEDULED = CURRENT + ["wake_ms", "ready_ms"]
SUBMISSION = CURRENT + ["prepare_ms", "record_ms", "commit_ms", "thread_ms"]
TIMELINE = SUBMISSION + DELAYS
PACED = SUBMISSION + ["queued_ms", "wake_ms", "ready_ms"]
CPU_TIMELINE = SUBMISSION + ["physics_thread_ms"] + DELAYS
CPU_PACED = SUBMISSION + ["physics_thread_ms", "queued_ms", "wake_ms", "ready_ms"]
OLD_PASSES = "visibility_ms probe_ms shadow_ms mirror_ms world_ms bloom_ms composite_ms".split()
PASSES = "visibility_ms probe_ms shadow_ms mirror_ms inset_ms world_ms bloom_ms composite_ms".split()
WET_PASSES = PASSES[:3] + ["wet_ms"] + PASSES[3:]


def require(value, message):
    if not value:
        raise ValueError(message)


def read(path):
    stream = gzip.open if path.suffix == ".gz" else open
    with stream(path, "rt", encoding="utf-8", newline="") as source:
        rows = csv.DictReader(source)
        # Earlier strategy telemetry ends before the four tyre ruts.
        # Accept either whole layout, never individual missing corners.
        variants = (CURRENT, SERIAL, CURRENT + DELAYS, TIMELINE, SCHEDULED, PACED, CPU_TIMELINE, CPU_PACED)
        formats = [base + tail[len(CURRENT):] + profile for tail in variants for base in (STINT + STRATEGY, CURRENT)
                   for profile in ([], ["gpu_hz"] + WET_PASSES)]
        require(rows.fieldnames in (FIELDS, TIMED, RIDE, TRIAL, TRIAL + ["bloom"], REVIEW, REVIEW + ["gpu_hz"] + OLD_PASSES,
                                    INSET, INSET + ["gpu_hz"] + PASSES, LIGHT, LIGHT + ["gpu_hz"] + PASSES,
                                    PACED, PACED + ["gpu_hz"] + PASSES,
                                    GROUPED, GROUPED + ["gpu_hz"] + PASSES,
                                    FILTERED, FILTERED + ["gpu_hz"] + PASSES,
                                    RACING, RACING + ["gpu_hz"] + PASSES, GRID, GRID + ["gpu_hz"] + PASSES,
                                    GRANDSTANDS, GRANDSTANDS + ["gpu_hz"] + PASSES,
                                    TOURING, TOURING + ["gpu_hz"] + PASSES, TOURING + ["gpu_hz"] + WET_PASSES,
                                    THERMAL, THERMAL + ["gpu_hz"] + WET_PASSES,
                                    MIRRORS, MIRRORS + ["gpu_hz"] + WET_PASSES,
                                    CLASSIFICATION, CLASSIFICATION + ["gpu_hz"] + WET_PASSES,
                                    PAVED, PAVED + ["gpu_hz"] + WET_PASSES,
                                    STINT, STINT + ["gpu_hz"] + WET_PASSES, STINT + ["serial_ms"],
                                    STINT + ["serial_ms", "gpu_hz"] + WET_PASSES,
                                    *formats),
                "cabecera de telemetría incompatible")
        for i, row in enumerate(rows, start=1):
            require(None not in row and all(row.values()), f"fila incompleta en {i}")
            for key in rows.fieldnames:
                if key == "thermal":
                    continue
                row[key] = float(row[key])
                require(math.isfinite(row[key]), f"{key} no finito en el fotograma {i}")
            require(row["frame"] == i, f"secuencia interrumpida en el fotograma {i}")
            require(row["triangles_all"] >= row["triangles_main"] > 0 and row["draw_calls"] > 0,
                    f"geometría inválida en el fotograma {i}")
            require(0 < row["internal_w"] <= row["output_w"] and 0 < row["internal_h"] <= row["output_h"],
                    f"tamaño inválido en el fotograma {i}")
            if "serial_ms" in row:
                require(row["serial_ms"] > 0 and not row["target_time_s"] and row["presented_time_s"] < 0,
                        f"serial_ms incompatible con la presentación en el fotograma {i}")
            if "ready_ms" in row:
                require(0 <= row["wake_ms"] < row["ready_ms"] and not row["target_time_s"]
                        and row["presented_time_s"] < 0,
                        f"ready_ms incompatible con el reloj de 60 Hz en el fotograma {i}")
            if "thread_ms" in row:
                cpu = [row[k] for k in ("prepare_ms", "record_ms", "commit_ms")]
                require(min(cpu) >= 0 and row["thread_ms"] >= 0 and row.get("physics_thread_ms", 0) >= 0
                        and abs(sum(cpu) - row["encode_cpu_ms"]) < 1.e-4,
                        f"fases de CPU incompatibles en el fotograma {i}")
            if "wear_fl" in row:
                require(all(0 <= row[k] <= 1 for k in WEAR + ["clutch", "grime", "rain", "water_film", "cloud_cover"])
                        and all(0 <= row[k] <= 550 for k in PRESSURE)
                        and 0 <= row["fuel_l"] <= 48 and row["litres_hour"] >= 0,
                        f"desgaste, presión, consumo o clima inválidos en el fotograma {i}")
                require(all(row[k] in (0, 1) for k in ("tumbling", "dynamic_weather", "yellow", "local_yellow",
                                                       "pit_request", "pit_service"))
                        and row["local_yellow"] <= row["yellow"] and row["race_grid"] in range(7)
                        and row["qualifying_s"] >= 0 and row["pit_remaining_s"] >= 0
                        and row["pit_stops"] >= 0 and row["pit_stops"].is_integer()
                        and (row["pit_service"] or not row["pit_remaining_s"])
                        and 0 <= row["sporting_penalty_s"] <= row["penalty_s"] + 1.e-6,
                        f"estrategia o banderas inválidas en el fotograma {i}")
            if "swept_fl" in row:
                require(all(0 <= row[k] <= 1 for k in SWEPT), f"agua desplazada inválida en el fotograma {i}")
            if "mu_fl" in row:
                require(all(0 <= row[k] <= 5 for k in FRICTION)
                        and all(row[k] in range(5) for k in ("compound", "pit_compound"))
                        and all(row[k] >= 0 for k in ("range_m", "goal_m", "incidents", "energy_per_lap"))
                        and row["incidents"].is_integer() and row["depleted"] in (0, 1)
                        and 0 <= row["forecast_film"] <= 1,
                        f"telemetría de neumáticos o previsión inválida en el fotograma {i}")
            if "world_draws" in row and not row.get("pit_service"):
                mirrors = row.get("mirror_views", int(bool(row["mirror_batches"])))
                require(mirrors in range(4) and bool(mirrors) == bool(row["mirror_batches"]) and
                        (mirrors <= 1 or row["camera"] == 1), f"mirror_views inválido en el fotograma {i}")
                views = 1 + mirrors + bool(row["inset_batches"])
                groups = 3 if "wire_batches" in row else 2
                require(0 <= row.get("wire_batches", 0) <= row["visible_batches"] + row["mirror_batches"] + row["inset_batches"]
                        and row["visible_batches"] > 0 and row["world_draws"] == groups * views and
                        bool(row["inset_batches"]) == bool(row["inset_turn"]) and
                        (not row["ghost_mirror"] or row["mirror_batches"] > 0),
                        f"agrupación incorrecta en el fotograma {i}")
            if "length_m" in row:
                require(row["circuit"] in (0, 1, 2) and abs(row["length_m"]-(LENGTH, 6213, 7004)[int(row["circuit"])]) < .02,
                        f"circuito inválido en el fotograma {i}")
                require(0 <= row["station_m"] <= row["length_m"] and 4 <= row["half_width_m"] <= 8,
                        f"sección de pista inválida en el fotograma {i}")
                # Replay starts both recordings at the same corner, independently
                # of the accumulated time loss before its entry.
                review = row.get("review_turn", 0)
                if review:
                    require(row["paused"] and not row["sheet"] and row["turn"] == review
                            and row["review_s"] >= 0 and (not row["still"] or not row["motion_blur"]),
                            f"repetición inválida en el fotograma {i}")
                require(not row["ghost_active"] or (row["reference_s"] > 0 and row["ghost_mode"] != 2
                        and row["trial_phase"] == 2 and (review or row["elapsed_s"] <= row["reference_s"] + .001)),
                        f"referencia imposible en el fotograma {i}")
                require(row["ghost_active"] or not (row["ghost_draw"] or row["ghost_mirror"]),
                        f"dibujo de fantasma sin referencia en el fotograma {i}")
                if row.get("inset_turn", 0):
                    require(not row["paused"] and row["trial_phase"] == 2 and row["ghost_mode"] != 2
                            and row["turn"] == row["inset_turn"] and 0 <= row["inset_s"] <= row["turn_s"] + .001,
                            f"miniatura inválida en el fotograma {i}")
            if "race_phase" in row:
                # A nearby car can contribute only to the reflection probe under overcast light.
                cars = [row[k] for k in ("rivals_main", "rivals_rear", "rivals_shadow")]
                cars.append(row.get("rivals_reflected", 0))
                require(all(k in range(6) for k in cars) and 0 <= row["rival_triangles"] <= row["triangles_all"]
                        and bool(sum(cars)) == bool(row["rival_triangles"]), f"tráfico inválido en el fotograma {i}")
                if "car" in row:
                    require(row["car"] in range(4) and row["mixed_grid"] in (0, 1) and row["full_grid"] in (0, 1)
                            and (row["race_phase"] or not (row["rivals_reflected"] or row["mixed_grid"] or row["full_grid"])),
                            f"parrilla inválida en el fotograma {i}")
                if "spectators_main" in row:
                    require(0 <= row["spectators_main"] * 24 <= row["spectator_triangles"]
                            and row["spectator_triangles"] + row["rival_triangles"] <= row["triangles_all"]
                            and (row["race_phase"] or row["spectator_triangles"] == 0),
                            f"gradas inválidas en el fotograma {i}")
                if row["race_phase"]:
                    qualifying = row["race_phase"] == 4 and "race_grid" in row
                    require((row["race_phase"] in (1, 2, 3) or qualifying) and row["race_laps"] in (1, 3, 5)
                            and 1 <= row["lap"] <= row["race_laps"] and row["race_position"] in range(1, 7)
                            and row["difficulty"] in range(3) and row["trial_phase"] == 0
                            and not row["ghost_active"] and not row["inset_turn"]
                            and (qualifying or (row["elapsed_s"] < 0) == (row["race_phase"] == 1)),
                            f"carrera inválida en el fotograma {i}")
                else:
                    require(not any(cars) and not row["race_laps"] and not row["race_position"],
                            f"rivales fuera de carrera en el fotograma {i}")
            if "race_crossing_s" in row:
                crossing, penalty, cuts, pending = (row[key] for key in RULING)
                phase = row["race_phase"]
                shortcuts = penalty - row.get("sporting_penalty_s", 0)
                require(crossing >= 0 and shortcuts + 1.e-6 >= cuts >= 0 and cuts.is_integer()
                        and (abs(shortcuts) < 1.e-6) == (cuts == 0)
                        and abs(10 * penalty - round(10 * penalty)) < .000001
                        and (phase in (2, 3) or not (crossing or penalty))
                        and pending == (phase == 2 and crossing > 0),
                        f"sanción de carrera inválida en el fotograma {i}")
                if crossing:
                    remaining = crossing + penalty - row["elapsed_s"]
                    require(not row["retired"] and row["lap"] == row["race_laps"]
                            and (0 < remaining <= penalty + 1e-6 if pending else abs(remaining) < 1e-6),
                            f"tiempo oficial inválido en el fotograma {i}")
                elif phase == 3:
                    require(row["retired"], f"falta el cruce de meta en el fotograma {i}")
            if "weather" in row:
                require(row["weather"] in range(3) and row["aids"] in range(16) and
                        row["interventions"] in range(0, 16, 2) and
                        not int(row["interventions"]) & ~int(row["aids"]),
                        f"clima o intervención inválidos en el fotograma {i}")
                require(all(0 <= row[k] <= 1 for k in DAMAGE + ["impact", "battery_fraction"]) and
                        row["retired"] in (0, 1) and (not row["retired"] or row["damage_drive"] == 1) and
                        abs(row["sideslip_rad"]) <= 1.571, f"daño o deriva inválidos en el fotograma {i}")
                require(abs(row["power_kw"]) <= 1000 and
                        (row["car"] == 3 or not (row["power_kw"] or row["battery_fraction"])),
                        f"batería inválida en el fotograma {i}")
            if "peak_delta_v_m_s" in row:
                require(row["peak_delta_v_m_s"] >= 0, f"peak_delta_v_m_s negativo en el fotograma {i}")
                for fields, limit in ((TIRE_TEMP, 300), (BRAKE_TEMP, 1500), (DEFLATION, 1)):
                    for key in fields:
                        if not 0 <= row[key] <= limit:
                            raise ValueError(f"{key} fuera de rango en el fotograma {i}")
            if "pickup_fl" in row:
                for key in PICKUP:
                    require(0 <= row[key] <= 1, f"{key} fuera de rango en el fotograma {i}")
            if "gpu_hz" in row:
                require(row["gpu_hz"] > 0 and all(row.get(key, 0) >= 0 for key in WET_PASSES)
                        and row["world_ms"] > 0 and row["composite_ms"] > 0,
                        f"perfil de GPU inválido en el fotograma {i}")
            yield row


def budget_misses(values):
    # Count consecutive misses before sorting for the percentiles.
    total = run = longest = 0
    for x in values:
        if x > BUDGET_MS:
            total += 1
            run += 1
            longest = max(run, longest)
        else:
            run = 0
    return total, longest


def summarize(values):
    values = sorted(values)
    def pct(p):
        return values[(len(values) * p - 1) // 100]
    return (statistics.fmean(values), pct(50), pct(95), pct(99), values[-1])


def steering_return(rows):
    # smokeInput releases the last steering key at the start of submission 67.
    # Inspect only the frames that reached the panel before the pause at 85.
    release = rows[66]
    shown = [r for r in rows[56:84] if r["presented_time_s"] > 0]
    require(any(r["frame"] <= 65 and r["steer_rad"] < -.01 for r in shown),
            "no se mostró el cambio de derecha a izquierda")
    after = [r for r in shown if r["frame"] >= 67]
    center = next((r for r in after if r["steer_rad"] == 0), None)
    require(center is not None, "el volante no volvió al centro tras soltar la flecha")
    require(all(r["steer_rad"] <= 0 for r in after), "el volante cruzó el centro sin una nueva pulsación")
    require(all(r["steer_rad"] == 0 for r in after if r["frame"] >= center["frame"]),
            "el volante volvió a girar sin una nueva pulsación")
    # Include display scheduling and skipped submissions. This interval
    # starts at the test callback, not at a physical keyboard switch.
    if "callback_time_s" in release:
        return 1000 * (center["presented_time_s"] - release["callback_time_s"])


def verify_controls(rows):
    # Input handling may succeed while a covered window stops presenting.
    # Count only states that reached the display, including the pause.
    require(len(rows) == 160, "se necesitan los 160 envíos de --smoke")
    shown = [r for r in rows if r["presented_time_s"] > 0]
    cameras = collections.Counter(r["camera"] for r in shown)
    require(set(cameras) == set(range(5)), "no se mostraron las cinco cámaras de --smoke")
    for ratio in (.67, .8, 1):
        require(any(all(abs(r["internal_" + d] - r["output_" + d] * ratio) <= .501 for d in ("w", "h"))
                    for r in shown), f"no se presentó la escala {ratio:.0%}")
    require([r["frame"] for r in rows if r["paused"]] == [85] and rows[84]["presented_time_s"] > 0,
            "falta la presentación de la pausa en el envío 85")
    require(rows[84]["simulation_s"] == rows[85]["simulation_s"] and not rows[85]["physics_steps"],
            "la simulación avanzó durante la pausa")
    require(any(r["throttle"] > .5 and r["kmh"] > 2 for r in shown), "no se mostró la aceleración")
    require(any(r["steer_rad"] > .01 for r in shown), "no se mostró el giro")
    visible_ms = steering_return(rows)
    if visible_ms is not None:
        print(f"  Liberación simulada → volante centrado en pantalla · {visible_ms:.1f} ms")
    require(any(r["brake"] > .2 for r in shown), "no se mostró la frenada")
    require(any(r["gear"] == -1 and r["kmh"] > 1 for r in shown), "no se mostró la reversa")
    print("  Controles visibles · cinco cámaras, tres escalas, pausa, aceleración, giro, freno y reversa")


def verify_review(rows):
    require(len(rows) == 170 and "review_turn" in rows[0], "se requiere un registro de --trial-smoke")
    shown = [r for r in rows if r["presented_time_s"] > 0]
    require({r["lap"] for r in shown if r["sheet"]} == {1, 2} and rows[17]["completed"],
            "no se mostraron ambas hojas de tiempos")
    play = [r for r in shown if r["review_turn"]]
    require({r["camera"] for r in play} == {0, 1, 5}, "faltan cámaras de repetición")
    require({r["ghost_mode"] for r in play} == {0, 1, 2} and any(r["ghost_draw"] for r in play),
            "no se han presentado las tres referencias de repetición")
    require(len({r["review_s"] for r in play if r["still"]}) > 1, "no se observó búsqueda manual")
    require(all(r["paused"] and r["physics_steps"] == 0 for r in rows[17:136]),
            "la simulación avanzó en el análisis")
    require(rows[135]["sheet"] and rows[16]["elapsed_s"] == rows[135]["elapsed_s"] and
            not rows[136]["paused"] and rows[-1]["elapsed_s"] > rows[16]["elapsed_s"],
            "no se conservó la vuelta durante la revisión")
    quick = rows[147:162]
    require(all(r["review_turn"] == rows[146]["turn"] > 0 and r["paused"] and not r["sheet"]
                and not r["completed"] for r in quick) and
            all(r["physics_steps"] == 0 for r in quick[1:]) and
            any(r["presented_time_s"] > 0 for r in quick) and quick[-1]["review_s"] > quick[0]["review_s"]
            and not rows[162]["paused"], "no se reprodujo directamente la última curva")
    print("  Análisis visible · ambas vueltas, tres referencias, tres cámaras, búsqueda, última curva y reanudación")


def matches_reference(row):
    best, last = row["best_s"], row["last_s"]
    if row["lap"] < 1 or best <= 0 or (last and last < best):
        return False
    if row["ghost_mode"] == 1:
        return row["reference_s"] == best
    return row["ghost_mode"] == 0 and row["lap"] >= 2 and row["reference_s"] == last > 0


def verify_trial(rows):
    require("trial_phase" in rows[0], "faltan los datos de contrarreloj")
    active = [r for r in rows if r["trial_phase"] == 2 and r["ghost_active"]]
    require(active and all(matches_reference(r) for r in active),
            "falta la referencia del récord personal o de la vuelta anterior")
    require(any(r["ghost_draw"] or r["ghost_mirror"] for r in active),
            "el fantasma no llegó al renderizador")


def verify_two_laps(rows):
    require(rows[0].get("circuit") == 1 and rows[0]["trial_phase"] == 1,
            "se necesita una salida desde la parrilla de Mount Panorama")
    starts = [r for r, prev in zip(rows[1:], rows) if r["lap"] != prev["lap"]]
    require([r["lap"] for r in starts[:3]] == [1, 2, 3], "faltan dos vueltas completas")
    for lap in (1, 2):
        samples = [r for r in rows if r["lap"] == lap]
        require({r["sector"] for r in samples} == {1, 2, 3} and
                {r["turn"] for r in samples} == set(range(24)), "faltan parciales")
        require(all(r["trial_phase"] == 2 and not r["wrong_way"] for r in samples), "vuelta inválida")
        require(all(bool(r["ghost_active"]) == (lap == 2 and r["elapsed_s"] <= r["reference_s"])
                    for r in samples), "el fantasma no corresponde al primer registro")
        require(matches_reference(starts[lap]) and starts[lap]["last_s"] > samples[-1]["elapsed_s"],
                "se perdió la referencia al cruzar meta")
        require(starts[lap]["best_s"] == min(row["last_s"] for row in starts[1:lap+1]),
                "la mejor vuelta del ensayo no coincide con los tiempos de meta")
        print(f'  Vuelta {lap} · {starts[lap]["last_s"]:.3f} s · tres sectores y 23 curvas registrados')


def timing_sheet(rows):
    """Reconstruct the two completed laps from first passages in the CSV."""
    def ms(x):
        return math.floor(x * 1000 + .5)

    elapsed, sectors, turns = [], [], []
    for lap in (1, 2):
        seq = [r for r in rows if r["lap"] == lap]
        finish = next((r for r in rows if r["lap"] == lap + 1), None)
        require(seq and finish, f"falta la meta de la vuelta {lap}")
        duration = finish["last_s"]
        a, b = seq[-1]["sector1_s"], seq[-1]["sector2_s"]
        require(0 < a < a + b < duration, f"sectores incoherentes en la vuelta {lap}")
        # Round accumulated marks like SectorClock in the HUD. Sector 3 is
        # closed on the crossing tick, when the live clock already reads zero.
        elapsed.append(ms(duration))
        marks = (0, ms(a), ms(a + b), ms(duration))
        sectors.append([y - x for x, y in zip(marks, marks[1:])])
        readings = [0.]
        for r in seq:
            turn = int(r["turn"])
            require(0 <= turn <= 23 and r["turn"] == turn and turn in (len(readings)-1, len(readings)),
                    f"salto de curva en vuelta {lap}, envío {r['frame']:.0f}")
            if turn == len(readings):
                require(0 < r["turn_s"] <= r["elapsed_s"], f"tiempo inválido en curva {turn}")
                readings.append(r["turn_s"])
            require(r["turn_s"] == readings[turn], f"cambió el tiempo de la curva {turn} ya cerrada")
            delta = readings[turn] - turns[0][turn] if lap == 2 else 0.
            require(abs(r["turn_delta_s"] - delta) < 1.e-9,
                    f"diferencia de curva incorrecta en vuelta {lap}, curva {turn}")
            sector = int(r["sector"])
            require(r["sector1_s"] == (a if sector > 1 else 0.)
                    and r["sector2_s"] == (b if sector > 2 else 0.),
                    f"parcial de sector inconsistente en la vuelta {lap}")
        require(len(readings) == 24, f"faltan curvas en vuelta {lap}")
        turns.append(readings)

    def pair(label, before, after):
        return label, before, after, after - before

    result = [pair("Vuelta", *elapsed)]
    result.extend(pair(f"S{i+1}", a, b) for i, (a, b) in enumerate(zip(*sectors)))
    result.extend(pair(f"C{i:02}", ms(turns[0][i]), ms(turns[1][i])) for i in range(1, 24))
    return result


def export_sheet(path, inputs, sheet):
    require(path.suffix.lower() == ".csv" and not path.is_symlink()
            and not any(other and other.resolve() == path.resolve() for other in inputs),
            "usa otro archivo .csv para los parciales")
    with path.open("w", newline="", encoding="utf-8") as f:
        out = csv.writer(f, lineterminator="\n")
        out.writerow(["tramo", "vuelta_1_ms", "vuelta_2_ms", "diferencia_ms"])
        out.writerows(sheet)


def verify_insets(rows):
    require("inset_turn" in rows[0], "faltan los datos de repetición automática")
    require(not any(r["inset_turn"] for r in rows if r["lap"] < 2), "hay miniaturas sin vuelta anterior")
    active = [r for r in rows if r["lap"] == 2 and r["inset_turn"]]
    require({r["inset_turn"] for r in active} == set(range(1, 24)), "faltan repeticiones de la segunda vuelta")
    for turn in range(1, 24):
        sequence = [r for r in active if r["inset_turn"] == turn]
        require(any(r["inset_ghost"] for r in sequence), f"sin envío de fantasma en la curva {turn}")
        require(len(sequence) > 2 and all(a["inset_s"] <= b["inset_s"] for a, b in zip(sequence, sequence[1:])),
                f"reproducción discontinua en la curva {turn}")
        if rows[0]["target_time_s"] > 0:
            require(any(r["presented_time_s"] > 0 for r in sequence), f"sin presentación de la curva {turn}")
    print("  Se verificaron las 23 repeticiones automáticas de la segunda vuelta con su referencia")


MATCH_FIELDS = """frame simulation_s physics_steps station_m offset_m kmh rpm steer_rad throttle brake slip gear
              longitudinal_g lateral_g slip_ratio_rl slip_ratio_rr load_fl_n load_fr_n load_rl_n load_rr_n
              travel_fl_m travel_fr_m travel_rl_m travel_rr_m heave_m pitch_rad roll_rad
              circuit length_m half_width_m road_height_m road_pitch_rad road_roll_rad trial_phase
              lap sector elapsed_s last_s best_s reference_s delta_s sector1_s sector2_s sector3_s turn
              turn_s turn_delta_s ghost_mode ghost_active ghost_m wrong_way inset_turn inset_s inset_ghost""".split()


def verify_matching(rows, path):
    """Compare fixed-step runs including warmup. Display cadence can vary independently."""
    keys = MATCH_FIELDS
    sequence = iter(read(path))
    for index, current in enumerate(rows, 1):
        other = next(sequence, None)
        require(other is not None, f"la referencia termina antes del envío {index}")
        if index == 1:
            if current.get("race_phase") or other.get("race_phase"):
                keys = keys + ["race_phase", "race_position", "race_laps", "difficulty"]
                if "mixed_grid" in current or "mixed_grid" in other:
                    keys += ["mixed_grid"]
                if "race_crossing_s" in current or "race_crossing_s" in other:
                    require("race_crossing_s" in current and "race_crossing_s" in other,
                            "la comparación exacta requiere datos de sanciones en ambos registros")
                    keys += RULING
            if "car" in current or "car" in other:
                keys = keys + ["car"]
            if "weather" in current or "weather" in other:
                keys = keys + CONDITIONS
            if "peak_delta_v_m_s" in current or "peak_delta_v_m_s" in other:
                require("peak_delta_v_m_s" in current and "peak_delta_v_m_s" in other,
                        "la comparación exacta requiere datos térmicos en ambos registros")
                keys = keys + WHEEL_STATE
            if "pickup_fl" in current or "pickup_fl" in other:
                require("pickup_fl" in current and "pickup_fl" in other,
                        "la comparación exacta requiere residuos por rueda en ambos registros")
                keys = keys + PICKUP
            if "wear_fl" in current or "wear_fl" in other:
                require("wear_fl" in current and "wear_fl" in other,
                        "la comparación exacta requiere datos de resistencia en ambos registros")
                keys = keys + ENDURANCE
            if "mu_fl" in current or "mu_fl" in other:
                require("mu_fl" in current and "mu_fl" in other,
                        "la comparación exacta requiere la previsión y el agarre en ambos registros")
                keys = keys + STRATEGY
            if "swept_fl" in current or "swept_fl" in other:
                require("swept_fl" in current and "swept_fl" in other,
                        "la comparación exacta requiere el agua desplazada en ambos registros")
                keys = keys + SWEPT
            require(all(key in current and key in other for key in keys),
                    "la comparación requiere dos registros con datos de contrarreloj y miniaturas")
        require(current["target_time_s"] == other["target_time_s"] == 0,
                "la comparación exacta requiere dos recorridos sin ventana")
        for field in keys:
            if current[field] != other[field]:
                raise ValueError(f"diferencia en {field}, envío {index}, {current[field]} frente a {other[field]}")
    require(next(sequence, None) is None, "la referencia contiene más envíos")
    print(f"  Mismo recorrido · {len(rows)} envíos, incluido el calentamiento · {len(keys)} campos iguales")


def verify_race(rows):
    """Require an uninterrupted run from the grid through the player's finish."""
    require(rows and "race_phase" in rows[0], "faltan las fases de carrera")
    stages = [key for key, _ in itertools.groupby(r["race_phase"] for r in rows)]
    require(stages in ([1, 2, 3], [4, 1, 2, 3]), "secuencia incompleta de salida, carrera y meta")
    rows = [r for r in rows if r["race_phase"] != 4]
    for key in ("circuit", "car", "race_laps", "difficulty", "mixed_grid", "full_grid", "dynamic_weather", "aids"):
        require(all(r.get(key) == rows[0].get(key) for r in rows), f"cambio de {key} durante la carrera")
    if not rows[0].get("dynamic_weather"):
        require(all(r.get("weather") == rows[0].get("weather") for r in rows), "cambio de weather durante la carrera")
    start = rows[0].get("race_grid") or 4
    require(rows[0]["race_position"] == start and rows[0]["lap"] == 1, "parrilla de salida incorrecta")
    require(all(not r["paused"] and not r["wrong_way"] for r in rows), "carrera en pausa o sentido contrario")
    require(all(b["elapsed_s"] >= a["elapsed_s"] and 0 <= b["lap"] - a["lap"] <= 1
                for a, b in zip(rows, rows[1:])), "retroceso del reloj o salto de vuelta")
    if "peak_delta_v_m_s" in rows[0]:
        require(all(b["peak_delta_v_m_s"] >= a["peak_delta_v_m_s"] for a, b in zip(rows, rows[1:])),
                "el máximo de impacto disminuyó durante la carrera")
    if "race_crossing_s" in rows[0]:
        require(all(b["penalty_s"] >= a["penalty_s"] and b["track_cuts"] >= a["track_cuts"]
                    and (not a["race_crossing_s"] or
                         (a["race_crossing_s"], a["track_cuts"], a["penalty_s"]) ==
                         (b["race_crossing_s"], b["track_cuts"], b["penalty_s"]))
                    for a, b in zip(rows, rows[1:])), "sanción o cruce de meta incoherente")
    active = [r for r in rows if r["race_phase"] == 2 and not r.get("classification_pending")]
    require(any(r["rivals_main"] for r in active), "no se dibujaron los rivales")
    last = rows[-1]
    # Recovery or a cut can disqualify every lap for fastest lap. An
    # ineligible final lap can also be quicker than a previous legal lap.
    best, final, elapsed = last["best_s"], last["last_s"], last["elapsed_s"]
    require(not last.get("retired") and last["lap"] == last["race_laps"]
            and 0 < final <= elapsed + 1.e-6, "tiempos de meta incorrectos")
    if "race_crossing_s" in last:
        require(last["race_crossing_s"] > 0 and 0 <= best <= elapsed + 1.e-6 and
                (not best or abs(best - final) < 1.e-6 or best + final <= elapsed + 1.e-6),
                "mejor vuelta incompatible con el tiempo oficial")
    else:
        require(0 < best <= final, "tiempos de meta incorrectos")
    result = ("elapsed_s", "race_position", "best_s", "last_s")
    require(all(all(r[k] == last[k] for k in result) for r in rows if r["race_phase"] == 3),
            "la clasificación cambió después de la meta")
    return active


def race_report(data, last):
    """Keep the finish order separate from the window used for rendering costs."""
    laps = int(data[0]["race_laps"])
    distance = "1 vuelta" if laps == 1 else f"{laps} vueltas"
    geometry = statistics.fmean(r["rival_triangles"] for r in data)
    print(f'  Carrera · P{int(last["race_position"])}/6 · {distance} · '
          f'IA {int(data[0]["difficulty"])} · {geometry:.0f} triángulos de rivales por fotograma')
    if last.get("race_grid"):
        qualifying = f' · clasificación {last["qualifying_s"]:.3f} s' if last["qualifying_s"] else ""
        print(f'  Salida P{int(last["race_grid"])}{qualifying} · paradas {int(last["pit_stops"])}')
    if last.get("penalty_s"):
        sporting = last.get("sporting_penalty_s", 0)
        cuts = max(0, last["penalty_s"] - sporting)
        print(f'  Atajos {int(last["track_cuts"])} (+{cuts:.1f} s) · sanción deportiva +{sporting:.1f} s')
    if last.get("race_crossing_s"):
        status = "provisional" if last["classification_pending"] else "oficial"
        print(f'  Cruce {last["race_crossing_s"]:.3f} s · '
              f'tiempo {status} {last["race_crossing_s"]+last["penalty_s"]:.3f} s')


def stint_report(active, result):
    """Use the last observation of each lap for resources, never the next lap's refuel."""
    names = ("Mixto", "Resistencia", "Blando", "Lluvia", "Turismo")
    laps = [list(group) for _, group in itertools.groupby(active, key=lambda r: r["lap"])]
    electric = active[0]["car"] == 3
    print("  Resumen por vuelta · máximos de desgaste y agua · reserva al final")
    for i, samples in enumerate(laps):
        # Give the stewards the following lap to resolve any excursion
        # spanning a crossing before reading the previous time.
        after = laps[i+1][-1] if i+1 < len(laps) else result
        last = samples[-1]
        remaining = (f'{last["battery_fraction"]:.1%}' if electric else f'{last["fuel_l"]:.2f} l')
        wear = max(r[k] for r in samples for k in WEAR)
        film = max(r["water_film"] for r in samples)
        sets = " → ".join(names[int(key)] for key, _ in itertools.groupby(samples, key=lambda r: r["compound"]))
        pit = " · boxes" if any(r["pit_service"] for r in samples) else ""
        flag = " · amarilla local" if any(r["local_yellow"] for r in samples) else ""
        print(f'  V{int(last["lap"])} · {after["last_s"]:.3f} s · {sets} · '
              f'desgaste {wear:.1%} · agua {film:.1%} · {remaining}{pit}{flag}')


def wheel_report(data):
    """Report sampled temperatures and the running peak, which may precede warmup."""
    def temperatures(key):
        low = min(r[key] for r in data)
        high = max(r[key] for r in data)
        return f"{low:.1f}–{high:.1f}"

    peak = max(r["peak_delta_v_m_s"] for r in data)
    print(f"  Máximo de la sesión · Δv de impacto en la normal de contacto {peak:.2f} m/s")
    pickup = "pickup_fl" in data[0]
    print("  Rueda       Banda (°C)      Disco (°C)    Desinflado máx." + ("   Residuos máx." if pickup else ""))
    for side, tire, brake, loss, grit in zip(WHEEL_ORDER, TIRE_TEMP, BRAKE_TEMP, DEFLATION, PICKUP):
        flat = max(r[loss] for r in data)
        residue = f"  {max(r[grit] for r in data):14.1%}" if pickup else ""
        print(f"  {side.upper():5} {temperatures(tire):>14} {temperatures(brake):>15}  {flat:16.1%}{residue}")


def measure(args):
    rows = list(read(args.csv))
    if args.frames:
        require(len(rows) == args.frames + args.warmup, f"se recibieron {len(rows)} filas en total")
    require(0 <= args.warmup < len(rows), "el calentamiento no deja muestras")
    if args.match:
        verify_matching(rows, args.match)
    data = rows[args.warmup:]
    screen = any(row["target_time_s"] > 0 for row in data)
    if args.screen:
        require(screen, "la secuencia se generó fuera de pantalla")
    if args.race:
        active = verify_race(rows)
        require(args.warmup < active[0]["frame"], "el calentamiento incluye la salida")
        data = active
        print(f'  Desde la salida hasta la meta · {rows[-1]["elapsed_s"]:.3f} s · '
              f'P{int(rows[-1]["race_position"])}/6 · {len(active)} envíos de carrera')
    if args.controls:
        require(screen and args.warmup == 0, "--controls requiere una ventana sin calentamiento")
        verify_controls(rows)
    if args.review:
        require(screen and args.warmup == 0, "--review requiere una ventana sin calentamiento")
        verify_review(rows)
    if args.all_turns:
        verify_insets(rows)
    if args.two_laps or args.all_turns or args.splits:
        verify_two_laps(rows)
        sheet = timing_sheet(rows)
        print(f"  Diferencia de vuelta {sheet[0][3]:+} ms · sectores "
              + " / ".join(f"{s[3]:+}" for s in sheet[1:4]) + " ms · 23 curvas comprobadas")
        args.trial = args.lap = True
    sizes = collections.Counter(f'{int(r["internal_w"])}x{int(r["internal_h"])} -> '
                                f'{int(r["output_w"])}x{int(r["output_h"])}' for r in data)
    if args.output:
        require(all(f'{int(r["output_w"])}x{int(r["output_h"])}' == args.output for r in data),
                "la resolución de salida cambió o no coincide")
    mode = "ventana" if screen else "fuera de pantalla"
    selection = "en pista" if args.race else f"después de {args.warmup} iniciales"
    print(f"{args.csv.name} · {mode} · {len(data)} envíos {selection}")
    print(f"  {dict(sizes)}")
    for key in ("msaa", "camera", "motion_blur", "bloom", "metal4fx", "thermal", "light", "preferred_latency",
                "world_draws", "car", "weather", "aids", "interventions"):
        if key not in rows[0]:
            continue
        print(f"  {key:20} {dict(collections.Counter(r[key] for r in data))}")
    if "weather" in data[0]:
        slip = max(math.degrees(abs(r["sideslip_rad"])) for r in data)
        damage = max(max(r[k] for k in DAMAGE) for r in data)
        print(f"  Deriva máxima {slip:.2f}° · daño máximo por componente {damage:.1%}")
        battery = [r for r in data if r["car"] == 3]
        if battery:
            print(f'  Batería {battery[0]["battery_fraction"]:.2%} → {battery[-1]["battery_fraction"]:.2%} · '
                  f'potencia {min(r["power_kw"] for r in battery):+.1f} a {max(r["power_kw"] for r in battery):+.1f} kW')
    if "peak_delta_v_m_s" in data[0]:
        wheel_report(data)
    print(f'  {"ms":20} {"media":>9} {"p50":>9} {"p95":>9} {"p99":>9} {"máx.":>9} {"n":>7}')
    for key in ("interval_ms", "encode_cpu_ms", "slot_wait_ms", "physics_ms", "gpu_ms"):
        valid = [r[key] for r in data if r[key] >= 0 and (r[key] > 0 or key in ("slot_wait_ms", "physics_ms"))]
        if valid:
            print(f"  {key:20}" + "".join(f"{x:10.4f}" for x in summarize(valid)) + f"{len(valid):8}")
    for key in ("queued_ms", "wake_ms", "ready_ms", "serial_ms"):
        if key not in data[0]:
            continue
        values = [r[key] for r in data]
        print(f"  {key:20}" + "".join(f"{x:10.4f}" for x in summarize(values)) + f"{len(values):8}")
    if "ready_ms" in data[0]:
        late, longest = budget_misses(r["ready_ms"] for r in data)
        worst = max(data, key=lambda r: r["ready_ms"])
        print(f'  Fin de GPU desde el inicio previsto · {late}/{len(data)} fuera de 16,67 ms · '
              f'racha máxima {longest} · peor envío {int(worst["frame"])}')
    if "gpu_hz" in data[0]:
        print("  Tiempos entre marcas de Metal · instrumentación que puede alterar el solapamiento")
        for key in WET_PASSES:
            if key not in data[0]:
                continue
            values = [r[key] for r in data if r[key] > 0]
            if values:
                print(f"  {key:20}" + "".join(f"{x:10.4f}" for x in summarize(values)) + f"{len(values):8}")
    require(all(r["gpu_ms"] > 0 for r in data), "hay envíos sin medida de GPU")
    stamps = [r["presented_time_s"] for r in data]
    if screen:
        skipped, pending = stamps.count(0), sum(t < 0 for t in stamps)
        shown = len(stamps) - skipped - pending
        print(f"  Presentados {shown}/{len(data)} · descartados {skipped} · pendientes {pending}")
        last = None
        for r in rows:
            if r["presented_time_s"] > 0:
                if last is not None:
                    diff = (r["presented_time_s"] - last) * 1000
                    require(diff > 0 and abs(r["display_interval_ms"] - diff) < .001,
                            f'intervalo de presentación inválido en {int(r["frame"])}')
                last = r["presented_time_s"]
        require(shown > 1 and not pending, "muestra sin suficientes presentaciones confirmadas")
        intervals = [ms for _, ms in displayed_intervals(data)]
        print(f'  {"display_interval_ms":20}' + "".join(f"{x:10.4f}" for x in summarize(intervals)) + f"{len(intervals):8}")
        if "callback_time_s" in data[0]:
            delay = [1000 * (r["presented_time_s"] - r["callback_time_s"])
                     for r in data if r["presented_time_s"] > 0]
            require(min(delay) > 0, "la marca de presentación precede al callback")
            print(f'  {"callback → panel":20}' + "".join(f"{x:10.4f}" for x in summarize(delay)) + f"{len(delay):8}")
        print(f"  {1000 / statistics.fmean(intervals):.3f} FPS presentados · "
              f"{sum(x > BUDGET_MS for x in intervals)} intervalos >16,67 ms · "
              f"{sum(x > 20 for x in intervals)} >20 ms · "
              f"{sum(x > 33.34 for x in intervals)} >33,34 ms")
    else:
        require(all(t < 0 for t in stamps), "marcas de presentación inesperadas")
        print("  Sin medición de FPS de pantalla")
    def maximum(key):
        return max(r[key] for r in data)
    print(f'  Pico del proceso {maximum("footprint_mib"):.1f} MiB · Metal {maximum("metal_allocated_mib"):.1f} MiB')
    print(f'  Máximos de draw calls {int(maximum("draw_calls"))} y triángulos '
          f'{int(maximum("triangles_main"))} de vista / {int(maximum("triangles_all"))} totales')
    route = rows[max(0, int(data[0]["frame"]) - 2):int(data[-1]["frame"])]
    length = route[0].get("length_m", LENGTH)
    require(all(row.get("length_m", LENGTH) == length for row in route), "cambio de pista durante la medición")
    distance = sum(math.remainder(b["station_m"] - a["station_m"], length) for a, b in zip(route, route[1:]))
    ticks = sum(r["physics_steps"] for r in data)
    offset = max(abs(r["offset_m"]) for r in data)
    print(f'  {int(ticks)} pasos · avance {distance:.2f} m · desvío máx. {offset:.2f} m · {maximum("kmh"):.2f} km/h máx.')
    if "load_fl_n" in data[0]:
        forces = [r[f"load_{side}_n"] for r in data for side in ("fl", "fr", "rl", "rr")]
        require(min(forces) >= 0, "se obtuvo una carga de contacto negativa")
        travel = [r[f"travel_{side}_m"] * 1000 for r in data for side in ("fl", "fr", "rl", "rr")]
        roll = max(abs(math.degrees(r["roll_rad"])) for r in data)
        print(f"  Carga por rueda {min(forces):.1f}–{max(forces):.1f} N · recorrido {min(travel):.1f} a "
              f"{max(travel):.1f} mm · balanceo máx. {roll:.2f}°")
    if "trial_phase" in data[0]:
        heights = [r["road_height_m"] for r in data]
        title = CIRCUITS[int(data[0]["circuit"])]
        print(f"  {title} · {length:.2f} m · rango vertical registrado {max(heights)-min(heights):.2f} m")
        best = min((row["best_s"] for row in data if row["best_s"] > 0), default=None)
        label = f"{best:.3f} s" if best else "sin registrar"
        if not args.race:
            print(f'  Vueltas {int(data[0]["lap"])} a {int(data[-1]["lap"])} · mejor {label}')
        if data[0].get("race_phase"):
            race_report(data, rows[-1] if args.race else data[-1])
            if args.race and "compound" in data[0]:
                stint_report(data, rows[-1])
        else:
            print(f'  Fantasma · {sum(int(r["ghost_active"]) for r in data)} muestras · '
                  f'{sum(int(r["ghost_draw"]) for r in data)} envíos en vista · '
                  f'{sum(int(r["ghost_mirror"]) for r in data)} en espejo')
    if "inset_turn" in data[0] and not data[0].get("race_phase"):
        turns = [r["inset_turn"] for r in data if r["inset_turn"]]
        print(f'  Repetición en miniatura · {len(set(turns))} curvas · {len(turns)} imágenes · '
              f'{sum(int(r["inset_ghost"]) for r in data)} con envío de fantasma')
    if args.trial:
        verify_trial(data)
    if args.lap:
        require(distance >= length and all(abs(r["offset_m"]) < r.get("half_width_m", 6.2) for r in data),
                "no se completó una vuelta dentro del asfalto")
        require(all(r["paused"] == 0 for r in data), "la vuelta incluye pausas")
        if not screen:
            require(all(r["physics_steps"] == 4 for r in data), "reproducción no determinista")
        else:
            require(shown >= .99 * len(data), "menos del 99 % de presentaciones verificadas")
    if args.splits:
        export_sheet(args.splits, (args.csv, args.match), sheet)
    if args.svg:
        plot(args.svg, data)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("csv", type=Path, help="Input .csv or .csv.gz")
    cli.add_argument("--warmup", type=int, required=True, help="Initial rows to discard")
    cli.add_argument("--frames", type=int, help="Expected rows after warmup")
    cli.add_argument("--output", help="Expected output resolution, e.g. 3456x2234")
    cli.add_argument("--screen", action="store_true", help="Require presentation timestamps")
    cli.add_argument("--race", action="store_true", help="Verify the grid, race and finish, then measure racing frames only")
    cli.add_argument("--controls", action="store_true", help="Check visible states during --smoke")
    cli.add_argument("--lap", action="store_true", help="Check lap progress and continuity")
    cli.add_argument("--trial", action="store_true", help="Check personal-best or previous-lap ghost submission")
    cli.add_argument("--review", action="store_true", help="Check the --trial-smoke sequence")
    cli.add_argument("--all-turns", action="store_true", help="Check two laps and 23 insets with --follow from the grid")
    cli.add_argument("--two-laps", action="store_true", help="Audit two full Mount Panorama laps from the grid")
    cli.add_argument("--splits", type=Path, help="Export split differences in milliseconds for the two laps from the grid")
    cli.add_argument("--match", type=Path, help="Check physics and timing against a second offscreen run")
    cli.add_argument("--svg", type=Path, help="Plot timing and telemetry with or without display data")
    try:
        measure(cli.parse_args())
    except (OSError, ValueError, csv.Error) as error:
        sys.exit(f"Medición incompleta o inválida. {error}")
