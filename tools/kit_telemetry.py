#!/usr/bin/env python3
"""Compare measured KIT rack input with the game's open-loop steering response.

Source and interpretation: docs/telemetry-reference.md. This is a small
reader for the v1 archive, *not* a general .mat or MATLAB object loader.
Only read the named numeric signals in the supplied format. No execution,
temporary extracted files, online access or third-party modules.
"""
import argparse
import io
import math
from pathlib import Path
import re
import struct
import subprocess
import sys
import tarfile
import zlib

SIGNALS = ("delta_stm_rad", "w_z_cor_radps", "a_y_ra_mps2", "v_x_cor_mps",
           "lat_ra_deg", "long_ra_deg")
RUN = re.compile(r"dynamic_driving_asphalt_a_(\d+)\.mat")
LIMIT = 64 << 20


def require(test, message="unexpected KIT MATLAB v5 layout"):
    if not test:
        raise ValueError(message)


def elements(buf):
    """Bounded MAT v5 tags, including the inline small-data representation."""
    pos = 0
    while pos < len(buf):
        tag, size = struct.unpack_from("<II", buf, pos)
        if tag >> 16:
            size = tag >> 16
            require(size <= 4)
            yield tag & 65535, buf[pos + 4:pos + 4 + size]
            pos += 8
        else:
            require(pos + 8 + size <= len(buf))
            yield tag, buf[pos + 8:pos + 8 + size]
            pos += 8 + ((size + 7) & ~7)
        require(pos <= len(buf))


def matrix(element, kind):
    tag, data = element
    require(tag == 14)
    parts = list(elements(data))
    require(parts[0][0] == 6 and parts[0][1][0] == kind)
    return parts


def inflate(f):
    tag, length = struct.unpack("<II", f.read(8))
    require(tag == 15 and 0 < length <= LIMIT)
    decoder = zlib.decompressobj()
    payload = decoder.decompress(f.read(length), LIMIT)
    require(decoder.eof and not decoder.unused_data and not decoder.unconsumed_tail)
    one, = elements(memoryview(payload))
    return one


def vector(cell):
    parts = matrix(cell, 6)
    tag, raw = parts[3]
    require(tag == 9 and len(parts) == 4 and len(raw) % 8 == 0)
    require(math.prod(struct.unpack("<ii", parts[1][1])) == len(raw) // 8)
    return raw.cast("d")


def read_series(f):
    header = f.read(128)
    require(header.startswith(b"MATLAB 5.0 MAT-file") and header[126:] == b"IM")
    require(sys.byteorder == "little", "little-endian host required")
    root = matrix(inflate(f), 2)
    require(root[2][1] == b"data")
    width, = struct.unpack("<I", root[3][1])
    names = root[4][1]
    count = len(root) - 5
    require(0 < width <= 64 and count in (10, 12) and len(names) == count * width)
    wrapper = matrix(inflate(f), 9)[3][1]
    require(not f.read(1) and wrapper[:4] == b"\x00\x01IM")
    owner, _ = elements(wrapper[8:])
    record = matrix(matrix(owner, 2)[5], 17)
    require(record[2][1] == b"MCOS" and record[3][1] == b"FileWrapper__")
    cells = matrix(record[4], 1)[3:]
    require(len(cells) == count * 19 + 5)
    series = {}
    clock = None
    for index, field in enumerate(root[5:]):
        name = bytes(names[index*width:(index+1)*width]).rstrip(b"\0").decode("ascii")
        obj = matrix(field, 17)
        require(obj[2][1] == b"MCOS" and obj[3][1] == b"timeseries")
        ident = struct.unpack("<6I", matrix(obj[4], 13)[3][1])
        require(ident[-2:] == (1 + index * 5, 5) and name not in series)
        base = 19 * index
        length, = vector(cells[base + 9])
        times = vector(cells[base + 11])
        values = vector(cells[base + 20])
        require(1000 <= length == len(times) == len(values) <= 900000)
        if clock is None:
            # A1 has up to 2.61 ms clock drift over the 183 s recording.
            require(all(abs(v - i / 1000) < .003 and (not i or v > times[i-1])
                        for i, v in enumerate(times)), "expected 1 kHz signal")
            clock = times
        else:
            require(times == clock, "time axes disagree")
        if name in SIGNALS or name == "v_cog_mps":
            require(all(map(math.isfinite, values)), "invalid signal " + name)
            series[name] = values
    require(all(name in series for name in SIGNALS), "incomplete measurement")
    return series


def recordings(path, wanted):
    seen = set()
    match = RUN.fullmatch(path.name)
    if match:
        run = int(match[1])
        require(not wanted or wanted == run, "run and file disagree")
        with path.open("rb") as source:
            yield run, read_series(source)
        return
    with tarfile.open(path, mode="r:") as archive:
        for item in archive:
            match = RUN.fullmatch(Path(item.name).name)
            if not match or (wanted and int(match[1]) != wanted):
                continue
            run = int(match[1])
            require(run not in seen and item.isfile() and item.size <= LIMIT)
            seen.add(run)
            with archive.extractfile(item) as source:
                yield run, read_series(source)
            if wanted:
                return
    require(seen, "no matching asphalt A drives")


def prepare(series):
    """Match the nominal 1 kHz clock to the 240 Hz tick and keep truth apart."""
    steer, yaw, ay, vx, lat, lon = (series[name] for name in SIGNALS)
    buf = io.StringIO("tick,speed_mps,rack_rad\n")
    buf.seek(0, io.SEEK_END)
    truth = []
    gps = []
    cos_lat = math.cos(math.radians(lat[0]))
    for tick in range(int(len(vx) * .24)):
        i = round(tick / .24)
        a, b = max(0, i - 50), min(len(vx), i + 51)
        v = sum(vx[a:b]) / (b - a)
        angle = math.atan(2.68 / 3 * math.tan(steer[i]))
        rack = max(-.552, min(.552, angle))
        buf.write(f"{tick},{v:.7f},{rack:.7f}\n")
        if tick % 12 or v < 4 or abs(steer[i]) >= .45:
            continue
        truth.append((tick, yaw[i], sum(ay[a:b]) / (b-a), v))
        if 200 <= i < len(lat) - 200:
            lo, hi = i - 200, i + 200
            gnss = math.hypot((lat[hi]-lat[lo])*111210, (lon[hi]-lon[lo])*111420*cos_lat) / .4
            gps.append(tuple(sum(series[key][lo:hi]) / 400 - gnss
                             for key in ("v_x_cor_mps", "v_cog_mps") if key in series))
    require(truth, "no measurable corner samples")
    return buf.getvalue().encode("ascii"), truth, gps


def measure(command, data, truth):
    replay = subprocess.run(command, input=data, stdout=subprocess.PIPE, check=True, timeout=90)
    header, *rows = replay.stdout.splitlines()
    rear = []
    if "--sensors" in command:
        require(header.endswith(b",rear_ay_mps2"), "missing rear-axle acceleration")
        rear = [float(row.rsplit(b",", 1)[1]) for row in rows]
        require(all(map(math.isfinite, rear)), "invalid rear-axle acceleration")
    errors = []
    for tick, yaw, ay, v in truth:
        row = rows[tick].split(b",")
        require(int(row[0]) == tick, "trace clock mismatch")
        # Forward differences span [tick, tick+1). Average 24 of them
        # around the same centre as the 101 measured samples at 1 kHz.
        simulated = float(row[4])
        if rear:
            span = rear[max(0, tick-12):tick+12]
            simulated = sum(span) / len(span)
        err = float(row[3])-yaw, simulated-ay, float(row[1])-v
        require(all(map(math.isfinite, err)), "invalid physics output")
        errors.append(err)
    return errors


def rms(errors):
    return math.sqrt(sum(x*x for x in errors) / len(errors))


def summarize(label, road, touring, gps):
    cols = (*zip(*road), *zip(*touring), *zip(*gps))
    print(f"{label:>7} {len(road):>6}", *(f"{rms(x):9.5f}" for x in cols), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="KIT v1 .tar archive or asphalt A .mat")
    parser.add_argument("--trace", type=Path, default=Path("build/compat/rack_trace"))
    parser.add_argument("--run", type=int, help="restrict to a single drive number")
    parser.add_argument("--sensors", action="store_true",
                        help="match the rear-axle signal and prepare moving starts")
    args = parser.parse_args()
    try:
        if args.sensors:
            print("Rear axle, 100 ms centred window, rolling starts")
        print("                 Road yaw     ay       speed   Tour yaw     ay       speed    Optical    CG")
        held = ([], [], [])
        for run, series in recordings(args.source, args.run):
            data, truth, gps = prepare(series)
            cmd = [str(args.trace.resolve()), "arco"]
            if args.sensors:
                cmd.append("--sensors")
            road = measure(cmd, data, truth)
            touring = measure(cmd + ["--touring"], data, truth)
            summarize(f"A{run}", road, touring, gps)
            if run != 3:
                held[0].extend(road)
                held[1].extend(touring)
                held[2].extend((pair[0],) for pair in gps)
        if held[0] and not args.run:
            summarize("held", *held)
    except (ValueError, IndexError, OSError, struct.error, tarfile.TarError,
            zlib.error, subprocess.SubprocessError) as error:
        parser.error(f"{args.source}: {error}")


if __name__ == "__main__":
    main()
