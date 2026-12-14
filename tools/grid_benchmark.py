#!/usr/bin/env python3
"""Paired, fixed-input tests of rival rendering on a real Metal 4 device.

Every repetition exchanges A/B order. Each scene starts a fresh process.
No presentation is measured. Reported GPU durations include overlapped work.
"""
import argparse
import math
from pathlib import Path
import statistics
import subprocess

from medir import read, require, verify_matching

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "build/release/Autodromo.app/Contents/MacOS/Autodromo"
SCENES = {"grid": 4, "raidillon": 32}
ORDERS = ("full", "lod")


def summarize(rows):
    def median(field):
        return statistics.median(r[field] for r in rows)

    durations = sorted(r["gpu_ms"] for r in rows)
    return (
        median("gpu_ms"), durations[math.ceil(.95 * len(rows)) - 1], median("encode_cpu_ms"),
        median("physics_ms"), median("rival_triangles"), median("triangles_all"),
        median("metal_allocated_mib")
    )


def run(args, scene, n, setting):
    path = args.dest / f"{scene}-{n+1}-{setting}.csv"
    if not args.read:
        cmd = [args.exe, "--benchmark", str(args.frames), "--warmup", str(args.warmup),
               "--size", args.size, "--track", "spa", "--car", "filo", "--race",
               "--laps", "1", "--at", str(SCENES[scene]), "--no-hints", "--mute", "--csv", path]
        if args.profile:
            cmd.append("--profile-gpu")
        if args.mixed:
            cmd.append("--mixed-grid")
        if setting == "full":
            cmd.append("--full-grid")
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    rows = list(read(path))
    require(len(rows) == args.frames + args.warmup, f"Unexpected sample count in {path}")
    require(all(r["race_phase"] == 2 and r["car"] == 2 and r["circuit"] == 2 and
                r["mixed_grid"] == args.mixed and r["full_grid"] == (setting == "full") and
                r["physics_steps"] == 4 and r["gpu_ms"] > 0 and r["target_time_s"] == 0 and
                r["presented_time_s"] < 0 and r["msaa"] == 4 and
                ("gpu_hz" in r) == args.profile and
                f"{int(r['output_w'])}x{int(r['output_h'])}" == args.size for r in rows),
            f"Unexpected configuration in {path}")
    require(abs(rows[0]["simulation_s"] - SCENES[scene] - 1/60) < .001, f"Wrong starting time in {path}")
    measured = rows[args.warmup:]
    result = summarize(measured)
    state = "/".join(sorted(set(r["thermal"] for r in measured)))
    print(f"{path.name:24} " + " ".join(f"{v:10.3f}" for v in result) + "  " + state, flush=True)
    return path, rows, result


def benchmark(args):
    require(args.repeats >= 1 and args.frames > 0 and args.warmup >= 0, "Invalid run length")
    if not args.read:
        args.dest.mkdir(exist_ok=True, parents=True)
    print("Offscreen only. Columns are median GPU, p95 GPU, CPU encode, physics (ms), "
          "rival triangles, all triangles, Metal MiB and thermal states.")
    for scene in SCENES:
        data = {case: [] for case in ORDERS}
        for n in range(args.repeats):
            pair = {}
            for setting in (ORDERS if n % 2 == 0 else ORDERS[::-1]):
                path, rows, result = run(args, scene, n, setting)
                pair[setting] = path, rows
                data[setting].append(result)
            verify_matching(pair["lod"][1], pair["full"][0])
        print(f"{scene} | medians across {args.repeats} runs")
        for setting, runs in data.items():
            print(f"{setting:24} " + " ".join(f"{statistics.median(col):10.3f}" for col in zip(*runs)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dest", type=Path, help="Folder for local CSV files under build/")
    parser.add_argument("--exe", type=Path, default=APP)
    parser.add_argument("--size", default="1920x1080")
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--frames", type=int, default=300)
    parser.add_argument("--warmup", type=int, default=60)
    parser.add_argument("--mixed", action="store_true", help="Use a mixed field in both runs")
    parser.add_argument("--profile", action="store_true", help="Enable per-stage GPU timestamps")
    parser.add_argument("--read", action="store_true", help="Recompute statistics from existing CSV files")
    benchmark(parser.parse_args())
