#!/usr/bin/env python3
"""Bounded display-backed acceptance of the real Tonatiuh++ GUI.

Only tests disposable build-tree outputs. It NEVER invokes the 500M benchmark.
No GUI success is accepted without the native Qt report and numerical evidence.
"""
from __future__ import annotations

import argparse
import csv
import importlib.util
import json
import math
import os
import re
from pathlib import Path
import shutil
import signal
import subprocess
import struct
import sys
import tempfile
import time

MODES = ("interactive-file", "seeded-interception", "interactive-flux",
         "scene-undo-redo", "interactive-surface-power", "window-placement")
GUI_TIMEOUT_SECONDS = 145  # Above the native helper's 120-second watchdog.
CLI_TIMEOUT_SECONDS = 90
IDEAL_PLANAR_POWER_W = 8.0 * 8.0 * 1000.0
# The 2048/4096-ray fixtures sample a finite sun aperture and sunshape.
# This conservative bound tests the independently known 8x8 m^2 absorber
# illuminated at 1000 W/m^2 at zenith; it is NOT a fitted golden output.
PLANAR_RELATIVE_TOLERANCE = 0.20


class AcceptanceError(RuntimeError):
    """The GUI did not demonstrate its scientific acceptance contract."""


def require(condition: bool, detail: str) -> None:
    if not condition:
        raise AcceptanceError(detail)


def windows_pe_subsystem(executable: Path) -> int:
    # PE32 and PE32+ share the same offset for the Subsystem field.
    # Inspect the actual linked executables, not a CMake property.
    with executable.open("rb") as stream:
        dos_header = stream.read(64)
        require(len(dos_header) == 64 and dos_header[:2] == b"MZ",
                f"Invalid DOS header: {executable}")
        pe_offset, = struct.unpack_from("<I", dos_header, 60)
        stream.seek(pe_offset)
        pe_header = stream.read(24)
        require(len(pe_header) == 24 and pe_header[:4] == b"PE\0\0",
                f"Invalid PE header: {executable}")
        optional_size, = struct.unpack_from("<H", pe_header, 20)
        require(optional_size >= 70, f"Missing PE subsystem: {executable}")
        optional = stream.read(70)
        require(len(optional) == 70 and struct.unpack_from("<H", optional)[0] in (0x10b, 0x20b),
                f"Invalid PE optional header: {executable}")
        return struct.unpack_from("<H", optional, 68)[0]


def numeric(value: object, name: str, *, allow_zero: bool = False) -> float:
    require(type(value) in (int, float), f"{name} is not numeric")
    number = float(value)
    require(math.isfinite(number) and (number >= 0 if allow_zero else number > 0),
            f"{name} must be finite and {'nonnegative' if allow_zero else 'positive'}")
    return number


def close_to_analytic_power(value: float, name: str) -> None:
    require(abs(value - IDEAL_PLANAR_POWER_W) <=
            PLANAR_RELATIVE_TOLERANCE * IDEAL_PLANAR_POWER_W,
            f"{name}: {value:.8g} W outside the independent 64,000 W "
            f"8 m x 8 m x 1000 W/m^2 reference (+/-20%)")


def validate_native_report(report: dict, mode: str) -> None:
    require(isinstance(report, dict), "Native GUI report must be a JSON object")
    require(report.get("schema") == "tonatiuhpp.native-gui-acceptance.v1",
            "Unexpected native Qt report schema")
    require(report.get("mode") == mode, "Native GUI report mode mismatch")
    require(report.get("status") == "PASS", "Native GUI helper did not report PASS")
    require(report.get("gui_backend") == "QApplication/MainWindow/actual Qt dialogs",
            "Report does not identify the real Qt-widget backend")
    if mode in ("interactive-surface-power", "surface-power-live", "surface-power-modified"):
        require(report.get("job_round_trip") is True and report.get("automatic_distinct_directories") is True,
                "Surface power GUI did not verify job round-trip and automatic distinct destinations")
        require(report.get("selection_reused_after_run") is True,
                "Surface power GUI did not verify post-run removal and rerun")
        require(report.get("existing_selection_paths") is True,
                "Real symbolic and 3D picking callback selection evidence missing")
        require(report.get("compact_dialog_verified") is True,
                "Compact ISPA dialog evidence missing")
        require(isinstance(report.get("displayed_surface_power_rows"), list)
                and isinstance(report.get("displayed_surface_power_exact_rows"), list),
                "Actual GUI surface power table and exact tooltip evidence missing")
        return
    if mode == "window-placement":
        require(report.get("window_placement_verified") is True,
                "Actual window placement evidence missing")
        for key in ("camera_direct_north_verified", "sky_camera_verified",
                    "camera_projection_verified", "camera_invalid_parameters_verified"):
            require(report.get(key) is True, f"Missing camera evidence: {key}")
        require(type(report.get("maximized")) is bool and
                type(report.get("reopened_valid_position")) is bool,
                "Window state evidence missing")
        return
    if mode == "scene-undo-redo":
        regression = report.get("scene_undo")
        require(isinstance(regression, dict), "Real GUI Undo/Redo evidence missing")
        expected = {"fixture": "Fresnel.tnhpps", "edit_commands": 7,
                    "undo_steps_verified": 21, "redo_steps_verified": 21,
                    "final_root_children": 2, "final_translation_x": 20,
                    "nested_fresnel_clone": True,
                    "stable_coin_node_identity": True}
        for field, value in expected.items():
            require(type(regression.get(field)) is type(value)
                    and regression[field] == value,
                    f"GUI Undo/Redo {field} mismatch: {regression.get(field)!r}")
        require(type(regression.get("scene_states_verified")) is int
                and regression["scene_states_verified"] >= 50,
                "Insufficient GUI edit-state verification")
        return
    require(report.get("ray_dialog_accepted") is True,
            "Actual GUI Ray Tracing dialog was not accepted")
    expected_seed = 123456789 if mode == "interactive-flux" else 0
    require(type(report.get("fixed_seed")) is int and
            report["fixed_seed"] == expected_seed,
            "Actual GUI Ray Tracing dialog used an unexpected seed")


def validate_interception(artifact: Path) -> dict:
    rows = artifact.read_text(encoding="utf-8-sig").splitlines()
    expected = [
        "schema,script-interception-v1",
        "surface,//Node/ScriptInterception/Receiver/Shape",
        "rays,2048",
        "sun_azimuth_deg,180",
        "sun_elevation_deg,90",
    ]
    require(len(rows) == 6 and rows[:5] == expected and
            rows[5].startswith("power_w,"),
            "GUI Script Editor interception artifact has wrong scene, seed inputs, or schema")
    try:
        power = float(rows[5].split(",", 1)[1])
    except ValueError as exc:
        raise AcceptanceError("GUI interception power_w is not numeric") from exc
    numeric(power, "GUI interception power")
    close_to_analytic_power(power, "GUI Script Editor interception power")
    return {"intercepted_power_w": power, "analytic_reference_w": IDEAL_PLANAR_POWER_W}


def read_flux_grid(path: Path, *, require_signal: bool) -> list[list[float]]:
    rows = path.read_text(encoding="utf-8-sig").splitlines()
    require(len(rows) == 8, f"{path.name}: expected eight flux rows")
    grid = []
    for y, line in enumerate(rows):
        cells = line.split("\t")
        if cells and cells[-1] == "":
            cells.pop()  # Native TSV exporter emits a trailing tab.
        require(len(cells) == 8, f"{path.name}: expected eight flux columns in row {y}")
        row = []
        for x, cell in enumerate(cells):
            require(cell.strip() != "", f"{path.name}: blank flux cell ({x}, {y})")
            try:
                value = float(cell)
            except ValueError as exc:
                raise AcceptanceError(f"{path.name}: nonnumeric flux cell ({x}, {y})") from exc
            row.append(numeric(value, f"{path.name} flux cell ({x}, {y})", allow_zero=True))
        grid.append(row)
    if require_signal:
        require(any(v > 0 for row in grid for v in row), f"{path.name}: no receiver signal")
    return grid


def validate_interactive_flux(report: dict, script_dir: Path, report_dir: Path) -> dict:
    rows = report.get("plot_cells_yx")
    require(isinstance(rows, list) and len(rows) == 8,
            "Native GUI Qt color map does not have eight rows")
    cells = []
    for y, row in enumerate(rows):
        require(isinstance(row, list) and len(row) == 8,
                f"Native GUI Qt color map row {y} does not contain eight columns")
        cells.extend(numeric(cell, f"Qt color map ({x}, {y})", allow_zero=True)
                     for x, cell in enumerate(row))
    require(any(cell > 0 for cell in cells), "Qt color map contains no receiver signal")
    total_flux = sum(cells)
    peak_flux = max(cells)
    # The receiver is 8x8 m^2 with an 8x8 bin grid: each planar cell is 1 m^2.
    # Integrate the actual widget color map independently of displayed labels.
    close_to_analytic_power(total_flux, "Integrated real Qt flux-map power")
    require(peak_flux <= 4.0 * 1000.0, "Qt peak flux is implausibly high for the test absorber")
    power = numeric(report.get("displayed_power_w"), "Displayed Qt total power")
    peak = numeric(report.get("displayed_peak_flux"), "Displayed Qt peak flux")
    require(math.isclose(total_flux, power, rel_tol=0.0001, abs_tol=0.1),
            f"Qt displayed power {power} W disagrees with 8x8 plot integral {total_flux} W")
    require(math.isclose(peak_flux, peak, rel_tol=0.0001, abs_tol=0.1),
            f"Qt displayed peak {peak} W/m^2 disagrees with plot maximum {peak_flux} W/m^2")
    require(math.isclose(numeric(report.get("plot_sum"), "Qt reported plot sum"),
                         total_flux, rel_tol=1e-12, abs_tol=1e-8),
            "Qt report plot sum differs from its grid")
    require(math.isclose(numeric(report.get("plot_max"), "Qt reported plot maximum"),
                         peak_flux, rel_tol=1e-12, abs_tol=1e-8),
            "Qt report plot maximum differs from its grid")
    png = report_dir / "interactive_flux_plot.png"
    require(isinstance(report.get("plot_png"), str) and
            Path(report["plot_png"]).resolve() == png.resolve(),
            "Qt plot PNG path escaped the report directory")
    require(png.read_bytes().startswith(b"\x89PNG\r\n\x1a\n"),
            "Real GUI plot PNG is absent or has an invalid signature")
    front = read_flux_grid(script_dir / "script_flux_front.txt", require_signal=True)
    read_flux_grid(script_dir / "script_flux_back.txt", require_signal=False)
    script_power = sum(sum(row) for row in front)  # Same 1 m^2 cell areas.
    close_to_analytic_power(script_power, "GUI Script Editor front-flux integral")
    require(abs(script_power - total_flux) <= 0.20 * IDEAL_PLANAR_POWER_W,
            "Independent native GUI Flux Dialog and GUI Script Editor total powers disagree")
    return {"qt_plot_integral_w": total_flux, "qt_display_power_w": power,
            "qt_peak_flux_w_m2": peak_flux, "gui_script_front_integral_w": script_power,
            "analytic_reference_w": IDEAL_PLANAR_POWER_W}


def load_canonical_photon_comparator(source_root: Path):
    path = source_root / "tests/scientific/compare_photon_exports.py"
    require(path.is_file(), "Canonical binary-photon comparator is missing")
    spec = importlib.util.spec_from_file_location("phase_d_photons", path)
    require(spec is not None and spec.loader is not None, "Cannot load canonical photon comparator")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.read_export


def validate_gui_cli_photons(gui_dir: Path, cli_dir: Path, source_root: Path) -> dict:
    read_export = load_canonical_photon_comparator(source_root)
    gui_records, gui_power, gui_count, gui_surfaces = read_export(gui_dir)
    cli_records, cli_power, cli_count, cli_surfaces = read_export(cli_dir)
    require(gui_count > 0 and cli_count > 0 and gui_surfaces and cli_surfaces,
            "Native GUI/CLI scientific photon data are empty")
    require(gui_records == cli_records,
            f"Real GUI vs CLI photon records differ: {gui_count} vs {cli_count}")
    require(math.isclose(gui_power, cli_power, rel_tol=1e-12, abs_tol=0.0),
            "Real GUI vs CLI per-photon power differs")
    return {"gui_photon_records": gui_count, "cli_photon_records": cli_count,
            "photon_power_w": gui_power, "canonical_gui_cli_equivalent": True}


def run_process(command: list[str], cwd: Path, env: dict[str, str],
                stdout: Path, stderr: Path, timeout: int, expected_exit: int = 0) -> None:
    options = {"start_new_session": True} if os.name != "nt" else {
        "creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
    with stdout.open("w", encoding="utf-8") as out, stderr.open("w", encoding="utf-8") as err:
        process = subprocess.Popen(command, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                   stdout=out, stderr=err, **options)
        try:
            result = process.wait(timeout=timeout)
        except subprocess.TimeoutExpired as exc:
            if os.name != "nt":
                os.killpg(process.pid, signal.SIGKILL)
            else:
                process.kill()
            process.wait(timeout=10)
            raise AcceptanceError(f"Process exceeded {timeout}s timeout: {command[0]}") from exc
    require(result == expected_exit,
            f"Process returned {result}, expected {expected_exit}: {command[0]} (see {stdout} and {stderr})")


def validate_display_power(shown: str, exact: str, watts: float, decimals: int = 2) -> None:
    require(float(exact) == watts, "GUI exact tooltip power differs from JSON")
    require(isinstance(shown, str), "GUI power text is missing")
    threshold = 10.0 ** -decimals
    if 0 < watts < threshold:
        require(re.fullmatch(r"[1-9]\.\d{2}e[+-]\d{2,3}", shown) is not None
                and math.isclose(float(shown), watts, rel_tol=0.005),
                "GUI small nonzero power is not correctly formatted")
    else:
        require(re.fullmatch(r"(?:0|[1-9]\d{0,2}(?:,\d{3})*)\.\d{" + str(decimals) + "}", shown) is not None,
                "GUI power is missing decimal precision or comma grouping")
        require(math.isclose(float(shown.replace(",", "")), watts,
                             rel_tol=2e-15, abs_tol=0.5 * threshold + 1e-12),
                "GUI rounded power differs from JSON")


def validate_surface_power(report: dict, export_dir: Path, cli: Path, scene: Path,
                           root: Path, env: dict[str, str], *, live: bool = False, modified: bool = False) -> dict:
    # Reported paths must be distinct, existing, direct children of the
    # selected parent, and match the actual set of generated directories.
    output_paths = [Path(report[field]).resolve(strict=True)
                    for field in ("first_result_dir", "repeat_result_dir", "front_result_dir")]
    gui_dir, repeat_dir, front_dir = output_paths
    require(len(set(output_paths)) == 3 and all(p.parent == export_dir.resolve() and
            p.is_dir() and p.name.startswith("surface-power-") for p in output_paths),
            "Automatic experiment directories are not distinct children of the selected parent")
    require({p.resolve() for p in export_dir.glob("surface-power-*") if p.is_dir()} == set(output_paths),
            "Unexpected or incomplete additional experiment directory")
    job = json.loads((gui_dir / "job.json").read_text(encoding="utf-8"))
    in_memory = live or modified
    if in_memory:
        require(report.get("unsaved_script_scene" if live else "modified_saved_scene") is True
                and job.get("schema_version") == 2 and job.get("scene_source") == "in_memory"
                and "scene_file" in job and job["scene_file"] is None
                and "source_scene_file" in job
                and job.get("cli_replayable") is False,
                "Live GUI experiment falsely advertises an archived scene")
        require(job["source_scene_file"] is None if live
                else isinstance(job["source_scene_file"], str)
                and Path(job["source_scene_file"]).resolve() == scene.resolve(),
                "Incorrect live scene source reference")
    else:
        require(job.get("schema_version") == 1 and Path(job["scene_file"]).resolve() == scene.resolve(),
                "Saved GUI job does not reference the controlled scene")
    require(int(job["rays"]) == 20001 and int(job["seed"]) == 123456789
            and job["update_trackers"] is False, "GUI job metadata differs from the controlled experiment")
    target = "//Node/ScriptISPA/Receiver/Shape" if live else "//Node/Shape"
    expected = [{"surface_url": target, "side": side} for side in ("front", "back")]
    require(job["surfaces"] == expected, "GUI job did not preserve independent oriented sides")
    require(Path(job["output_dir"]).resolve() == gui_dir, "Archived job destination mismatch")
    saved_job = json.loads((export_dir / "experiment.json").read_text(encoding="utf-8"))
    require(Path(saved_job["output_dir"]).resolve().parent == export_dir.resolve()
            and dict(saved_job, output_dir=job["output_dir"]) == job,
            "Standalone experiment configuration differs from archived job")
    repeat_job = json.loads((repeat_dir / "job.json").read_text(encoding="utf-8"))
    require(Path(repeat_job["output_dir"]).resolve() == repeat_dir
            and dict(repeat_job, output_dir=job["output_dir"]) == job,
            "Repeated GUI job differs from the first experiment")
    front_job = json.loads((front_dir / "job.json").read_text(encoding="utf-8"))
    require(Path(front_job["output_dir"]).resolve() == front_dir
            and dict(front_job, output_dir=job["output_dir"], surfaces=expected) == job
            and front_job["surfaces"] == expected[:1], "Front-only archived job mismatch")
    prefix = "cli_live" if live else "cli_modified" if modified else "cli"
    cli_dir = root / (prefix + "_rejected" if in_memory else "cli_surface_results")
    # Run the actual GUI-produced job with only its destination changed.
    job["output_dir"] = str(cli_dir)
    cli_job = root / (prefix + "_job.json")
    cli_job.write_text(json.dumps(job, indent=2), encoding="utf-8")
    cli_env = {key: value for key, value in env.items() if not key.startswith("TONATIUHPP_NATIVE_GUI_")}
    cli_stdout, cli_stderr = root / (prefix + "_stdout.txt"), root / (prefix + "_stderr.txt")
    run_process([str(cli), "surface-power", str(cli_job)], root, cli_env,
                cli_stdout, cli_stderr, CLI_TIMEOUT_SECONDS, expected_exit=2 if in_memory else 0)
    gui_json = json.loads((gui_dir / "surface-power.json").read_text(encoding="utf-8"))
    gui_run = gui_json.pop("run")
    require(gui_run.get("execution_scene") == "live", "GUI did not identify live scene execution")
    if in_memory:
        require(not cli_dir.exists() and "In-memory experiment requires the live GUI scene"
                in cli_stderr.read_text(encoding="utf-8"),
                "CLI must reject the live-only job without creating a result directory")
        for field in ("scene_file", "source_scene_file", "scene_source", "cli_replayable"):
            require(field in gui_run and gui_run[field] == job[field],
                    f"Live result provenance differs from its job: {field}")
    else:
        cli_archived = json.loads((cli_dir / "job.json").read_text(encoding="utf-8"))
        require(Path(cli_archived["output_dir"]).resolve() == cli_dir.resolve()
                and dict(cli_archived, output_dir=job["output_dir"]) == job,
                "CLI did not archive the same executed experiment")
        cli_json = json.loads((cli_dir / "surface-power.json").read_text(encoding="utf-8"))
        cli_run = cli_json.pop("run")
        require(cli_run.get("execution_scene") == "file", "CLI did not identify file execution")
        require(gui_json == cli_json, "GUI and CLI scientific JSON differs")
        for field in ("scene_file", "rays_traced", "seed", "update_trackers", "photon_export",
                      "worker_count", "chunk_count", "chunk_size"):
            require(gui_run[field] == cli_run[field], f"GUI and CLI run metadata differs: {field}")
    require(gui_run["rays_traced"] == "20001" and gui_run["seed"] == "123456789"
            and gui_run["photon_export"] is False and gui_run["update_trackers"] is False,
            "Unexpected run metadata")
    require(gui_json["schema_version"] == 2 and "total" not in gui_json,
            "Oriented schema or forbidden aggregate mismatch")
    rows = gui_json["surfaces"]
    require(len(rows) == 2 and [{"surface_url": row["surface_url"], "side": row["side"]}
                                for row in rows] == expected, "Unexpected oriented result rows")
    displayed = report["displayed_surface_power_rows"]
    exact_displayed = report["displayed_surface_power_exact_rows"]
    require(len(displayed) == len(exact_displayed) == 2, "GUI table row count mismatch")
    summary = re.fullmatch(r"Input power: (.+) W; power per ray: (.+) W",
                           report["displayed_power_summary"])
    exact_summary = re.match(r"Input power: (.+) W; power per ray: (.+) W\n",
                             report["displayed_power_summary_exact"])
    require(summary is not None and exact_summary is not None, "GUI power summary evidence missing")
    validate_display_power(summary[1], exact_summary[1], gui_json["input_power_w"])
    validate_display_power(summary[2], exact_summary[2], gui_json["power_per_ray_w"], 4)
    per_ray = numeric(gui_json["power_per_ray_w"], "power per ray")
    numeric(gui_json["input_power_w"], "aperture input power")
    with (gui_dir / "surface-power.csv").open(newline="", encoding="utf-8") as file:
        csv_rows = list(csv.DictReader(file))
    if not in_memory:
        require((gui_dir / "surface-power.csv").read_bytes() == (cli_dir / "surface-power.csv").read_bytes(),
                "GUI and CLI CSV differ")
    require(len(csv_rows) == 2, "Wrong CSV row count")
    for row, shown, exact_shown, csv_row in zip(rows, displayed, exact_displayed, csv_rows):
        require(shown[:2] == exact_shown[:2] == [row["surface_url"], row["side"]]
                and len(shown) == len(exact_shown) == 6,
                "Actual Qt table identity mismatch")
        require((csv_row["surface_url"], csv_row["side"]) == tuple(shown[:2]), "CSV identity mismatch")
        counts = {}
        for index, outcome in enumerate(("incident", "absorbed", "reflected", "transmitted")):
            key = outcome + "_count"
            watts = outcome + "_w"
            require(isinstance(row[key], str) and row[key].isdigit(), "Counts must be exact decimal strings")
            counts[outcome] = int(row[key])
            require(csv_row[key] == row[key] and float(csv_row[watts]) == row[watts],
                    "CSV power differs from JSON")
            validate_display_power(shown[index + 2], exact_shown[index + 2], row[watts])
            require(math.isclose(row[watts], counts[outcome] * per_ray, rel_tol=1e-14, abs_tol=0.0),
                    "Count-to-power normalization mismatch")
        require(counts["incident"] == counts["absorbed"] + counts["reflected"] + counts["transmitted"],
                "Outcome accounting mismatch")
    if live:
        require(int(rows[0]["incident_count"]) > 0 and int(rows[1]["incident_count"]) == 0
                and rows[0]["incident_count"] == rows[0]["absorbed_count"]
                and rows[0]["reflected_count"] == rows[0]["transmitted_count"] == "0",
                "Unsaved planar absorber should receive front-only absorption")
        close_to_analytic_power(rows[0]["absorbed_w"], "Unsaved planar absorber")
    else:
        require(int(rows[0]["incident_count"]) > int(rows[1]["incident_count"]) > 0,
                "Cylinder fixture should demonstrate distinct nonzero front/back counts")
    repeat_json = json.loads((repeat_dir / "surface-power.json").read_text(encoding="utf-8"))
    repeat_run = repeat_json.pop("run")
    require(repeat_json == gui_json, "Repeated GUI experiment scientific result differs")
    for field in ("scene_file", "rays_traced", "seed", "update_trackers", "photon_export",
                  "worker_count", "chunk_count", "chunk_size"):
        require(repeat_run[field] == gui_run[field], f"Repeated run metadata differs: {field}")
    require((repeat_dir / "surface-power.csv").read_bytes() == (gui_dir / "surface-power.csv").read_bytes(),
            "Repeated GUI experiment CSV differs")
    front_json = json.loads((front_dir / "surface-power.json").read_text(encoding="utf-8"))
    front_run = front_json.pop("run")
    require(front_json == dict(gui_json, surfaces=[rows[0]]),
            "Post-deselection scientific result differs from the original front row")
    for field in ("scene_file", "rays_traced", "seed", "update_trackers", "photon_export",
                  "worker_count", "chunk_count", "chunk_size"):
        require(front_run[field] == gui_run[field], f"Post-deselection run metadata differs: {field}")
    with (front_dir / "surface-power.csv").open(newline="", encoding="utf-8") as file:
        require(list(csv.DictReader(file)) == [csv_rows[0]], "Post-deselection CSV differs from original front row")
    if in_memory:
        # The disposable script and all result directories must contain no
        # model serialization (including a hidden save in the working folder).
        require(not list(root.rglob("*.tnhpp")), "ISPA unexpectedly saved a scene file")
    return {"scientific_json": "ANALYTIC / EXACT REPEAT" if live else
            "EXACT REPEAT" if modified else "EXACT",
            "csv": "EXACT", "displayed_table": "FORMATTED / EXACT TOOLTIPS",
            "cli_replay_rejected": in_memory,
            "input_power_w": gui_json["input_power_w"],
            "front_absorbed_w": rows[0]["absorbed_w"],
            "front_incident_count": rows[0]["incident_count"],
            "back_incident_count": rows[1]["incident_count"], "post_deselection_front_only": "EXACT", "repeated_run": "EXACT", "archived_jobs": "EXACT"}


def run_acceptance(args: argparse.Namespace) -> Path:
    output_parent = args.output_root.resolve()
    output_parent.mkdir(parents=True, exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix=f"native_{args.mode.replace('-', '_')}_",
                                 dir=output_parent))
    summary = {"schema": "tonatiuhpp.native-gui-summary.v1", "mode": args.mode,
               "status": "RUNNING", "started_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
               "evidence_dir": str(root)}
    summary_path = root / "acceptance.json"

    def save():
        summary_path.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")

    save()
    try:
        gui = args.gui.resolve(strict=True)
        cli = args.cli.resolve(strict=True)
        source = args.source_root.resolve(strict=True)
        require(gui != cli and gui.is_file() and cli.is_file(),
                "Native GUI and CLI must be two distinct real executables")
        require(os.environ.get("QT_QPA_PLATFORM", "").lower() not in ("offscreen", "minimal"),
                "GUI acceptance requires a real display; Qt offscreen/minimal is not valid")
        if sys.platform.startswith("linux"):
            require(bool(os.environ.get("DISPLAY")), "Linux GUI acceptance needs X11/GLX (DISPLAY)")
        scene_root = args.scene_root.resolve(strict=True) if args.scene_root else source
        scene = scene_root / "examples/benchmarks/cylinder.tnhpp"
        require(scene.is_file(), "Controlled installed/cylinder startup scene is missing")
        if args.installed_prefix:
            prefix = args.installed_prefix.resolve(strict=True)
            require(prefix != source and source not in prefix.parents,
                    "Installed prefix must be outside source tree")
            require(scene_root == prefix or prefix in scene_root.parents,
                    "Installed GUI acceptance must use scene files from inside the installed prefix")
            for executable in (gui, cli):
                require(prefix in executable.parents,
                        "GUI and CLI must be physically located in the installed prefix")
        export_dir = root / "gui_export"
        export_dir.mkdir()
        script_dir = root / "script"
        script_dir.mkdir()
        script_name = ("Fresnel.tnhpps" if args.mode == "scene-undo-redo" else
                       "script_gui_headless_interception.tnhpps" if
                       args.mode == "seeded-interception" else
                       "script_flux_shared_backend.tnhpps")
        script_path = script_dir / script_name
        if args.mode not in ("interactive-file", "interactive-surface-power", "window-placement"):
            fixture = (source / "examples/facilities/Fresnel/Fresnel.tnhpps"
                       if args.mode == "scene-undo-redo" else
                       source / "tests/scripts" / script_path.name)
            require(fixture.is_file(), "Controlled GUI Script Editor fixture is missing")
            shutil.copyfile(fixture, script_path)
        settings_dir = root / "settings"
        settings_dir.mkdir()
        env = os.environ.copy()
        if args.installed_prefix:
            # The test harness lives in the source tree, but subprocesses must
            # not borrow uninstalled Qt/Coin/SoQt libraries or Qt plugins.
            for key in ("LD_LIBRARY_PATH", "LD_PRELOAD", "DYLD_LIBRARY_PATH",
                        "DYLD_FALLBACK_LIBRARY_PATH", "DYLD_FRAMEWORK_PATH",
                        "DYLD_FALLBACK_FRAMEWORK_PATH", "QT_PLUGIN_PATH",
                        "QT_QPA_PLATFORM_PLUGIN_PATH", "QML2_IMPORT_PATH",
                        "QT_QPA_FONTDIR"):
                env.pop(key, None)
            if os.name == "nt":
                system_root = Path(os.environ.get("SystemRoot", "C:/Windows"))
                env["PATH"] = os.pathsep.join((
                    str(cli.parent), str(gui.parent),
                    str(system_root / "System32"), str(system_root),
                    str(system_root / "System32" / "Wbem")))
        for name in ("TONATIUHPP_TEST_TRACE_SIGNATURE_FILE", "TONATIUHPP_TEST_RAY_HISTORY_FILE",
                     "TONATIUHPP_TEST_PHOTON_FILE_DATA_FAULT"):
            env.pop(name, None)
        env.update({
            # These existing acceptance cases exercise the Coin/SoQt native
            # widget. Use the same public compatibility override as users.
            "TONATIUHPP_VIEWPORT": "coin",
            "TONATIUHPP_NATIVE_GUI_REPORT": str(root / "native_report.json"),
            "TONATIUHPP_NATIVE_GUI_MODE": args.mode,
            "TONATIUHPP_NATIVE_GUI_EXPORT_DIR": str(export_dir),
            "TONATIUHPP_NATIVE_GUI_SCRIPT": str(script_path) if args.mode not in ("interactive-file", "interactive-surface-power", "window-placement") else "",
            "TONATIUHPP_NATIVE_GUI_SETTINGS_DIR": str(settings_dir),
            "XDG_CONFIG_HOME": str(settings_dir),
        })
        if os.name == "nt":
            env["APPDATA"] = str(settings_dir)
            env["LOCALAPPDATA"] = str(settings_dir)
        summary["gui_executable"] = str(gui)
        summary["startup_scene"] = str(scene)
        save()
        if args.mode == "window-placement":
            if os.name == "nt":
                gui_subsystem = windows_pe_subsystem(gui)
                cli_subsystem = windows_pe_subsystem(cli)
                summary["windows_pe_subsystems"] = {"gui": gui_subsystem, "cli": cli_subsystem}
                require(gui_subsystem == 2 and cli_subsystem == 3,
                        "Windows GUI must use GUI subsystem and CLI must use console subsystem")
            # QSettings uses its isolated INI backend in native test builds.
            # Seed the original format without touching real user preferences.
            ini = settings_dir / "Tonatiuh" / "Cyprus.ini"
            ini.parent.mkdir()
            evidence = {}
            for case, maximize, reopen in (
                    ("normal_offscreen", False, False),
                    ("normal_reopen", False, True),
                    ("maximized_offscreen", True, False)):
                if not reopen:
                    ini.write_text("[General]\nwindowGeometry=@Rect(900000 900000 800 600)\n"
                                   f"windowMaximized={str(maximize).lower()}\n", encoding="utf-8")
                case_env = dict(env, TONATIUHPP_NATIVE_GUI_REPORT=str(root / f"{case}.json"),
                                TONATIUHPP_TEST_WINDOW_REOPEN="1" if reopen else "0")
                run_process([str(gui), str(scene)], root, case_env,
                            root / f"{case}_stdout.txt", root / f"{case}_stderr.txt",
                            GUI_TIMEOUT_SECONDS)
                case_report = json.loads((root / f"{case}.json").read_text(encoding="utf-8"))
                validate_native_report(case_report, args.mode)
                require(case_report["maximized"] is maximize and
                        case_report["reopened_valid_position"] is reopen,
                        f"Unexpected window placement case evidence: {case}")
                evidence[case] = case_report
            summary["window_placement"] = evidence
            summary["status"] = "PASS"
            print("GUI_ACCEPTANCE_WINDOW_PLACEMENT=" + json.dumps(evidence), flush=True)
            return root
        run_process([str(gui), str(scene)], root, env, root / "gui_stdout.txt",
                    root / "gui_stderr.txt", GUI_TIMEOUT_SECONDS)
        report = json.loads((root / "native_report.json").read_text(encoding="utf-8"))
        validate_native_report(report, args.mode)
        if args.mode == "interactive-file":
            require((export_dir / "PhotonMap.dat").is_file(), "Real GUI photon binary is missing")
            cli_dir = root / "cli_export"
            cli_dir.mkdir()
            cli_env = dict(env)
            for name in tuple(cli_env):
                if name.startswith("TONATIUHPP_NATIVE_GUI_"):
                    cli_env.pop(name, None)
            run_process([str(cli), "trace-scene", str(scene), "--rays", "2048",
                         "--seed", "0", "--photon-export-dir", str(cli_dir)],
                        root, cli_env, root / "cli_stdout.txt", root / "cli_stderr.txt",
                        CLI_TIMEOUT_SECONDS)
            summary["numerical"] = validate_gui_cli_photons(export_dir, cli_dir, source)
            require(report.get("photon_records") == summary["numerical"]["gui_photon_records"],
                    "Real GUI helper photon count disagrees with canonical 48-byte record decoder")
        elif args.mode == "interactive-surface-power":
            reopen_env = dict(env, TONATIUHPP_NATIVE_GUI_MODE="surface-power-reopen",
                              TONATIUHPP_NATIVE_GUI_REPORT=str(root / "reopen_report.json"))
            run_process([str(gui), str(scene)], root, reopen_env, root / "reopen_stdout.txt",
                        root / "reopen_stderr.txt", 45)
            reopen = json.loads((root / "reopen_report.json").read_text(encoding="utf-8"))
            require(reopen.get("schema") == "tonatiuhpp.native-gui-acceptance.v1"
                    and reopen.get("gui_backend") == "QApplication/MainWindow/actual Qt dialogs"
                    and reopen.get("mode") == "surface-power-reopen" and reopen.get("status") == "PASS"
                    and Path(reopen["remembered_results_parent"]).resolve() == export_dir.resolve(),
                    "Results parent was not restored in a fresh application process")
            summary["numerical"] = validate_surface_power(report, export_dir, cli, scene, root, env)
            summary["numerical"]["results_parent_persisted_after_restart"] = True
            original_scene = scene.read_bytes()
            modified_dir = root / "gui_modified_export"
            modified_dir.mkdir()
            modified_env = dict(env, TONATIUHPP_NATIVE_GUI_MODE="surface-power-modified",
                                TONATIUHPP_NATIVE_GUI_REPORT=str(root / "modified_report.json"),
                                TONATIUHPP_NATIVE_GUI_EXPORT_DIR=str(modified_dir))
            run_process([str(gui), str(scene)], root, modified_env, root / "modified_stdout.txt",
                        root / "modified_stderr.txt", 60)
            modified_report = json.loads((root / "modified_report.json").read_text(encoding="utf-8"))
            validate_native_report(modified_report, "surface-power-modified")
            modified = validate_surface_power(modified_report, modified_dir, cli, scene, root, env,
                                              modified=True)
            require(math.isclose(modified["front_absorbed_w"],
                                 4 * summary["numerical"]["front_absorbed_w"], rel_tol=0.05),
                    "Doubling the live cylinder dimensions did not approximately quadruple absorption")
            summary["numerical"]["modified_saved_scene"] = modified
            live_dir = root / "gui_live_export"
            live_dir.mkdir()
            live_script = script_dir / "script_surface_power_live.tnhpps"
            shutil.copyfile(source / "tests/scripts" / live_script.name, live_script)
            live_env = dict(env, TONATIUHPP_NATIVE_GUI_MODE="surface-power-live",
                            TONATIUHPP_NATIVE_GUI_REPORT=str(root / "live_report.json"),
                            TONATIUHPP_NATIVE_GUI_EXPORT_DIR=str(live_dir),
                            TONATIUHPP_NATIVE_GUI_SCRIPT=str(live_script))
            run_process([str(gui), str(scene)], root, live_env, root / "live_stdout.txt",
                        root / "live_stderr.txt", 60)
            live_report = json.loads((root / "live_report.json").read_text(encoding="utf-8"))
            validate_native_report(live_report, "surface-power-live")
            summary["numerical"]["unsaved_script_scene"] = validate_surface_power(
                live_report, live_dir, cli, scene, root, env, live=True)
            # Actual Script Editor results must match the subsequent live GUI
            # analysis exactly, including each oriented outcome and full power.
            script_result_dir = script_dir / "script-ispa-result"
            script_json = json.loads((script_result_dir / "surface-power.json").read_text(encoding="utf-8"))
            script_run = script_json.pop("run")
            live_result_dir = Path(live_report["first_result_dir"])
            live_json = json.loads((live_result_dir / "surface-power.json").read_text(encoding="utf-8"))
            live_json.pop("run")
            require(script_json == live_json, "GUI Script Editor and interactive ISPA differ")
            require(script_run["scene_file"] is None and script_run["cli_replayable"] is False
                    and script_run["rays_traced"] == "20001", "Script ISPA provenance mismatch")
            require((script_result_dir / "surface-power.csv").read_bytes() ==
                    (live_result_dir / "surface-power.csv").read_bytes(), "Script and GUI ISPA CSV differ")
            # Exercise true headless execution of the identical unsaved scene script.
            headless_script_dir = root / "headless_ispa_script"
            headless_script_dir.mkdir()
            headless_script = headless_script_dir / live_script.name
            shutil.copyfile(live_script, headless_script)
            cli_env = {key: value for key, value in env.items() if not key.startswith("TONATIUHPP_NATIVE_GUI_")}
            run_process([str(cli), "run-script", str(headless_script)], root, cli_env,
                        root / "ispa_script_stdout.txt", root / "ispa_script_stderr.txt", CLI_TIMEOUT_SECONDS)
            headless_json = json.loads((headless_script_dir / "script-ispa-result/surface-power.json").read_text(encoding="utf-8"))
            headless_json.pop("run")
            require(headless_json == script_json, "Headless and GUI script ISPA scientific results differ")
            summary["numerical"]["script_ispa"] = "EXACT / GUI SCRIPT, GUI DIALOG, HEADLESS SCRIPT"
            # Exercise real 3D mouse input on only two separated absorbers.
            # The large fixture below tests symbolic scale and path adapters,
            # without repeated synchronous OpenGL rendering of 1024 overlaps.
            picking_dir = root / "gui_3d_selection"
            picking_dir.mkdir()
            picking_script = script_dir / "script_surface_power_3d_selection.tnhpps"
            shutil.copyfile(source / "tests/scripts" / picking_script.name, picking_script)
            picking_env = dict(env, TONATIUHPP_NATIVE_GUI_MODE="surface-power-3d-selection",
                               TONATIUHPP_NATIVE_GUI_REPORT=str(root / "picking_report.json"),
                               TONATIUHPP_NATIVE_GUI_EXPORT_DIR=str(picking_dir),
                               TONATIUHPP_NATIVE_GUI_SCRIPT=str(picking_script))
            run_process([str(gui), str(scene)], root, picking_env, root / "picking_stdout.txt",
                        root / "picking_stderr.txt", 60)
            picking_report = json.loads((root / "picking_report.json").read_text(encoding="utf-8"))
            require(picking_report.get("schema") == "tonatiuhpp.native-gui-acceptance.v1"
                    and picking_report.get("gui_backend") == "QApplication/MainWindow/actual Qt dialogs"
                    and picking_report.get("mode") == "surface-power-3d-selection"
                    and picking_report.get("status") == "PASS"
                    and picking_report.get("compact_dialog_verified") is True
                    and picking_report.get("actual_3d_ctrl_click") is True
                    and picking_report.get("actual_3d_background_click") is True,
                    "Actual 3D mouse selection or background evidence missing")
            require(picking_report.get("selection_deferred_redraw_verified") is True
                    and picking_report.get("selection_burst_updates") == 8
                    and picking_report.get("selection_burst_synchronous_gl_traversals") == 0
                    and picking_report.get("selection_deferred_gl_traversals", 0) > 0,
                    "Deferred selection redraw evidence missing or invalid")
            summary["selection_redraw"] = {
                "updates": picking_report["selection_burst_updates"],
                "synchronous_gl_traversals": picking_report["selection_burst_synchronous_gl_traversals"],
                "deferred_gl_traversals": picking_report["selection_deferred_gl_traversals"],
                "burst_ms": picking_report["selection_burst_ms"],
                "deferred_redraw_wait_ms": picking_report["selection_deferred_redraw_wait_ms"],
            }
            summary["numerical"]["actual_3d_ctrl_click"] = "PASS"
            summary["numerical"]["actual_3d_background_click"] = "PASS"
            large_dir = root / "gui_large_selection"
            large_dir.mkdir()
            large_script = script_dir / "script_surface_power_large_selection.tnhpps"
            shutil.copyfile(source / "tests/scripts" / large_script.name, large_script)
            large_env = dict(env, TONATIUHPP_NATIVE_GUI_MODE="surface-power-large-selection",
                             TONATIUHPP_NATIVE_GUI_REPORT=str(root / "large_report.json"),
                             TONATIUHPP_NATIVE_GUI_EXPORT_DIR=str(large_dir),
                             TONATIUHPP_NATIVE_GUI_SCRIPT=str(large_script))
            # Test correctness, not a graphics-throughput threshold. Cocoa
            # CI run 50410405217 spent ~97 s on scene construction alone
            # and was killed inside the first symbolic mouse press at 120 s.
            # Retain all gestures, rows and checkpoints, with a bounded
            # platform-specific budget; no other subprocess is relaxed.
            large_timeout = 600 if sys.platform == "darwin" else 120
            summary["large_selection_timeout_seconds"] = large_timeout
            run_process([str(gui), str(scene)], root, large_env, root / "large_stdout.txt",
                        root / "large_stderr.txt", large_timeout)
            large_report = json.loads((root / "large_report.json").read_text(encoding="utf-8"))
            require(large_report.get("schema") == "tonatiuhpp.native-gui-acceptance.v1"
                    and large_report.get("gui_backend") == "QApplication/MainWindow/actual Qt dialogs"
                    and large_report.get("mode") == "surface-power-large-selection"
                    and large_report.get("status") == "PASS"
                    and large_report.get("compact_dialog_verified") is True
                    and large_report.get("multi_object_selection") is True
                    and large_report.get("single_edit_guards") is True
                    and large_report.get("explicit_url_edit_preserved") is True
                    and large_report.get("multi_object_oriented_surfaces") == 4
                    and large_report.get("large_group_oriented_surfaces") == 2048
                    and large_report.get("job_round_trip") is True
                    and large_report.get("scene_replacement_discards_experiment") is True
                    and large_report.get("stale_selection_rejected") is True,
                    "Large symbolic group selection evidence missing")
            large_job = json.loads((large_dir / "experiment.json").read_text(encoding="utf-8"))
            actual = {(row["surface_url"], row["side"]) for row in large_job["surfaces"]}
            expected = {(f"//Node/ISPAStress/Field/H{i}/Shape", side)
                        for i in range(1024) for side in ("front", "back")}
            require(len(large_job["surfaces"]) == 2048 and actual == expected,
                    "Large group experiment omitted or duplicated an oriented target")
            require(large_job.get("schema_version") == 2 and large_job.get("cli_replayable") is False
                    and not list(large_dir.glob("surface-power-*")),
                    "Large selection should be an unsaved experiment definition without tracing")
            summary["numerical"]["large_group_oriented_surfaces"] = 2048
            summary["numerical"]["multi_object_oriented_surfaces"] = 4
            summary["numerical"]["single_edit_guards"] = "PASS"
            require(scene.read_bytes() == original_scene, "Live ISPA overwrote the startup scene file")
        elif args.mode == "seeded-interception":
            summary["numerical"] = validate_interception(script_dir / "script_interception_result.csv")
        elif args.mode == "scene-undo-redo":
            summary["scene_undo"] = report["scene_undo"]
        else:
            summary["numerical"] = validate_interactive_flux(report, script_dir, root)
        # Make acceptance evidence visible in CTest -V and CI logs.
        key = "scene_undo" if args.mode == "scene-undo-redo" else "numerical"
        print("GUI_ACCEPTANCE_SCENE_UNDO=" if key == "scene_undo"
              else "GUI_ACCEPTANCE_NUMERICAL=", end="", flush=True)
        print(json.dumps(summary[key], sort_keys=True), flush=True)
        summary["status"] = "PASS"
        return root
    except (OSError, ValueError, KeyError, ImportError, AcceptanceError) as exc:
        summary["status"] = "FAIL"
        summary["reason"] = str(exc)
        raise
    finally:
        summary["finished_utc"] = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
        save()
        print(f"GUI_ACCEPTANCE_EVIDENCE={root}", flush=True)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", choices=MODES, required=True)
    parser.add_argument("--gui", type=Path, required=True)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--source-root", type=Path, required=True)
    parser.add_argument("--scene-root", type=Path,
                        help="Installed example root; defaults to source tree for build acceptance")
    parser.add_argument("--installed-prefix", type=Path,
                        help="Sanitize child library/plugin lookup and require relocated installed executables")
    parser.add_argument("--output-root", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        evidence = run_acceptance(args)
    except (OSError, ValueError, KeyError, ImportError, AcceptanceError) as exc:
        print(f"FAIL: native GUI {args.mode}: {exc}", file=sys.stderr)
        return 1
    outcome = "window placement acceptance" if args.mode == "window-placement" else "actual Qt widgets and numerical acceptance"
    print(f"PASS: native GUI {args.mode}: {outcome}; {evidence}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
