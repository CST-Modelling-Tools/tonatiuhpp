import unittest
from benchmark import summarize


class ReportTests(unittest.TestCase):
    def setUp(self):
        self.report = dict(schema="tonatiuhpp.quick3d-prototype.v1", status="PASS",
                           mirror_count=1000, shadows_requested=False, backend="d3d11",
                           qt_version="6.10.1", pick_verified=True, warmup_intervals=30,
                           frame_ns=[10000000, 20000000, 30000000, 40000000],
                           instance_bytes=80000, table_construction_ms=1,
                           first_swap_ms=100, width_px=1103, height_px=750)

    def test_summary(self):
        row = summarize(self.report, 1000, "off", 4, 30, "auto")
        self.assertEqual(row["median_frame_ms"], 25)
        self.assertEqual(row["p95_frame_ms"], 40)
        self.assertEqual(row["swaps_per_s"], 40)

    def test_reject_invalid(self):
        for key, v in (("pick_verified", False), ("shadows_requested", True),
                       ("backend", "unsupported-1"), ("frame_ns", [1, 2, 3, 0]),
                       ("frame_ns", [1, 2, 3, float("nan")]),
                       ("mirror_count", 70000), ("width_px", 1)):
            with self.subTest(key=key, v=v):
                report = dict(self.report)
                report[key] = v
                with self.assertRaises(ValueError):
                    summarize(report, 1000, "off", 4, 30, "auto")

    def test_reject_backend_mismatch(self):
        with self.assertRaises(ValueError):
            summarize(self.report, 1000, "off", 4, 30, "opengl")


if __name__ == "__main__":
    unittest.main()
