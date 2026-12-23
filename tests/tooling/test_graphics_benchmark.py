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

    def diagnostic_report(self, shadows="off"):
        modes = ["full_async", "full_sync", "away_sync"]
        if shadows == "off":
            modes += ["full_culling_sync", "away_culling_sync", "invisible_sync"]
        return {"render_diagnostics": [
            {"mode": mode, "synchronized": mode != "full_async",
             "selection_culling": 1 if "culling" in mode else 0,
             "draw_style": 3 if mode == "invisible_sync" else 0,
             "gl_vendor": "Vendor", "gl_renderer": "GPU", "gl_version": "4.6",
             "samples": [
                 {"camera_ns": 200000, "render_ns": 10000000,
                  "action_ns": 5000000, "pre_wait_ns": 0,
                  "post_wait_ns": 0 if mode == "full_async" else 2000000,
                  "action_calls": 1} for _ in range(8)]}
            for mode in modes]}

    def test_render_diagnostics_summary(self):
        rows = BENCH.summarize_render_diagnostics(self.diagnostic_report(), "off", 8)
        self.assertEqual(len(rows), 6)
        self.assertEqual(rows[1]["median_action_ms"], 5.)
        self.assertEqual(rows[1]["median_post_wait_ms"], 2.)
        self.assertEqual(rows[1]["median_outside_action_ms"], 3.)
        self.assertEqual(rows[0]["median_outside_action_ms"], 5.)
        self.assertEqual(rows[1]["median_camera_ms"], .2)
        self.assertEqual(len(BENCH.summarize_render_diagnostics(
            self.diagnostic_report("on"), "on", 8)), 3)

    def test_render_diagnostics_reject_bad_evidence(self):
        for key, value in [("action_calls", 0), ("action_ns", 11000000),
                           ("render_ns", float("nan")), ("pre_wait_ns", 1)]:
            report = self.diagnostic_report()
            report["render_diagnostics"][0]["samples"][0][key] = value
            with self.subTest(key=key):
                with self.assertRaises(ValueError):
                    BENCH.summarize_render_diagnostics(report, "off", 8)
        for key, value in [("gl_renderer", ""), ("selection_culling", 0),
                           ("synchronized", False), ("mode", "bad")]:
            report = self.diagnostic_report()
            report["render_diagnostics"][3][key] = value
            with self.subTest(key=key):
                with self.assertRaises(ValueError):
                    BENCH.summarize_render_diagnostics(report, "off", 8)
        with self.assertRaises(ValueError):
            BENCH.summarize_render_diagnostics({}, "on", 8)

    def instancing_report(self):
        report = self.report()
        report["coin_after_instancing_probe"] = True
        report["instancing_probe"] = {
            "status": "PASS", "mirror_count": 1000, "frames": 8, "surface": "parabolic",
            "width_px": 1000, "height_px": 600, "context_major": 3, "context_minor": 3,
            "context_profile": 1, "gl_vendor": "Vendor", "gl_renderer": "GPU", "gl_version": "3.3",
            "individual_draw_calls": 1000, "instanced_draw_calls": 1,
            "samples": [{"individual_ns": 2000000, "instanced_ns": 500000,
                         "visible_pixels": 100000, "different_pixels": 0,
                         "instanced_first": bool(i % 2)} for i in range(8)]}
        return report

    def test_instancing_probe(self):
        row = BENCH.summarize_instancing_probe(self.instancing_report(), 1000, 8, "parabolic")
        self.assertEqual(row["paired_median_speedup"], 4.)
        self.assertEqual(row["max_different_pixels"], 0)

    def test_instancing_probe_unavailable(self):
        report = self.instancing_report()
        report["instancing_probe"] = {"status": "UNAVAILABLE", "reason": "No context"}
        row = BENCH.summarize_instancing_probe(report, 1000, 8, "parabolic")
        self.assertEqual(row["status"], "UNAVAILABLE")
        self.assertIsNone(row["paired_median_speedup"])
        report["coin_after_instancing_probe"] = False
        with self.assertRaises(ValueError):
            BENCH.summarize_instancing_probe(report, 1000, 8, "parabolic")

    def test_instancing_probe_rejects_bad_evidence(self):
        for key, value in [("individual_ns", 0), ("instanced_ns", float("nan")),
                           ("visible_pixels", 0), ("different_pixels", 1),
                           ("instanced_first", True)]:
            report = self.instancing_report()
            report["instancing_probe"]["samples"][0][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                BENCH.summarize_instancing_probe(report, 1000, 8, "parabolic")
        for key, value in [("context_minor", 2), ("mirror_count", 1),
                           ("status", "FAIL"), ("instanced_draw_calls", 2)]:
            report = self.instancing_report()
            report["instancing_probe"][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                BENCH.summarize_instancing_probe(report, 1000, 8, "parabolic")

    def test_parabolic_fixture(self):
        source = BENCH.fixture(1000, surface="parabolic")
        self.assertIn("shape.insertSurface('Parabolic')", source)
        self.assertIn("100 + i * 0.01", source)
        self.assertNotIn("shape.insertSurface('Planar')", source)
        self.assertIn("shape.insertSurface('Planar')", BENCH.fixture(1000))
        with self.assertRaises(ValueError):
            BENCH.fixture(1000, surface="unknown")

    def test_fixture(self):
        self.assertEqual(BENCH.fixture(70000), BENCH.fixture(70000))
        self.assertNotEqual(BENCH.fixture(70000), BENCH.fixture(100000))
        self.assertIn("var n = 70000;", BENCH.fixture(70000))
        self.assertIn("tn.InsertScene(root);", BENCH.fixture(70000))


if __name__ == "__main__":
    unittest.main()
