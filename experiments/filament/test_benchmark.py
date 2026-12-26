import unittest
from benchmark import AA_MODES, summarize


class ReportTests(unittest.TestCase):
    def setUp(self):
        self.report = dict(schema="tonatiuhpp.filament-prototype.v2", status="PASS",
                           aa_mode="none", aa_configured=True, msaa_configured_samples=1,
                           fxaa_enabled=False, taa_enabled=False, post_processing=False,
                           mirror_count=1000, shadows_requested=True, shadowing_enabled=True,
                           backend="opengl", qt_version="6.10.1", sdk_target="v1.82.0",
                           cpu_pick_verified=True, warmup_intervals=30,
                           frame_ns=[10000000, 20000000, 30000000, 40000000],
                           matrix_payload_bytes=64000, assembly_ms=1, first_submit_ms=100,
                           width_px=1103, height_px=750, shadow_map_size=2048,
                           shadow_cascades=4, stable_shadows=True,
                           batch_capacity=64, batch_count=16, skipped_begin_frame=2)

    def verify(self, report, backend="auto", aa="none"):
        return summarize(report, 1000, "on", 4, 30, backend, 2048, 4, "on", aa)

    def test_summary(self):
        row = self.verify(self.report)
        self.assertEqual(row["median_frame_ms"], 25)
        self.assertEqual(row["p95_frame_ms"], 40)
        self.assertEqual(row["submissions_per_s"], 40)
        self.assertEqual(row["skipped_begin_frame"], 2)

    def test_reject_invalid(self):
        for key, value in (("shadowing_enabled", False), ("cpu_pick_verified", False),
                           ("backend", "unsupported"), ("shadow_map_size", 1024),
                           ("matrix_payload_bytes", 63999), ("batch_count", 1),
                           ("batch_capacity", 0), ("skipped_begin_frame", -1),
                           ("frame_ns", [1, 2, 3, 0]), ("frame_ns", [1, 2, 3, float("nan")]),
                           ("mirror_count", 70000), ("width_px", 1)):
            with self.subTest(key=key):
                report = dict(self.report)
                report[key] = value
                with self.assertRaises(ValueError):
                    self.verify(report)

    def test_each_aa_mode(self):
        for aa in AA_MODES:
            with self.subTest(aa=aa):
                report = dict(self.report, aa_mode=aa,
                              msaa_configured_samples={"msaa4": 4, "msaa8": 8}.get(aa, 1),
                              fxaa_enabled=aa == "fxaa", taa_enabled=aa == "taa",
                              post_processing=aa in {"post", "fxaa", "taa"})
                row = self.verify(report, aa=aa)
                self.assertEqual(row["aa_mode"], aa)
                self.assertEqual(row["msaa_configured_samples"], report["msaa_configured_samples"])

    def test_reject_aa_mismatch(self):
        for key, value in (("aa_mode", "msaa8"), ("aa_configured", False),
                           ("msaa_configured_samples", 4), ("msaa_configured_samples", True),
                           ("fxaa_enabled", True), ("taa_enabled", True),
                           ("post_processing", True), ("schema", "tonatiuhpp.filament-prototype.v1")):
            with self.subTest(key=key):
                with self.assertRaises(ValueError):
                    self.verify(dict(self.report, **{key: value}))
        with self.assertRaises(ValueError):
            self.verify(self.report, aa="invalid")

    def test_reject_backend_mismatch(self):
        with self.assertRaises(ValueError):
            self.verify(self.report, "vulkan")


if __name__ == "__main__":
    unittest.main()
