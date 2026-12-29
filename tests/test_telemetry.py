"""Interpolation and input validation for the independent Spa comparisons."""
import math
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from compare_lap import LENGTH, GT_GATES, compare, compare_gt, timing_splits


class SpaAnalysis(unittest.TestCase):
    def setUp(self):
        self.trace = [(160*i/1500, 155+90*math.cos(i*.013), float(i % 53 == 0), LENGTH*i/1500)
                      for i in range(1501)]

    def test_timing_loops(self):
        splits = timing_splits(self.trace)
        gates = (0., *GT_GATES)
        for i, t in enumerate(splits):
            self.assertAlmostEqual(160*(gates[i + 1]-gates[i])/LENGTH, t, places=9)
        self.assertAlmostEqual(sum(splits), 160, places=10)
        result = compare_gt(self.trace)
        self.assertEqual(result["simulation_seconds"], 160.)
        self.assertEqual([ref["seconds"] for ref in result["reference"]], [139.390, 139.757])
        self.assertEqual([ref["delta_seconds"] for ref in result["reference"]], [20.610, 20.243])

    def test_time_origin_and_coverage(self):
        cases = [(0, (0, 145, .1, 1)), (1, (0, 145, .1, .1)),
                 (1, (1.4, 145, .3, 5)), (-1, (160, 145, .1, 7000)),
                 (130, (13.8, 145, 1.2, 607)), (130, (13.8, 145, .5, 600))]
        for i, replacement in cases:
            rows = self.trace.copy()
            rows[i] = replacement
            with self.subTest(change=replacement), self.assertRaises(ValueError):
                compare_gt(rows)
        with self.assertRaises(ValueError):
            compare_gt([(t, speed, b, None) for t, speed, b, x in self.trace])
        for i in range(4):
            rows = self.trace.copy()
            row = list(rows[0])
            row[i] = float("nan")
            rows[0] = tuple(row)
            with self.subTest(column=i), self.assertRaises(ValueError):
                compare_gt(rows)

    def test_bathurst(self):
        trace = [(t, v, b, d*6213/LENGTH) for t,v,b,d in self.trace]
        with self.assertRaises(ValueError):
            compare_gt(trace)
        with self.assertRaises(ValueError):
            compare_gt(self.trace, bathurst=True)
        result = compare_gt(trace, bathurst=True)
        self.assertEqual(result["gate_metres"], (2414., 3939., 6213.))
        self.assertEqual([r["seconds"] for r in result["reference"]], [122.700, 123.524])
        self.assertEqual([r["delta_seconds"] for r in result["reference"]], [37.300, 36.476])

    def test_identical_logger(self):
        result = compare(self.trace, self.trace)
        self.assertEqual(result["speed_mae_kmh"], 0)
        self.assertEqual(result["speed_correlation"], 1)
        self.assertEqual(result["reference_origin_offset_m"], 0)
        self.assertEqual(len(result["corners"]), 5)
        for c in result["corners"]:
            self.assertEqual(c["speed_min_position_delta_m"], 0)

    def test_flat_trace(self):
        constant = [(t, 175, 0, d) for t, v, b, d in self.trace]
        with self.assertRaisesRegex(ValueError, "variation"):
            compare(constant, self.trace)


if __name__ == "__main__":
    unittest.main()
