import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from benchmark_matrix import MODES, compare, memory_summary, sample_process, workload_order


def row(mode, repeat, ms, **kwargs):
    return dict(mirror_count=70000, shadows="on", aa_mode=mode, repeat=repeat,
                backend="opengl", qt_version="6.10.1", width_px=1103, height_px=750,
                shadow_map_size=2048, shadow_cascades=4, stable="on", frames=60,
                batch_capacity=64, median_frame_ms=ms, p95_frame_ms=ms*1.1,
                peak_sampled_rss_mib=100, peak_sampled_private_mib=None,
                skipped_begin_frame=0) | kwargs


def rows():
    return [row(mode, repeat, ms) for repeat, times in [(1, (10, 12, 14)), (2, (20, 22, 30))]
            for mode, ms in zip(MODES, times)]


class MatrixTests(unittest.TestCase):
    def test_schedule(self):
        plan = list(workload_order([1000, 70000], 3))
        self.assertEqual(len(plan), 36)
        self.assertEqual(len(set(plan)), 36)
        for shadow in ("on", "off"):
            orders = [[m for c, r, s, m in plan if c == 1000 and r == repeat and s == shadow]
                      for repeat in (1, 2, 3)]
            for position in range(3):
                self.assertEqual({o[position] for o in orders}, set(MODES))

    def test_comparison(self):
        result = {r["aa_mode"]: r for r in compare(rows())}
        self.assertAlmostEqual(result["msaa4"]["paired_median_frame_change_pct"], 15)
        self.assertAlmostEqual(result["msaa8"]["paired_median_frame_change_pct"], 45)
        self.assertEqual(result["msaa4"]["median_peak_sampled_rss_mib"], 100)
        self.assertIsNone(result["none"]["median_peak_sampled_private_mib"])

    def test_reject_incomplete_duplicate_and_mismatch(self):
        base = rows()
        for bad in (base[:-1], base + [base[0]], base[:-1] + [dict(base[-1], width_px=999)]):
            with self.assertRaises(ValueError):
                compare(bad)

    def test_memory_summary(self):
        self.assertEqual(memory_summary([{"rss_bytes": 1048576, "private_bytes": None},
                                         {"rss_bytes": 2097152, "private_bytes": 3145728}]),
                         {"memory_samples": 2, "peak_sampled_rss_mib": 2,
                          "peak_sampled_private_mib": 3})
        with self.assertRaises(ValueError):
            memory_summary([])

    def test_sample_real_child(self):
        with tempfile.TemporaryDirectory() as tmp:
            case = Path(tmp)
            data = sample_process([sys.executable, "-c", "import time; time.sleep(0.35)"],
                                  case, timeout=5, interval=0.05)
            self.assertGreater(data["memory_samples"], 0)
            self.assertGreater(data["peak_sampled_rss_mib"], 0)
            self.assertTrue((case / "memory.csv").exists())

    def test_timeout_and_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            case = Path(tmp)
            with self.assertRaises(subprocess.TimeoutExpired):
                sample_process([sys.executable, "-c", "import time; time.sleep(10)"],
                               case, timeout=0.2, interval=0.05)
            with self.assertRaises(subprocess.CalledProcessError):
                sample_process([sys.executable, "-c", "raise SystemExit(4)"],
                               case, timeout=5, interval=0.05)


if __name__ == "__main__":
    unittest.main()
