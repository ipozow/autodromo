#!/usr/bin/env python3
"""Repeatable native 1080p frame-budget and actual display tests for Autódromo."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import platform
import statistics
import subprocess
import sys

if __package__:
    from .medir import BUDGET_MS, budget_misses, displayed_intervals, plot, read, require
else:
    from medir import BUDGET_MS, budget_misses, displayed_intervals, plot, read, require

SCENES = {
    "bahia": "--mixed-grid --track bahia --camera front --light night --weather storm --at 1.5 --car arco",
    "panorama": "--mixed-grid --track panorama --camera chase --light sunset --weather dry --at 1 --car bruma",
    "spa": "--mixed-grid --track spa --camera cabin --light night --weather storm --at 4.9 --car filo",
    "front": "--mixed-grid --track spa --camera cabin --light cycle --weather dry --dynamic --at 45 --car arco",
    "boxes": "--track bahia --class-grid --strategy early --stewards --camera chase --at 60 --car filo",
    # A long run from 'front' exposed a busier phase when the sun
    # returns but wet asphalt, headlight glints and spray remain.
    "clearing": "--mixed-grid --track spa --camera cabin --light cycle --weather dry --dynamic --at 95 --car arco",
}


def distribution(values):
    # Measure streaks before sorting. Three scattered misses are very
    # different from losing three consecutive presentation opportunities.
    values = list(values)
    missed, longest = budget_misses(values)
    values = sorted(values)
    require(values and all(x > 0 and math.isfinite(x) for x in values), "muestra sin tiempos válidos")
    def percentile(q):
        return values[math.ceil(len(values) * q) - 1]
    return dict(samples=len(values), mean_ms=statistics.fmean(values), median_ms=statistics.median(values),
                p95_ms=percentile(.95), p99_ms=percentile(.99), p999_ms=percentile(.999), worst_ms=values[-1],
                above_budget=missed, consecutive_over_budget=longest)


def measure(rows, warmup, count, display, paced=False, adaptive=False):
    """A skipped drawable, an absent panel and a late frame are different failures."""
    require(len(rows) == count + warmup and count >= 2, "cantidad de fotogramas incorrecta")
    data = rows[warmup:]
    require(all((r["output_w"], r["output_h"]) == (1920, 1080) for r in data),
            "la salida de la prueba debe ser de 1920 por 1080")
    require(all(r["race_phase"] in (1, 2) and not r["paused"] and not r["retired"] for r in data)
            and any(r["race_phase"] == 2 for r in data), "muestra sin carrera activa o con pausas")
    history = [(int(r["internal_w"]), int(r["internal_h"])) for r in data]
    totals = Counter(history)
    sizes = sorted(totals)
    result = dict(internal=sizes, thermal=sorted({r["thermal"] for r in data}),
                  resolutions={f"{w}x{h}": totals[w, h] for w, h in sizes},
                  resolution_changes=sum(a != b for a, b in zip(history, history[1:])),
                  gpu=distribution([r["gpu_ms"] for r in data]),
                  peak_mib=max(r["footprint_mib"] for r in data),
                  service_frames=sum(bool(r.get("pit_service")) for r in data))
    if paced:
        require(not display and all(r["presented_time_s"] < 0 and not r["target_time_s"] and
                                    "ready_ms" in r and "serial_ms" not in r for r in data),
                "se requiere una ejecución fuera de pantalla con --paced")
        if not adaptive:
            require(sizes == [(1920, 1080)], "la prueba a 60 Hz debe usar la resolución nativa")
        result["native_samples"] = sum(r["internal_w"] == 1920 and r["internal_h"] == 1080 for r in data)
        timings = distribution([r["ready_ms"] for r in data])
        result.update(peak_wake_ms=max(r["wake_ms"] for r in data),
                      late_two_frames=sum(r["ready_ms"] > 2*BUDGET_MS for r in data))
        result["passes"] = not timings["above_budget"]
        fields = ("frame", "ready_ms", "wake_ms", "slot_wait_ms", "physics_ms", "encode_cpu_ms", "gpu_ms")
        if "thread_ms" in data[0]:
            fields += ("prepare_ms", "record_ms", "commit_ms", "thread_ms", "queued_ms")
        if "physics_thread_ms" in data[0]:
            fields += ("physics_thread_ms",)
        fields += tuple(k for k in ("simulation_s", "station_m", "internal_w", "internal_h",
                                    "draw_calls", "triangles_all", "thermal") if k in data[0])
        result["slow_frames"] = [{k: r[k] for k in fields} for r in data if r["ready_ms"] > BUDGET_MS]
        worst = max(data, key=lambda r: r["ready_ms"])
        result["worst_frame"] = {k: worst[k] for k in fields}
    elif display:
        require(all(r["target_time_s"] > 0 and "serial_ms" not in r and "ready_ms" not in r for r in data),
                "la muestra no corresponde a la ventana")
        stamps = [r["presented_time_s"] for r in data]
        require(all(s >= 0 for s in stamps), "faltan confirmaciones de presentación")
        visible = [s for s in stamps if s > 0]
        require(len(visible) >= 2, "sin presentaciones confirmadas, comprueba el estado de la pantalla")
        spans = displayed_intervals(data)
        intervals = [ms for _, ms in spans]
        result["dropped_frames"] = [r.get("frame", i + warmup + 1) for i, r in enumerate(data)
                                    if r["presented_time_s"] == 0]
        result["slow_frames"] = [dict(frame=data[i].get("frame", i + warmup + 1), display_interval_ms=ms)
                                 for i, ms in spans if ms > BUDGET_MS]
        timings = distribution(intervals)
        result.update(presented=len(visible), dropped=count - len(visible),
                      display_fps=1000 / timings["mean_ms"],
                      slowest_display_fps=1000 / timings["worst_ms"])
        # Input is sampled near the callback. This interval excludes the
        # device and panel, so it is not end-to-end controller latency.
        if "callback_time_s" in data[0]:
            age = [(r["presented_time_s"] - r["callback_time_s"]) * 1000 for r in data
                   if r["presented_time_s"] > 0 and r["callback_time_s"] > 0]
            if age:
                result["callback_to_present"] = distribution(age)
                del result["callback_to_present"]["above_budget"]
                del result["callback_to_present"]["consecutive_over_budget"]
        # A slowest single interval, a sustained rate and a mean answer
        # different questions. Keep the strict single-interval gate.
        if len(visible) >= 61:
            result["slowest_60_intervals_fps"] = 60 / max(b - a for a, b in zip(visible, visible[60:]))
        result["passes"] = len(visible) == count and not timings["above_budget"]
    else:
        require(all(r["presented_time_s"] < 0 and not r["target_time_s"] and "serial_ms" in r for r in data),
                "se requiere una ejecución fuera de pantalla con --serial")
        require(sizes == [(1920, 1080)], "la prueba en serie debe usar la resolución nativa")
        timings = distribution([r["serial_ms"] for r in data])
        result["passes"] = not timings["above_budget"]
        if "queued_ms" in data[0]:
            # The command-buffer commit call can overlap the GPU timeline.
            # CPU encoding is therefore reported but not added a second time.
            stages = ("queued_ms", "gpu_ms", "notify_ms", "resume_ms")
            if "thread_ms" in data[0]:
                stages += ("prepare_ms", "record_ms", "commit_ms", "thread_ms")
            if "physics_thread_ms" in data[0]:
                stages += ("physics_thread_ms",)
            def breakdown(r):
                return {key: r[key] for key in ("frame", "serial_ms", "physics_ms", "encode_cpu_ms",
                                                "simulation_s", "station_m", *stages)}
            result["worst_frame"] = breakdown(max(data, key=lambda r: r["serial_ms"]))
            result["slow_frames"] = [breakdown(r) for r in data if r["serial_ms"] > BUDGET_MS]
            result["peak_delay"] = {key: max(r[key] for r in data) for key in stages}
    result["intervals"] = timings
    return result


def command(args, scene, path):
    mode = ["--window-benchmark", str(args.frames), "--panel"] if args.display else [
        "--benchmark", str(args.frames), "--paced" if args.paced else "--serial"]
    quality = ["--adaptive"] if args.adaptive or (args.display and not args.native) else ["--scale", "1"]
    if args.latency:
        mode += ["--latency", str(args.latency)]
    return [str(args.app.resolve()), *mode, *quality, "--warmup", str(args.warmup), "--size", "1920x1080",
            "--mute", "--no-hints", "--race", "--guide", "--abs", *SCENES[scene].split(), "--csv", str(path)]


def display_summary(report):
    """Compact text companion for people running the Mac launcher."""
    def fmt(value, places=2):
        return f"{value:.{places}f}".replace(".", ",")

    scale = "adaptativa" if report["adaptive"] else "nativa"
    lines = ["Autódromo · Rendimiento en pantalla", "",
             f"1920 × 1080 · Escala {scale} · {report['system']}",
             f"{report['frames']} envíos por escena tras {report['warmup']} de calentamiento.",
             "El objetivo de 60 FPS exige intervalos de hasta 16,67 ms y cero descartes.",
             "La duración de la GPU es solo una parte del tiempo de cada imagen.",
             "En los gráficos, un punto naranja indica retraso y una barra indica descarte."]
    for scene, s in report["scenes"].items():
        t = s["intervals"]
        verdict = "Cumple" if s["passes"] else "Fuera de plazo"
        lines.extend(["", f"{scene}.svg  ·  {verdict}",
                      f"  {fmt(s['display_fps'])} FPS medios · {s['presented']} visibles · {s['dropped']} descartados",
                      f"  P95 {fmt(t['p95_ms'])} ms · P99 {fmt(t['p99_ms'])} ms · máximo {fmt(t['worst_ms'])} ms",
                      f"  {t['above_budget']} intervalos largos · racha máxima {t['consecutive_over_budget']}",
                      f"  GPU media {fmt(s['gpu']['mean_ms'])} ms · estado térmico {', '.join(s['thermal'])}"])
        if "slowest_60_intervals_fps" in s:
            lines.append(f"  Peor tramo de 60 intervalos seguidos · {fmt(s['slowest_60_intervals_fps'])} FPS")
        if s["slow_frames"]:
            peak = max(s["slow_frames"], key=lambda row: row["display_interval_ms"])
            lines.append(f"  El intervalo máximo terminó en el envío {int(peak['frame'])}.")
        sizes = [f"{size} ({count})" for size, count in s["resolutions"].items()]
        lines.append("  Resolución interna y envíos · " + ", ".join(sizes))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", type=Path, default=Path("build/compat/Autodromo.app/Contents/MacOS/Autodromo"))
    parser.add_argument("--out", required=True, type=Path, help="new directory for traces, commands and report")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--display", action="store_true", help="measure confirmed presentations in a visible window")
    mode.add_argument("--paced", action="store_true", help="submit at 60 Hz offscreen, include CPU wake and queue delays")
    scale = parser.add_mutually_exclusive_group()
    scale.add_argument("--native", action="store_true", help="disable adaptive scaling in the window")
    scale.add_argument("--adaptive", action="store_true", help="use the game's scale policy with --paced or --display")
    parser.add_argument("--latency", type=int, choices=(1, 2), help="force one or two intervals on a display")
    parser.add_argument("--svg", action="store_true", help="plot individual submissions for each scene")
    parser.add_argument("--frames", type=int, default=900)
    parser.add_argument("--warmup", type=int, default=120)
    parser.add_argument("--scenes", choices=SCENES, nargs="+", default=list(SCENES))
    args = parser.parse_args()
    if not args.app.is_file() or not 60 <= args.frames <= 4800 or not 0 <= args.warmup <= 600:
        parser.error("choose an existing executable, 60 to 4800 frames and 0 to 600 warm-up frames")
    if args.latency and not args.display:
        parser.error("--latency needs --display")
    if args.adaptive and not (args.paced or args.display):
        parser.error("--adaptive needs --paced or --display")
    if len(set(args.scenes)) != len(args.scenes):
        parser.error("do not repeat scene names")
    args.out.mkdir(parents=True, exist_ok=False)
    mode_name = "display" if args.display else "paced" if args.paced else "serial"
    report = dict(mode=mode_name, system=platform.platform(),
                  frames=args.frames, warmup=args.warmup, budget_ms=BUDGET_MS, scenes={},
                  adaptive=args.adaptive or (args.display and not args.native))
    for scene in args.scenes:
        csv = args.out / (scene + ".csv")
        cmd = command(args, scene, csv)
        with (args.out / (scene + ".log")).open("w") as output:
            run = subprocess.run(cmd, stdout=output, stderr=subprocess.STDOUT, timeout=300)
        require(not run.returncode, f"falló {scene}, consulta {output.name}")
        rows = list(read(csv))
        stats = measure(rows, args.warmup, args.frames, args.display, args.paced, args.adaptive)
        if args.svg:
            plot(csv.with_suffix(".svg"), rows[args.warmup:])
        report["scenes"][scene] = dict(command=cmd, **stats)
        detail = stats["intervals"]
        line = (f'{scene:10s}  p99 {detail["p99_ms"]:6.2f} ms   máximo {detail["worst_ms"]:6.2f} ms   '
                f'{detail["above_budget"]}/{detail["samples"]} sobre presupuesto')
        if args.display:
            print(line + f'   {stats["display_fps"]:.2f} FPS visibles   {stats["dropped"]} descartados', flush=True)
        else:
            print(line + ("   60 Hz fuera de pantalla" if args.paced else "   serie fuera de pantalla"), flush=True)
        (args.out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    if args.display and args.svg:
        (args.out / "resumen.txt").write_text(display_summary(report), encoding="utf-8")
    return 0 if all(s["passes"] for s in report["scenes"].values()) else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
