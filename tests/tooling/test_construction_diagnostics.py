"""Pure tooling checks; native driver must additionally be smoke tested."""
import csv
from pathlib import Path
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parents[2] / "scripts/performance"
sys.path.insert(0, str(SCRIPTS))
import benchmark_graphics as bench
import diagnose_construction as diag


class ConstructionDiagnosticsTests(unittest.TestCase):
    def test_fixture_instrumentation_is_opt_in(self):
        normal = bench.fixture(10000)
        diagnostic = bench.fixture(10000, True)
        self.assertNotIn("constructionCheckpoint", normal)
        self.assertIn("constructionCheckpoint('detached_progress', i + 1);", diagnostic)
        self.assertIn("tn.InsertScene(root);", diagnostic)
        self.assertIn("constructionCheckpoint('insert_begin', n);", diagnostic)
        self.assertIn("constructionCheckpoint('insert_end', n);", diagnostic)
        self.assertIn("constructionCheckpoint('print_begin', n);", diagnostic)
        self.assertIn("constructionCheckpoint('print_end', n);", diagnostic)

    def test_checkpoint_validation(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            (folder / "field.tnhpps").write_text(bench.fixture(5000, True))
            stages = [("detached_begin", 0, 0), ("detached_progress", 5000, 20),
                      ("detached_end", 5000, 21), ("clear_begin", 5000, 22),
                      ("clear_end", 5000, 25), ("insert_begin", 5000, 26),
                      ("insert_end", 5000, 35), ("print_begin", 5000, 36),
                      ("print_end", 5000, 80)]
            for i, stage in enumerate(stages, 1):
                with (folder / f"construction-progress-{i}.csv").open("w", newline="") as file:
                    writer = csv.writer(file)
                    writer.writerow(["stage", "completed", "elapsed_ms"])
                    writer.writerow(stage)
            (folder / "stderr.txt").write_text(
                "construction_batch: script_insert_material calls=5000 cumulative_ns=1\n"
                "construction_phase: script_insert_document end elapsed_ns=1000000\n")
            row = diag.collect(folder, 5000, "gui")
            self.assertAlmostEqual(row["detached_s"], .021)
            self.assertAlmostEqual(row["insert_s"], .009)
            self.assertAlmostEqual(row["print_s"], .044)
            original_stderr = (folder / "stderr.txt").read_text()
            (folder / "stderr.txt").write_text("")
            self.assertEqual(diag.collect(folder, 5000, "gui"), row)
            (folder / "stderr.txt").write_text(original_stderr)
            with self.assertRaisesRegex(ValueError, "Missing Coin sensor diagnostics"):
                diag.collect(folder, 5000, "gui", require_coin_timing=True)
            with (folder / "stderr.txt").open("a") as stream:
                for label in ("coin_delay_insert", "coin_delay_pass", "coin_delay_callback"):
                    stream.write(f"construction_batch: {label} calls=1 cumulative_ns=100\n")
            with self.assertRaisesRegex(ValueError, "Missing GUI print event timing"):
                diag.collect(folder, 5000, "gui", require_coin_timing=True)
            with (folder / "stderr.txt").open("a") as stream:
                stream.write("construction_phase: gui_print_events end elapsed_ns=100\n")
            diag.collect(folder, 5000, "gui", require_coin_timing=True)
            with self.assertRaisesRegex(ValueError, "Missing GUI print event window"):
                diag.collect(folder, 5000, "gui", require_gui_event_timing=True)
            with (folder / "stderr.txt").open("a") as stream:
                stream.write(
                    "construction_event_window: gui_print_events elapsed_ns=100 calls=1 exclusive_ns=90\n"
                    "construction_event: gui_print_events category=paint calls=1 inclusive_ns=90 exclusive_ns=90 max_ns=90 max_type=12 max_receiver=QWidget\n"
                    "construction_redraw: gui_print_events calls=1 cumulative_ns=80 first_ns=80 max_ns=80 outside_event_ns=0\n")
            with self.assertRaisesRegex(ValueError, "No actual SoQt redraw measured"):
                diag.collect(folder, 5000, "gui", require_gui_event_timing=True)
            with (folder / "stderr.txt").open("a") as stream:
                stream.write("construction_batch: gui_actual_redraw calls=1 cumulative_ns=80\n")
            diag.collect(folder, 5000, "gui", require_gui_event_timing=True)
            self.assertTrue((folder / "gui-event-windows.csv").is_file())
            self.assertTrue((folder / "gui-event-categories.csv").is_file())
            self.assertAlmostEqual(row["clear_s"], .003)
            (folder / "construction-progress-7.csv").unlink()
            with self.assertRaises(ValueError):
                diag.collect(folder, 5000, "gui")

    def test_gui_event_windows_validate_nested_attribution(self):
        native = [
            "construction_event_window: gui_print_events elapsed_ns=100 calls=3 exclusive_ns=90",
            "construction_event: gui_print_events category=timer calls=1 inclusive_ns=80 exclusive_ns=50 max_ns=80 max_type=1 max_receiver=QTimer",
            "construction_event: gui_print_events category=paint calls=2 inclusive_ns=40 exclusive_ns=40 max_ns=30 max_type=12 max_receiver=QWidget",
            "construction_redraw: gui_print_events calls=1 cumulative_ns=30 first_ns=30 max_ns=30 outside_event_ns=0",
            "construction_event_window: gui_message_events elapsed_ns=5 calls=0 exclusive_ns=0",
            "construction_redraw: gui_message_events calls=0 cumulative_ns=0 first_ns=0 max_ns=0 outside_event_ns=0",
        ]
        windows, categories = diag.parse_gui_event_windows(native)
        self.assertEqual(len(windows), 2)
        self.assertEqual(len(categories), 2)
        self.assertEqual(windows[0]["unattributed_ns"], 10)
        self.assertEqual(windows[0]["redraw_ns"], 30)
        self.assertEqual(windows[1]["calls"], 0)
        self.assertEqual(sum(r["exclusive_ns"] for r in categories), 90)
        with self.assertRaisesRegex(ValueError, "Incomplete GUI event window"):
            diag.parse_gui_event_windows(native[:-1])
        with self.assertRaisesRegex(ValueError, "Inconsistent GUI event-window totals"):
            diag.parse_gui_event_windows([native[0], native[1], native[3]])
        with self.assertRaisesRegex(ValueError, "GUI exclusive time exceeds window"):
            diag.parse_gui_event_windows([native[0].replace("elapsed_ns=100", "elapsed_ns=89")])

    def test_incomplete_checkpoint_is_not_reported(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            (folder / "construction-progress-1.csv").write_text("stage,completed,elapsed_ms\n")
            self.assertEqual(bench.construction_progress(folder), [])


if __name__ == "__main__":
    unittest.main()
