#!/usr/bin/env python3
"""Compare two cameras and four render paths along the same trajectory."""
import argparse
import csv
import gzip
import hashlib
import math
from pathlib import Path
import re
from statistics import fmean, median
import subprocess
import sys

from medir import MATCH_FIELDS, read, require, summarize

APP = Path(__file__).resolve().parents[1] / "build/release/Autodromo.app/Contents/MacOS/Autodromo"
WARMUP, COUNT = 120, 720
# Reverse and rotate each half so that each treatment has the same mean position.
CASES = [("chase", 100, False), ("cabin", 67, True), ("chase", 80, True), ("cabin", 80, False),
         ("cabin", 100, False), ("chase", 67, True), ("cabin", 80, True), ("chase", 80, False)]
ROTATED = CASES[4:] + CASES[:4]
ORDER = CASES + CASES[::-1] + ROTATED + ROTATED[::-1]
FIELDS = ["frame", "interval_ms", "encode_cpu_ms", "slot_wait_ms", "gpu_ms", "footprint_mib",
          "metal_allocated_mib", "thermal", "draw_calls", "triangles_all", "triangles_main"]
HEADER = ["run", "camera", "percent", "metal4fx", "internal", "output", "batch_ms", "pose_sha256"] + FIELDS
POSE = "simulation_s station_m offset_m kmh rpm steer_rad gear slip roll_rad pitch_rad heave_m".split()


# The aggregated table includes the trial state so it cannot be confused with
# the historical practice runs on Bahía Clara.
TRIAL = ["circuit", "lap", "elapsed_s", "turn", "ghost_active", "inset_turn", "inset_ghost"]


def trial_check(seq):
    require(all(r["circuit"] == 1 and r["lap"] == 2 and r["ghost_active"] == 1 for r in seq),
            "se esperaba la segunda vuelta con fantasma de Mount Panorama")
    require(len(seq) == COUNT and all(abs(r["elapsed_s"] - (101 + (WARMUP + i)/60)) < .005
                                      for i, r in enumerate(seq, 1)), "intervalo de conducción inesperado")
    require(all((r["inset_turn"] == 0 or r["inset_turn"] == r["turn"]) and 1 <= r["turn"] <= 23
                and r["inset_ghost"] in (0, 1) and (not r["inset_ghost"] or r["inset_turn"])
                for r in seq), "estado de repetición incoherente")
    require({r["inset_turn"] for r in seq if r["inset_ghost"]} == {11, 12, 13},
            "faltan miniaturas de las curvas 11 a 13")


def execute(folder, size, panorama=False):
    require(APP.is_file(), "falta la aplicación Release")
    folder.mkdir(parents=True, exist_ok=False)
    width, height = map(int, size.split("x"))
    digest = None
    extra = TRIAL if panorama else []
    route = ["--lap", "2", "--at", "101", "--follow", "--mute"] if panorama else ["--track", "bahia", "--practice"]
    with gzip.open(folder / "escalas.csv.gz", "wt", newline="") as out:
        writer = csv.writer(out)
        writer.writerow(HEADER + extra)
        for i, (camera, pct, fx) in enumerate(ORDER, 1):
            name = f"{i:02d}-{camera}-{pct}" + ("-fx" if fx else "")
            print(f"{i}/{len(ORDER)}  {name}", flush=True)
            path = folder / (name + ".csv")
            args = [str(APP), *route, "--benchmark", str(COUNT), "--warmup", str(WARMUP), "--size", size,
                    "--camera", camera, "--scale", str(pct / 100), "--msaa", "4", "--no-hints",
                    "--blur", "--csv", str(path)]
            if not fx:
                args.append("--no-fx")
            report = subprocess.run(args, text=True, stdout=subprocess.PIPE, check=True).stdout
            (folder / (name + ".log")).write_text(report)
            timing = re.search(rf"Offscreen \| {COUNT} frames in ([0-9.]+) ms", report)
            require(timing, "no se encontró el tiempo total del lote")
            rows = list(read(path))[WARMUP:]
            require(len(rows) == COUNT, f"lote incompleto en {name}")
            iw, ih = int(rows[0]["internal_w"]), int(rows[0]["internal_h"])
            require(abs(iw - width*pct/100) <= .501 and abs(ih - height*pct/100) <= .501,
                    f"tamaño interno inválido en {name}")
            for row in rows:
                require((row["output_w"], row["output_h"]) == (width, height)
                        and (row["internal_w"], row["internal_h"]) == (iw, ih)
                        and row["metal4fx"] == fx and row["camera"] == (camera == "cabin")
                        and row["physics_steps"] == 4 and row["msaa"] == 4 and row["motion_blur"]
                        and row["presented_time_s"] < 0 and row["gpu_ms"] > 0 and not row["paused"],
                        f"la configuración de {name} no coincide con lo pedido")
            if panorama:
                trial_check(rows)
            keys = MATCH_FIELDS if panorama else POSE
            pose = hashlib.sha256(repr([[r[k] for k in keys] for r in rows]).encode("ascii")).hexdigest()
            require(digest is None or pose == digest, f"cambió la trayectoria en {name}")
            digest = pose
            common = [i, camera, pct, int(fx), f"{iw}x{ih}", size, timing[1], pose]
            for r in rows:
                writer.writerow(common + [r[f] for f in FIELDS + extra])


def audit(path, panorama=False):
    batches = {}
    digest = size = None
    with gzip.open(path, "rt", newline="") as source:
        reader = csv.DictReader(source)
        require(reader.fieldnames == HEADER + (TRIAL if panorama else []),
                "cabecera de comparación inválida, comprueba la opción --panorama")
        for row in reader:
            require(None not in row and all(row.values()), "falta una columna")
            run = int(row["run"])
            require(0 < run <= len(ORDER), "número de lote inválido")
            camera, pct, fx = ORDER[run-1]
            require((row["camera"], int(row["percent"]), int(row["metal4fx"])) == (camera, pct, fx),
                    "orden de escenarios inesperado")
            ow, oh = map(int, row["output"].split("x"))
            iw, ih = map(int, row["internal"].split("x"))
            require(ow > 0 and oh > 0 and abs(iw - ow*pct/100) <= .501 and abs(ih - oh*pct/100) <= .501,
                    "dimensiones incoherentes con la escala")
            require(re.fullmatch(r"[a-f0-9]{64}", row["pose_sha256"]), "resumen de trayectoria inválido")
            size = size or row["output"]
            digest = digest or row["pose_sha256"]
            require(size == row["output"] and digest == row["pose_sha256"], "trayectorias o salidas distintas")
            seq = batches.setdefault(run, [])
            require(float(row["frame"]) == WARMUP + len(seq) + 1, "secuencia interrumpida")
            require(not seq or all(row[k] == seq[0][k] for k in ("batch_ms", "internal")), "el lote cambió")
            for key in ["batch_ms"] + FIELDS:
                if key != "thermal":
                    number = float(row[key])
                    require(math.isfinite(number) and number >= 0, f"{key} fuera de rango")
            require(float(row["gpu_ms"]) > 0 and float(row["batch_ms"]) > 0, "falta una duración")
            seq.append(row)
    require(len(batches) == len(ORDER) and all(len(x) == COUNT for x in batches.values()), "faltan muestras")
    if panorama:
        template = None
        for seq in batches.values():
            trial_check([{k: float(r[k]) for k in TRIAL} for r in seq])
            events = [[r[k] for k in TRIAL] for r in seq]
            require(template is None or events == template, "cambió la contrarreloj entre lotes")
            template = events
    print(f"{size} · {len(batches)} lotes de {COUNT} imágenes · misma trayectoria {digest}")
    print("Cámara   Interna      Ruta    Lote ms/img   Mín.    Máx.   p99 ms  Metal MiB    Dibujos   Térmica")
    for camera, pct, fx in sorted(CASES, key=lambda item: (item[0] != 'chase', -item[1], not item[2])):
        sets = [batches[i+1] for i, case in enumerate(ORDER) if case == (camera, pct, fx)]
        times = [float(seq[0]["batch_ms"]) / COUNT for seq in sets]
        p99 = [summarize(float(r["interval_ms"]) for r in seq[1:])[3] for seq in sets]
        memory = max(float(r["metal_allocated_mib"]) for seq in sets for r in seq)
        draws = max(int(float(r["draw_calls"])) for seq in sets for r in seq)
        pressure = sorted({r["thermal"] for seq in sets for r in seq})
        method = "MetalFX" if fx else ("Nativa" if pct == 100 else "MSL")
        print(f'{camera:7}  {sets[0][0]["internal"]:11} {method:8}  {median(times):8.3f}'
              f' {min(times):8.3f}{max(times):8.3f} {median(p99):8.3f} {memory:10.1f} {draws:10}   {"/".join(pressure)}')
    return size


def quality(path, output, panorama=False):
    """Summarize 8-bit sRGB error. Each image has the same number of pixels."""
    moments = [4, 25, 50, 80, 96, 109, 117, 126, 134, 138, 151, 174] if panorama else [3, 5, 7, 9, 11, 13]
    expected = {(camera, pct, fx, t) for camera, pct, fx in CASES if pct < 100 for t in moments}
    samples, track = {}, {}
    with path.open(newline="") as source:
        for row in csv.DictReader(source):
            require(None not in row and all(row.values()), "falta una columna de calidad")
            t = int(row["time_s"])
            require(0 <= float(row["station_m"]) <= (6213 if panorama else 1803), "estación fuera de pista")
            pct = int(row["percent"])
            key = row["camera"], pct, int(row["metal4fx"]), t
            require(key in expected and key not in samples, "caso de calidad repetido o inesperado")
            require(int(row["tick"]) == t * 240 and track.setdefault(t, row["station_m"]) == row["station_m"],
                    "las poses para comparar no coinciden")
            require(f'{row["output_w"]}x{row["output_h"]}' == output, "resolución de referencia distinta")
            for axis in ("w", "h"):
                delta = int(row["internal_" + axis]) - int(row["output_" + axis]) * pct / 100
                require(abs(delta) <= .501, "resolución interna inesperada")
            values = tuple(float(row[c]) for c in ("mae_rgb", "rms_rgb", "p99_max_rgb"))
            require(all(0 <= v <= 255 for v in values) and values[0] <= values[1], "error de píxel inválido")
            samples[key] = values
    require(set(samples) == expected, "faltan capturas de calidad")
    print("Cámara   Escala  Ruta      MAE RGB   RMS RGB   Peor p99 por píxel")
    for c, p, fx in sorted(CASES, key=lambda item: (item[0] != "chase", -item[1], not item[2])):
        if p == 100:
            continue
        mae, rms, peak = zip(*(samples[c, p, fx, t] for t in moments))
        method = "MetalFX" if fx else "MSL"
        print(f"{c:8} {p:4}%   {method:8} {fmean(mae):8.3f} {math.sqrt(fmean(d*d for d in rms)):9.3f}"
              f"{max(peak):10.0f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path, help="Input escalas.csv.gz or a new directory for --run")
    parser.add_argument("--panorama", action="store_true", help="Use lap two at Mount Panorama")
    parser.add_argument("--run", action="store_true", help="Run all 32 batches on this Mac")
    parser.add_argument("--size", default="3456x2234", help="Output size for --run")
    parser.add_argument("--quality", type=Path, help="CSV from compare_scale at the same output size")
    args = parser.parse_args()
    try:
        if args.run:
            execute(args.path, args.size, args.panorama)
        size = audit(args.path / "escalas.csv.gz" if args.run else args.path, args.panorama)
        if args.quality:
            quality(args.quality, size, args.panorama)
    except (KeyError, TypeError, ValueError, OSError, EOFError, csv.Error, subprocess.CalledProcessError) as error:
        sys.exit(f"Comparación incompleta o inválida. {error}")
