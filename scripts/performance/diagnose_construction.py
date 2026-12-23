#!/usr/bin/env python3
"""Compare optional native construction timing using the same GUI/CLI fixture."""
import argparse
import csv
import json
import os
from pathlib import Path
import re
import subprocess
import time

from benchmark_graphics import (
    construction_progress, digest, fixture, run_case, show_construction_progress,
)


def phases(folder):
    """Preserve native stderr order, including unmatched starts on interruption."""
    lines = (folder / "stderr.txt").read_text(encoding="utf-8", errors="replace").splitlines()
    return [line for line in lines if line.startswith(("construction_phase: ", "construction_batch: ",
                                                  "construction_event_window: ", "construction_event: ",
                                                  "construction_redraw: "))]


def parse_gui_event_windows(native):
    """Read each completed window in log order, validating its accounting."""
    windows, categories = [], []
    current = None
    labels = r"(gui_(?:message|print|print_timed)_events)"
    for line in native:
        if line.startswith("construction_event_window: "):
            if current is not None:
                raise ValueError("Incomplete GUI event window")
            match = re.fullmatch(rf"construction_event_window: {labels} elapsed_ns=(\d+) calls=(\d+) exclusive_ns=(\d+)", line)
            if not match:
                raise ValueError("Malformed GUI event window")
            label, wall, calls, exclusive = match.groups()
            current = dict(window=len(windows) + 1, phase=label, elapsed_ns=int(wall),
                           calls=int(calls), exclusive_ns=int(exclusive))
            if current["exclusive_ns"] > current["elapsed_ns"]:
                raise ValueError("GUI exclusive time exceeds window")
            continue
        if line.startswith("construction_event: "):
            match = re.fullmatch(
                rf"construction_event: {labels} category=(\w+) calls=(\d+) inclusive_ns=(\d+) "
                r"exclusive_ns=(\d+) max_ns=(\d+) max_type=(\d+) max_receiver=(.+)", line)
            if not match or current is None or match[1] != current["phase"]:
                raise ValueError("Malformed or orphan GUI event category")
            _, category, calls, inclusive, exclusive, maximum, event_type, receiver = match.groups()
            row = dict(window=current["window"], phase=current["phase"], category=category,
                       calls=int(calls), inclusive_ns=int(inclusive), exclusive_ns=int(exclusive),
                       max_ns=int(maximum), max_type=int(event_type), max_receiver=receiver)
            if (not row["calls"] or row["exclusive_ns"] > row["inclusive_ns"]
                    or row["max_ns"] > row["inclusive_ns"] or row["max_ns"] > current["elapsed_ns"]
                    or any(r["window"] == row["window"] and r["category"] == category for r in categories)):
                raise ValueError("Inconsistent GUI event category")
            categories.append(row)
            continue
        if line.startswith("construction_redraw: "):
            match = re.fullmatch(
                rf"construction_redraw: {labels} calls=(\d+) cumulative_ns=(\d+) first_ns=(\d+) "
                r"max_ns=(\d+) outside_event_ns=(\d+)", line)
            if not match or current is None or match[1] != current["phase"]:
                raise ValueError("Malformed or orphan GUI redraw record")
            _, calls, total, first, maximum, outside = match.groups()
            current.update(redraw_calls=int(calls), redraw_ns=int(total), first_redraw_ns=int(first),
                           max_redraw_ns=int(maximum), redraw_outside_event_ns=int(outside))
            rows = [r for r in categories if r["window"] == current["window"]]
            if (sum(r["calls"] for r in rows) != current["calls"]
                    or sum(r["exclusive_ns"] for r in rows) != current["exclusive_ns"]
                    or not 0 <= current["first_redraw_ns"] <= current["max_redraw_ns"] <= current["redraw_ns"] <= current["elapsed_ns"]
                    or current["redraw_outside_event_ns"] > current["redraw_ns"]
                    or (not current["redraw_calls"] and current["redraw_ns"])):
                raise ValueError("Inconsistent GUI event-window totals")
            current["unattributed_ns"] = current["elapsed_ns"] - current["exclusive_ns"]
            windows.append(current)
            current = None
    if current is not None:
        raise ValueError("Incomplete GUI event window")
    return windows, categories


def write_rows(path, rows):
    if not rows:
        return
    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def collect(folder, count, mode, require_coin_timing=False, require_gui_event_timing=False):
    progress = construction_progress(folder)
    by_stage = {}
    for _, stage, completed, ms in progress:
        by_stage[stage] = (completed, ms)
    required = ("detached_begin", "detached_end", "clear_begin", "clear_end",
                "insert_begin", "insert_end", "print_begin", "print_end")
    if any(stage not in by_stage for stage in required):
        raise ValueError(f"Missing script construction checkpoints: {folder}")
    if any(by_stage[k][0] != count for k in required[1:]):
        raise ValueError(f"Incorrect fixture count: {folder}")
    if not any(stage == "detached_progress" and completed == count
               for _, stage, completed, _ in progress):
        raise ValueError(f"Missing final detached progress: {folder}")
    native = phases(folder)
    if not any(re.fullmatch(r"construction_phase: script_insert_document end elapsed_ns=\d+", line)
               for line in native):
        raise ValueError(f"No native construction timing; enable the CMake option: {folder}")
    if not any(re.fullmatch(r"construction_batch: script_insert_material calls=\d+ cumulative_ns=\d+", line)
               for line in native):
        raise ValueError(f"No native batch timings: {folder}")
    if require_coin_timing:
        needed = ["coin_delay_insert"]
        if mode == "gui":
            needed += ["coin_delay_pass", "coin_delay_callback"]
        for label in needed:
            if not any(re.fullmatch(rf"construction_batch: {label} calls=\d+ cumulative_ns=\d+", line)
                       for line in native):
                raise ValueError(f"Missing Coin sensor diagnostics ({label}): {folder}")
        if mode == "gui" and not any(
                re.fullmatch(r"construction_phase: gui_print_events end elapsed_ns=\d+", line)
                for line in native):
            raise ValueError(f"Missing GUI print event timing: {folder}")
    (folder / "construction-phases.txt").write_text("\n".join(native) + "\n", encoding="utf-8")
    windows, categories = parse_gui_event_windows(native)
    if require_gui_event_timing and mode == "gui":
        if not any(w["phase"] == "gui_print_events" for w in windows):
            raise ValueError(f"Missing GUI print event window: {folder}")
        if not any(w["calls"] for w in windows):
            raise ValueError(f"No Qt event dispatch measured: {folder}")
        if not any(re.fullmatch(r"construction_batch: gui_actual_redraw calls=[1-9]\d* cumulative_ns=\d+", line)
                   for line in native):
            raise ValueError(f"No actual SoQt redraw measured: {folder}")
    write_rows(folder / "gui-event-windows.csv", windows)
    write_rows(folder / "gui-event-categories.csv", categories)
    row = {"mode": mode, "mirror_count": count,
           "detached_s": (by_stage["detached_end"][1] - by_stage["detached_begin"][1]) / 1000,
           "clear_s": (by_stage["clear_end"][1] - by_stage["clear_begin"][1]) / 1000,
           "insert_s": (by_stage["insert_end"][1] - by_stage["insert_begin"][1]) / 1000,
           "print_s": (by_stage["print_end"][1] - by_stage["print_begin"][1]) / 1000,
           "fixture_sha256": digest(folder / "field.tnhpps")}
    if any(row[key] < 0 for key in ("detached_s", "clear_s", "insert_s", "print_s")):
        raise ValueError("Script wall clock moved backwards")
    return row


def run_headless(cli, folder, count, timeout):
    folder.mkdir()
    script = folder / "field.tnhpps"
    script.write_text(fixture(count, True), encoding="utf-8")
    env = {key: value for key, value in os.environ.items()
           if not key.startswith(("TONATIUHPP_NATIVE_GUI_", "TONATIUHPP_GRAPHICS_"))}
    env["TONATIUHPP_CONSTRUCTION_DIAGNOSTICS"] = "1"
    seen = set()
    started = time.monotonic()
    with (folder / "stdout.txt").open("wb") as out, (folder / "stderr.txt").open("wb") as err:
        proc = subprocess.Popen([str(cli), "run-script", str(script)], cwd=folder,
                                env=env, stdout=out, stderr=err)
        try:
            while proc.poll() is None:
                show_construction_progress(folder, seen)
                if time.monotonic() - started > timeout:
                    raise TimeoutError(f"Headless construction exceeded {timeout}s: {folder}")
                time.sleep(0.25)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            show_construction_progress(folder, seen)
    if proc.returncode != 0:
        raise RuntimeError(f"Headless process exited {proc.returncode}: {folder}")
    if "GRAPHICS BENCHMARK FIXTURE PASS" not in (folder / "stdout.txt").read_text(
            encoding="utf-8", errors="replace"):
        raise ValueError(f"No successful script marker: {folder}")
    return {"script_s": None, "first_explicit_frame_ms": None,
            "wall_s": time.monotonic() - started, "peak_sampled_private_mib": None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gui", type=Path, required=True)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--scene", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--counts", nargs="+", type=int, default=[1000, 10000, 20000, 40000])
    parser.add_argument("--timeout", type=int, default=900)
    parser.add_argument("--require-coin-timing", action="store_true",
                        help="Reject cases without native Coin queue instrumentation")
    parser.add_argument("--require-gui-event-timing", action="store_true",
                        help="Reject GUI cases without scoped Qt event and actual redraw diagnostics")
    args = parser.parse_args()
    if (any(n < 1 or n > 100000 for n in args.counts)
            or len(set(args.counts)) != len(args.counts) or args.timeout < 1):
        parser.error("Invalid counts or timeout")
    gui, cli, scene, root = (p.resolve() for p in (args.gui, args.cli, args.scene, args.output))
    if not all(p.is_file() for p in (gui, cli, scene)):
        parser.error("Missing executable or startup scene")
    root.mkdir(parents=True, exist_ok=False)
    meta = {"schema": "tonatiuhpp.construction-diagnostics.v1",
            "gui_sha256": digest(gui), "cli_sha256": digest(cli),
            "scene_sha256": digest(scene), "require_coin_timing": args.require_coin_timing,
            "require_gui_event_timing": args.require_gui_event_timing, "rows": []}
    (root / "summary.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    for count in args.counts:
        for mode in ("headless", "gui"):
            folder = root / f"{count}-{mode}"
            print(f"Starting {mode}: {count:,} mirrors", flush=True)
            if mode == "headless":
                measures = run_headless(cli, folder, count, args.timeout)
            else:
                measures = run_case(gui, scene, folder, count, "on", 8,
                                    args.timeout, diagnostics=True)
            row = collect(folder, count, mode, args.require_coin_timing, args.require_gui_event_timing)
            row.update({key: measures[key] for key in
                        ("script_s", "first_explicit_frame_ms", "wall_s", "peak_sampled_private_mib")})
            meta["rows"].append(row)
            (root / "summary.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
            with (root / "summary.csv").open("w", newline="", encoding="utf-8") as file:
                writer = csv.DictWriter(file, fieldnames=list(row))
                writer.writeheader()
                writer.writerows(meta["rows"])
            print(f"  detached={row['detached_s']:.3f}s, insertion={row['insert_s']:.3f}s, "
                  f"print={row['print_s']:.3f}s", flush=True)
    print(f"Results: {root / 'summary.csv'}")


if __name__ == "__main__":
    main()
