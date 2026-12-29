"""Cross-check the simulated Spa and Mount Panorama laps against recorded times.

All inputs are local. Pass a CSV with time_s, speed_kmh, brake (0..1)
and optional distance_m or the OpenF1 car_data file for the example below.
Use --lmgt3 (Spa) or --bathurst with one simulated lap to check sector times.
The measurements describe the whole car and driver combination.
"""
import argparse
import bisect
import csv
import datetime
import json
import math
from pathlib import Path
import statistics

LENGTH = 7004.0
# These correspond to the principal heavy braking zones in MountPanorama.cpp.
CORNERS = [(232, "La Source"), (2286, "Les Combes"), (2915, "Bruxelles"),
           (4375, "Fagnes"), (6600, "Bus Stop")]


def load_openf1(path, lap):
    reference = json.loads(lap.read_text())
    if isinstance(reference, list):
        reference = next(r for r in reference if r["lap_number"] == 33)
    if reference["session_key"] != 9574 or reference["driver_number"] != 44:
        raise ValueError("Expected Spa 2024 session 9574, car 44")
    date = datetime.datetime.fromisoformat
    start = date(reference["date_start"])
    length = reference["lap_duration"]
    raw = []
    for row in json.loads(path.read_text()):
        if (row["driver_number"], row["session_key"]) != (44, 9574):
            raise ValueError("Mixed drivers or sessions")
        elapsed = (date(row["date"]) - start).total_seconds()
        raw.append((elapsed, float(row["speed"]), float(row["brake"] > 0), None))
    raw.sort()
    t = [p[0] for p in raw]
    if not t or t[0] > 0 or t[-1] < length or max(b-a for a, b in zip(t, t[1:])) > 1.25:
        raise ValueError("Recording does not cover the flying lap")

    def at(when):
        i = max(1, bisect.bisect_left(t, when))
        a, b = raw[i-1], raw[i]
        v = a[1] + (b[1]-a[1]) * (when-a[0]) / (b[0]-a[0])
        return when, v, a[2], None

    return [at(0)] + [p for p in raw if 0 < p[0] < length] + [at(length)]


def load_csv(path):
    with path.open() as fh:
        return [(float(r["time_s"]), float(r["speed_kmh"]), float(r["brake"]),
                 float(r["distance_m"]) if r.get("distance_m") else None)
                for r in csv.DictReader(fh)]


def prepare(rows, course=LENGTH):
    if len(rows) < 100 or rows[0][0] != 0:
        raise ValueError("Provide a full flying lap, timed from zero")
    distance = [0]
    for i, (t, speed, brake, position) in enumerate(rows):
        if not (math.isfinite(t) and 0 <= speed < 550 and 0 <= brake <= 1):
            raise ValueError("Invalid telemetry")
        if not i:
            if position is not None and position != 0:
                raise ValueError("Lap must begin at zero distance")
            continue
        dt = t - rows[i-1][0]
        if not 0 < dt <= 1.25:
            raise ValueError("Timing gap")
        if position is None:
            position = distance[-1] + (speed+rows[i-1][1]) * dt / 7.2
        if not math.isfinite(position) or position < distance[-1]:
            raise ValueError("Invalid distance")
        distance.append(position)
    if abs(distance[-1]-course) > .05 * course:
        raise ValueError("Lap length differs from the selected circuit by more than 5%")
    scale = course/distance[-1]
    data = [(d*scale, row[1], row[2]) for d, row in zip(distance, rows)]
    return data, distance[-1]


def interpolated(data):
    x = [p[0] for p in data]
    samples = []
    for d in range(1, int(LENGTH), 5):
        i = bisect.bisect_left(x, d)
        a, b = data[i-1], data[i]
        samples.append(a[1]+(b[1]-a[1])*(d-a[0])/(b[0]-a[0]))
    return samples


def compare(actual, simulated, align=False):
    ref, length = prepare(actual)
    sim, _ = prepare(simulated)
    # Align one clearly identifiable landmark to the surveyed hairpin,
    # independently of the simulated speed trace. Leave the other four
    # corners untouched. Preserve the offset in the report.
    offset = 0.
    if align:
        slow = min((p for p in ref if 100 < p[0] < 520), key=lambda p: p[1])
        offset = slow[0] - CORNERS[0][0]
        ref = sorted(((d-offset) % LENGTH, v, br) for d, v, br in ref)
        ref = [(ref[-1][0]-LENGTH, *ref[-1][1:])] + ref + [(ref[0][0]+LENGTH, *ref[0][1:])]
    a, b = interpolated(ref), interpolated(sim)
    avga, avgb = statistics.mean(a), statistics.mean(b)
    cov = sum((x-avga)*(y-avgb) for x, y in zip(a, b))
    denom = math.sqrt(sum((x-avga)**2 for x in a)*sum((y-avgb)**2 for y in b))
    if not denom:
        raise ValueError("No speed variation")
    result = dict(reference_origin_offset_m=round(offset, 1),
                  reference_seconds=actual[-1][0], simulation_seconds=simulated[-1][0],
                  reference_samples=len(actual),
                  reference_max_gap_s=round(max(b[0]-a[0] for a,b in zip(actual,actual[1:])),3),
                  reference_length_m=round(length, 1),
                  speed_correlation=round(cov/denom, 3),
                  speed_mae_kmh=round(statistics.mean(abs(x-y) for x, y in zip(a, b)), 2),
                  corners=[])
    for apex, name in CORNERS:
        def marks(data):
            slow = min((p for p in data if abs(p[0]-apex) <= 115), key=lambda p: p[1])
            entry = next((p[0] for p in data if apex-280 < p[0] < slow[0] and p[2] > .15), None)
            return slow, entry
        real, brake = marks(ref)
        model, model_brake = marks(sim)
        result["corners"].append(dict(name=name, reference_min_kmh=round(real[1], 1),
                                      simulation_min_kmh=round(model[1], 1),
                                      speed_min_position_delta_m=round(model[0]-real[0], 1),
                                      brake_delta_m=None if brake is None or model_brake is None
                                      else round(model_brake-brake, 1)))
    return result


# FIA WEC, 9 May 2025, LMGT3 qualifying, 23_Analysis. Full laps of
# the two Mustangs, one per car. Event briefing
# document 7 gives the intermediate distances. The 122 m start offset
# concerns a grid start, not the timing line on a flying lap.
GT_GATES = (2243.5, 5112.7, LENGTH)
GT_LAPS = ((88, 3, (39.852, 63.821, 35.717)), (77, 6, (39.707, 64.340, 35.710)))


# Intercontinental GT Challenge, Bathurst 12 Hour practice 7, 1 Feb 2025.
# Sector starts follow the reconstructed control line and game timing gates.
# Use whole laps to compare independently of intermediate loop positioning.
BATHURST_GATES = (2414., 3939., 6213.)
BATHURST_LAPS = ((222, 23, (50.297, 31.528, 40.875)), (77, 25, (50.617, 31.791, 41.116)))


def timing_splits(rows, gates=GT_GATES):
    prepare(rows, gates[-1])
    x = [r[3] for r in rows]
    if None in x or abs(x[-1] - gates[-1]) > .2:
        raise ValueError("Sector check requires surveyed distance in metres")
    if any(b < a for a, b in zip(x, x[1:])):
        raise ValueError("Reversed course position")
    crossings = [0.]
    for gate in gates[:-1]:
        i = bisect.bisect_left(x, gate)
        t = (gate - x[i-1]) / (x[i] - x[i-1])
        crossings.append(rows[i-1][0] + t * (rows[i][0] - rows[i-1][0]))
    crossings.append(rows[-1][0])
    return tuple(b - a for a, b in zip(crossings, crossings[1:]))


def compare_gt(simulated, bathurst=False):
    gates, laps = (BATHURST_GATES, BATHURST_LAPS) if bathurst else (GT_GATES, GT_LAPS)
    sectors = timing_splits(simulated, gates)
    result = dict(circuit="Mount Panorama" if bathurst else "Spa-Francorchamps",
                  session="Bathurst 12 Hour 2025, practice 7" if bathurst else "WEC 2025, LMGT3 qualifying",
                  simulation_seconds=round(sum(sectors), 4),
                  sector_seconds=[round(x, 4) for x in sectors],
                  gate_metres=gates,
                  simulation_peak_kmh=round(max(row[1] for row in simulated), 2),
                  reference=[])
    for car, lap, measured in laps:
        delta = [a - b for a, b in zip(sectors, measured)]
        result["reference"].append(dict(
            car=car, lap=lap, seconds=round(sum(measured), 3), sector_seconds=measured,
            delta_seconds=round(sum(delta), 4), delta_percent=round(100 * sum(delta) / sum(measured), 2),
            sector_delta_seconds=[round(d, 4) for d in delta],
            sector_error_percent=[round(100 * d / t, 2) for d, t in zip(delta, measured)],
            largest_absolute_gap=1 + max(range(len(delta)), key=lambda i: abs(delta[i]))))
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("reference", type=Path, nargs="?")
    p.add_argument("simulation", type=Path)
    p.add_argument("--openf1-laps", type=Path)
    p.add_argument("--align-source", action="store_true")
    venue = p.add_mutually_exclusive_group()
    venue.add_argument("--lmgt3", action="store_true", help="compare sector times to two GT laps at Spa")
    venue.add_argument("--bathurst", action="store_true", help="compare sector times to two GT laps at Mount Panorama")
    args = p.parse_args()
    if args.lmgt3 or args.bathurst:
        if args.reference or args.openf1_laps or args.align_source:
            p.error("sector timing uses only a simulated lap, with no distance shift")
        result = compare_gt(load_csv(args.simulation), args.bathurst)
    else:
        if not args.reference:
            p.error("provide a reference logger file or use --lmgt3")
        ref = load_openf1(args.reference, args.openf1_laps) if args.openf1_laps else load_csv(args.reference)
        result = compare(ref, load_csv(args.simulation), args.align_source)
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
