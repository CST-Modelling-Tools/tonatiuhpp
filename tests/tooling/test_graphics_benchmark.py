"""Pure tooling tests; no GUI or timing thresholds required."""
import importlib.util
from pathlib import Path
import unittest

SCRIPT = Path(__file__).resolve().parents[2] / "scripts/performance/benchmark_graphics.py"
SPEC = importlib.util.spec_from_file_location("benchmark_graphics", SCRIPT)
BENCH = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BENCH)


class GraphicsBenchmarkTests(unittest.TestCase):
    def report(self):
        return {"status": "PASS", "mode": "graphics-benchmark", "mirror_count": 1000,
                "shadows": "on", "shadow_group_active": True, "gl_traversal_verified": True,
                "isolated_settings_verified": True, "viewport_source": "SoGLRenderAction",
                "frame_ns": [i * 1000000 for i in range(1, 21)],
                "script_execution_ns": 2000000000, "first_explicit_frame_ns": 30000000,
                "viewport_width_px": 1000, "viewport_height_px": 600}

    def test_summary(self):
        row = BENCH.summarize(self.report(), 1000, "on", 20)
        self.assertEqual(row["median_frame_ms"], 10.5)
        self.assertEqual(row["p95_frame_ms"], 19)
        self.assertAlmostEqual(row["render_calls_per_s"], 1000/10.5)
        self.assertEqual(row["script_s"], 2)

    def test_failures(self):
        for key, value in [("status", "FAIL"), ("mirror_count", 1),
                           ("shadows", "off"), ("shadow_group_active", False),
                           ("gl_traversal_verified", False), ("isolated_settings_verified", False),
                           ("frame_ns", [1]), ("frame_ns", [float("nan")]*20),
                           ("viewport_width_px", 0), ("viewport_width_px", 100),
                           ("viewport_source", "default")]:
            with self.subTest(key=key):
                report = self.report()
                report[key] = value
                with self.assertRaises(ValueError):
                    BENCH.summarize(report, 1000, "on", 20)

    def test_fixture(self):
        self.assertEqual(BENCH.fixture(70000), BENCH.fixture(70000))
        self.assertNotEqual(BENCH.fixture(70000), BENCH.fixture(100000))
        self.assertIn("var n = 70000;", BENCH.fixture(70000))
        self.assertIn("tn.InsertScene(root);", BENCH.fixture(70000))


if __name__ == "__main__":
    unittest.main()
