"""Negative-path checks of Phase D numerical oracles (no Qt/display required)."""
from __future__ import annotations

from pathlib import Path
import struct
import sys
import tempfile
import unittest

GUI_TESTS = Path(__file__).resolve().parents[1] / "integration/gui"
sys.path.insert(0, str(GUI_TESTS))
from run_native_gui_acceptance import (  # noqa: E402
    AcceptanceError, IDEAL_PLANAR_POWER_W,
    validate_interception, validate_interactive_flux, validate_native_report, validate_display_power, windows_pe_subsystem,
)


class NativeGuiAcceptanceToolTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.script = self.root / "script"
        self.script.mkdir()
        self.report = {
            "schema": "tonatiuhpp.native-gui-acceptance.v1",
            "mode": "interactive-flux", "status": "PASS",
            "gui_backend": "QApplication/MainWindow/actual Qt dialogs",
            "ray_dialog_accepted": True, "fixed_seed": 123456789,
            "plot_cells_yx": [[1000.0] * 8 for _ in range(8)],
            "plot_sum": 64000.0, "plot_max": 1000.0,
            "displayed_power_w": 64000.0, "displayed_peak_flux": 1000.0,
            "plot_png": str(self.root / "interactive_flux_plot.png"),
        }
        (self.root / "interactive_flux_plot.png").write_bytes(b"\x89PNG\r\n\x1a\n" + b"test")
        (self.script / "script_flux_front.txt").write_text(("1000\t" * 8 + "\n") * 8)
        (self.script / "script_flux_back.txt").write_text(("0\t" * 8 + "\n") * 8)
        self.interception = self.script / "script_interception_result.csv"
        self.interception.write_text(
            "schema,script-interception-v1\n"
            "surface,//Node/ScriptInterception/Receiver/Shape\n"
            "rays,2048\nsun_azimuth_deg,180\nsun_elevation_deg,90\n"
            "power_w,64000\n")

    def test_interception_analytic_reference_passes(self):
        self.assertEqual(validate_interception(self.interception)["intercepted_power_w"],
                         IDEAL_PLANAR_POWER_W)

    def test_interception_wrong_physical_power_rejected(self):
        self.interception.write_text(self.interception.read_text().replace("64000", "6400"))
        with self.assertRaisesRegex(AcceptanceError, "64,000 W"):
            validate_interception(self.interception)

    def test_interception_wrong_scene_metadata_rejected(self):
        self.interception.write_text(self.interception.read_text().replace("rays,2048", "rays,500000000"))
        with self.assertRaisesRegex(AcceptanceError, "wrong scene"):
            validate_interception(self.interception)

    def test_real_qt_flux_analytic_reference_passes(self):
        result = validate_interactive_flux(self.report, self.script, self.root)
        self.assertEqual(result["qt_plot_integral_w"], IDEAL_PLANAR_POWER_W)
        self.assertEqual(result["gui_script_front_integral_w"], IDEAL_PLANAR_POWER_W)

    def test_gui_plot_inflated_power_rejected(self):
        self.report["plot_cells_yx"] = [[10000.0] * 8 for _ in range(8)]
        with self.assertRaisesRegex(AcceptanceError, "64,000 W"):
            validate_interactive_flux(self.report, self.script, self.root)

    def test_gui_display_power_disagrees_with_grid_rejected(self):
        self.report["displayed_power_w"] = 60000.0
        with self.assertRaisesRegex(AcceptanceError, "disagrees"):
            validate_interactive_flux(self.report, self.script, self.root)

    def test_gui_peak_disagrees_with_grid_rejected(self):
        self.report["displayed_peak_flux"] = 2000.0
        with self.assertRaisesRegex(AcceptanceError, "disagrees"):
            validate_interactive_flux(self.report, self.script, self.root)

    def test_gui_script_flux_disagrees_with_analytic_reference_rejected(self):
        (self.script / "script_flux_front.txt").write_text(("10\t" * 8 + "\n") * 8)
        with self.assertRaisesRegex(AcceptanceError, "64,000 W"):
            validate_interactive_flux(self.report, self.script, self.root)

    def test_gui_negative_flux_rejected(self):
        self.report["plot_cells_yx"][2][3] = -1
        with self.assertRaisesRegex(AcceptanceError, "nonnegative"):
            validate_interactive_flux(self.report, self.script, self.root)

    def test_plot_png_missing_rejected(self):
        (self.root / "interactive_flux_plot.png").unlink()
        with self.assertRaises(FileNotFoundError):
            validate_interactive_flux(self.report, self.script, self.root)

    def test_plot_png_outside_evidence_directory_rejected(self):
        self.report["plot_png"] = str(self.root.parent / "not-test-output.png")
        with self.assertRaisesRegex(AcceptanceError, "escaped"):
            validate_interactive_flux(self.report, self.script, self.root)

    def test_native_report_requires_actual_qt_pass(self):
        validate_native_report(self.report, "interactive-flux")
        for key, value in (("status", "RUNNING"), ("gui_backend", "Qt offscreen"),
                           ("ray_dialog_accepted", False), ("fixed_seed", 0)):
            changed = dict(self.report)
            changed[key] = value
            with self.subTest(key=key), self.assertRaises(AcceptanceError):
                validate_native_report(changed, "interactive-flux")

    def test_surface_power_display_precision(self):
        for shown, value, decimals in (
                ("4,241.26", 4241.2577219561272, 2),
                ("218.08", 218.07885449774412, 2),
                ("0.00", 0.0, 2),
                ("2.5067", 2.5066534999740702, 4),
                ("5.43e-06", 5.4321e-6, 2)):
            with self.subTest(shown=shown):
                validate_display_power(shown, repr(value), value, decimals)

    def test_surface_power_display_rejects_bad_format_or_precision(self):
        for shown, exact, value in (
                ("4241.26", "4241.2577219561272", 4241.2577219561272),
                ("4,241.25", "4241.2577219561272", 4241.2577219561272),
                ("4,241.26", "4241.26", 4241.2577219561272),
                ("0.00", "0.000005", 0.000005)):
            with self.subTest(shown=shown), self.assertRaises(AcceptanceError):
                validate_display_power(shown, exact, value)

    def test_window_placement_requires_native_evidence(self):
        report = dict(self.report, mode="window-placement",
                      window_placement_verified=True, maximized=False,
                      camera_direct_north_verified=True, sky_camera_verified=True,
                      camera_projection_verified=True, camera_invalid_parameters_verified=True,
                      reopened_valid_position=False)
        validate_native_report(report, "window-placement")
        for field in ("window_placement_verified", "maximized",
                      "reopened_valid_position", "camera_direct_north_verified",
                      "sky_camera_verified", "camera_projection_verified",
                      "camera_invalid_parameters_verified"):
            changed = dict(report)
            del changed[field]
            with self.subTest(field=field), self.assertRaises(AcceptanceError):
                validate_native_report(changed, "window-placement")

    def test_windows_pe_subsystem_reads_linked_header_format(self):
        image = self.root / "sample.exe"
        for magic in (0x10b, 0x20b):
            for subsystem in (2, 3):
                with self.subTest(magic=magic, subsystem=subsystem):
                    header = bytearray(64 + 24 + 70)
                    header[:2] = b"MZ"
                    struct.pack_into("<I", header, 60, 64)
                    header[64:68] = b"PE\0\0"
                    struct.pack_into("<H", header, 64 + 20, 70)
                    struct.pack_into("<H", header, 64 + 24, magic)
                    struct.pack_into("<H", header, 64 + 24 + 68, subsystem)
                    image.write_bytes(header)
                    self.assertEqual(windows_pe_subsystem(image), subsystem)
        image.write_bytes(b"MZ")
        with self.assertRaises(AcceptanceError):
            windows_pe_subsystem(image)

    def test_native_gui_scene_undo_report_passes(self):
        self.report["mode"] = "scene-undo-redo"
        self.report["scene_undo"] = {
            "fixture": "Fresnel.tnhpps", "edit_commands": 7,
            "undo_steps_verified": 21, "redo_steps_verified": 21,
            "scene_states_verified": 50, "final_root_children": 2,
            "final_translation_x": 20, "nested_fresnel_clone": True,
            "stable_coin_node_identity": True,
        }
        validate_native_report(self.report, "scene-undo-redo")

    def test_native_gui_scene_undo_missing_evidence_rejected(self):
        self.report["mode"] = "scene-undo-redo"
        with self.assertRaisesRegex(AcceptanceError, "evidence missing"):
            validate_native_report(self.report, "scene-undo-redo")

    def test_native_gui_scene_undo_short_history_rejected(self):
        self.report["mode"] = "scene-undo-redo"
        self.report["scene_undo"] = {
            "fixture": "Fresnel.tnhpps", "edit_commands": 7,
            "undo_steps_verified": 21, "redo_steps_verified": 20,
            "scene_states_verified": 50, "final_root_children": 2,
            "final_translation_x": 20, "nested_fresnel_clone": True,
            "stable_coin_node_identity": True,
        }
        with self.assertRaisesRegex(AcceptanceError, "redo_steps_verified mismatch"):
            validate_native_report(self.report, "scene-undo-redo")

    def test_native_report_wrong_mode_rejected(self):
        with self.assertRaisesRegex(AcceptanceError, "mode mismatch"):
            validate_native_report(self.report, "interactive-file")


if __name__ == "__main__":
    unittest.main()
