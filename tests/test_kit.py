"""Synthetic KIT-style timing, sign conventions and rack replay boundaries."""
import io
import math
from pathlib import Path
import struct
import subprocess
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import kit_telemetry as kit

TRACE = None


def chunk(t, body):
    return struct.pack("<II", t, len(body)) + body + bytes(-len(body) % 8)


def matrix(kind, *elements):
    return chunk(14, chunk(6, struct.pack("<II", kind, 0)) + b"".join(elements))


def vector(values):
    return matrix(6, chunk(5, struct.pack("<ii", len(values), 1)), chunk(1, b""),
                  chunk(9, struct.pack(f"<{len(values)}d", *values)))


def fixture(bad_time=False):
    # Deliberately permute channels. Avoid relying on ordering or a CG series.
    names = list(reversed(kit.SIGNALS)) + ["A", "B", "C", "D"]
    pad = chunk(1, b"")
    props = [pad] * (19 * len(names) + 5)
    refs = []
    n = 3000
    for index, name in enumerate(names):
        ident = struct.pack("<6I", 0xdd000000, 2, 1, 1, 1 + index*5, 5)
        refs.append(matrix(17, pad, chunk(1, b"MCOS"), chunk(1, b"timeseries"),
                           matrix(13, pad, pad, chunk(6, ident))))
        base = 19 * index
        props[base + 9] = vector([float(n)])
        props[base + 11] = vector([i/1000 + (.0002 if bad_time and index == 2 else 0.)
                                   for i in range(n)])
        value = {"v_x_cor_mps": 8., "delta_stm_rad": .1, "w_z_cor_radps": .27,
                 "a_y_ra_mps2": 2.2}.get(name, 0.)
        props[base + 20] = vector([value] * n)
    packed = b"".join(name.encode("ascii").ljust(16, b"\0") for name in names)
    root = matrix(2, pad, chunk(1, b"data"), struct.pack("<II", (4 << 16) | 5, 16),
                  chunk(1, packed), *refs)
    record = matrix(17, pad, chunk(1, b"MCOS"), chunk(1, b"FileWrapper__"),
                    matrix(1, pad, pad, *props))
    owner = matrix(2, pad, pad, pad, pad, record)
    wrapper = matrix(9, pad, pad, chunk(2, b"\0\1IM" + bytes(4) + owner + pad))
    buf = b"MATLAB 5.0 MAT-file".ljust(126, b" ") + b"IM"
    for entry in (root, wrapper):
        payload = zlib.compress(entry)
        buf += struct.pack("<II", 15, len(payload)) + payload
    return io.BytesIO(buf)


class Input(unittest.TestCase):
    def test_mat(self):
        series = kit.read_series(fixture())
        data, truth, gps = kit.prepare(series)
        rows = data.splitlines()
        self.assertEqual(len(rows), 721)
        self.assertEqual(rows[0], b"tick,speed_mps,rack_rad")
        self.assertEqual(len(truth), 60)
        self.assertEqual(truth[-1][0], 708)
        self.assertAlmostEqual(truth[0][2], 2.2)
        self.assertEqual(gps[10], (8.,))
        self.assertAlmostEqual(float(rows[5].split(b",")[2]), math.atan(2.68/3*math.tan(.1)))
        # Target rate and lateral acceleration must never become control inputs.
        series["w_z_cor_radps"] = series["a_y_ra_mps2"] = [-1.] * 3000
        self.assertEqual(kit.prepare(series)[0], data)
        self.assertNotEqual(kit.prepare(series)[1], truth)

    def test_invalid(self):
        with self.assertRaises(ValueError):
            kit.read_series(fixture(True))
        with self.assertRaises(ValueError):
            kit.read_series(io.BytesIO(fixture().getvalue()[:-50]))
        with self.assertRaises(ValueError):
            list(kit.elements(struct.pack("<II", 0x00050002, 0)))
        with self.assertRaises(ValueError):
            list(kit.elements(struct.pack("<II", 9, 1 << 30)))

    def test_axle_sensor(self):
        if not TRACE:
            self.skipTest("pass a rack_trace executable to exercise the simulation")
        trace = ("tick,speed_mps,rack_rad\n" + "".join(
            f"{i},9.,{0 if i < 240 else .09}\n" for i in range(1440))).encode("ascii")
        cmd = [TRACE, "arco", "--sensors"]
        replay = subprocess.run(cmd, input=trace, capture_output=True, check=True)
        header, *rows = replay.stdout.splitlines()
        self.assertTrue(header.endswith(b",rear_ay_mps2"))
        self.assertEqual(len(rows), 1440)
        data = [list(map(float, row.split(b","))) for row in rows]
        self.assertAlmostEqual(data[0][1], 9., delta=.02)
        self.assertAlmostEqual(data[0][-1], 0., delta=.01)
        # During initial yaw acceleration, the rear sensor can see the
        # opposite sign. In a steady turn the reading approaches v * r.
        self.assertLess(data[247][-1], -.2)
        self.assertGreater(data[247][4], .2)
        self.assertAlmostEqual(data[1200][-1], data[1200][1]*data[1200][3], delta=.015)
        truth = [(i, 0., 0., 0.) for i in (0, 249, 700, 1439)]
        result = kit.measure(cmd, trace, truth)
        for (tick, *_), (_, ay, _) in zip(truth, result):
            sample = data[max(0, tick - 12):tick + 12]
            self.assertAlmostEqual(ay, sum(v[-1] for v in sample)/len(sample))
        right = kit.measure(cmd, trace.replace(b",0.09", b",-0.09"), truth)
        for left, mirrored in zip(result, right):
            self.assertAlmostEqual(left[1], -mirrored[1], delta=.015)
        stopped, = kit.measure(cmd[:-1], trace, [truth[0]])
        self.assertEqual(stopped[2], 0.)
        self.assertNotEqual(subprocess.run(cmd + ["--sensors"], input=trace, capture_output=True).returncode, 0)
        self.assertNotEqual(subprocess.run(cmd + ["--other"], input=trace, capture_output=True).returncode, 0)

    def test_simulation(self):
        if not TRACE:
            self.skipTest("pass a rack_trace executable to exercise the simulation")
        lines = ["tick,speed_mps,rack_rad"]
        for tick in range(1920):
            steer = 0. if tick < 960 else .095
            lines.append(f"{tick},{min(10.,tick/80)},{steer}")
        data = ("\n".join(lines) + "\n").encode("ascii")
        command = [TRACE, "arco"]
        truth = [(1919, 0., 0., 0.)]
        left, = kit.measure(command, data, truth)
        right, = kit.measure(command, data.replace(b",0.095", b",-0.095"), truth)
        touring, = kit.measure(command + ["--touring"], data, truth)
        self.assertGreater(left[0], .2)
        self.assertGreater(touring[0], .2)
        self.assertGreater(left[1], 2.)
        self.assertAlmostEqual(left[2], 10., delta=.03)
        self.assertAlmostEqual(right[0], -left[0], delta=.003)
        self.assertAlmostEqual(right[1], -left[1], delta=.03)
        self.assertGreater(abs(touring[1] - left[1]), .01)
        reverse = ("tick,speed_mps,rack_rad\n" + "".join(
            f"{i},{max(-3., -i/192)},0.\n" for i in range(1440))).encode("ascii")
        backing, = kit.measure(command, reverse, [(1439, 0., 0., 0.)])
        self.assertAlmostEqual(backing[2], -3., delta=.02)
        for invalid in [data[:90], data.replace(b"12,", b"13,", 1),
                        data.replace(b",0.095", b",nan", 1), data + b"1920,1,0.7\n"]:
            self.assertNotEqual(subprocess.run(command, input=invalid, capture_output=True).returncode, 0)


if __name__ == "__main__":
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_file():
        TRACE = sys.argv.pop(1)
    unittest.main()
