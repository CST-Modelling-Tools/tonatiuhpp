import csv
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import test_benchmark
from validate_backends import check_report, default_backends, plan_cases, run_validation


class BackendTests(unittest.TestCase):
    def test_platform_plans(self):
        self.assertEqual(default_backends("Windows"), ("auto", "opengl", "vulkan"))
        self.assertEqual(default_backends("Linux"), ("auto", "opengl", "vulkan"))
        self.assertEqual(default_backends("Darwin"), ("auto", "metal"))
        with self.assertRaises(ValueError):
            default_backends("Other")
        plan = list(plan_cases(default_backends("Windows"), [1000, 70000]))
        self.assertEqual(len(plan), 24)
        self.assertEqual(len(set(plan)), 24)

    def test_resolved_backend(self):
        fixture = test_benchmark.ReportTests()
        fixture.setUp()
        report = fixture.report
        check_report(report, "auto", "Windows", 1000, "none", "on", 4, 30)
        with self.assertRaises(ValueError):
            check_report(report, "vulkan", "Windows", 1000, "none", "on", 4, 30)
        with self.assertRaises(ValueError):
            check_report(report, "auto", "Darwin", 1000, "none", "on", 4, 30)

    def test_independent_failures_and_evidence(self):
        def execute(exe, case, system, backend, count, aa, shadows, frames, warmup, timeout):
            if backend == "vulkan":
                raise subprocess.CalledProcessError(2, ["fake"])
            return dict(backend="opengl", qt_version="6.10.1", width_px=1103,
                        height_px=750, median_frame_ms=10, p95_frame_ms=12,
                        peak_sampled_rss_mib=100)

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exe = root / "fake"
            exe.write_bytes(b"exe")
            (root / "heliostat.filamat").write_bytes(b"material")
            destination = root / "evidence"
            with patch("validate_backends.execute_case", side_effect=execute):
                result = run_validation(exe, destination, "Windows", ["vulkan", "opengl"],
                                        [1000], 15, 10, 5)
            self.assertEqual(result, 1)
            with (destination / "backend-validation.csv").open(newline="", encoding="utf-8") as file:
                rows = list(csv.DictReader(file))
            self.assertEqual(len(rows), 8)
            self.assertEqual([r["configuration_status"] for r in rows], ["FAIL"]*4 + ["PASS"]*4)
            self.assertTrue(all(r["visual_status"] == "NOT_ASSESSED" for r in rows))
            completion = json.loads((destination / "completed.json").read_text())
            self.assertEqual(completion["configuration_passed"], 4)
            self.assertEqual(completion["configuration_failed"], 4)


if __name__ == "__main__":
    unittest.main()
