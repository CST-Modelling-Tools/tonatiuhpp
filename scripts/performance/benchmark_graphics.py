#!/usr/bin/env python3
"""Measure a real, visible Tonatiuh++ GUI with the optional native driver."""
import argparse
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess
import time

try:
    import psutil
except ImportError:
    psutil = None


def fixture(count, diagnostics=False):
    # Independent authored shapes with distinct occurrences and transforms.
    # This is a rendering workload, not an optical plant simulation.
    source = f"""var root = new NodeObject;
root.setName('GraphicsBenchmark');
var field = root.createNode('Field');
var n = {count};
var columns = Math.ceil(Math.sqrt(n));
var rows = Math.ceil(n / columns);
for (var i = 0; i < n; ++i) {{
    var h = field.createNode('H' + i);
    var x = 8 * (i % columns - (columns - 1) / 2);
    var y = 8 * (Math.floor(i / columns) - (rows - 1) / 2);
    h.setParameter('translation', x + ' ' + y + ' 2');
    h.setParameter('rotation', '1 0 0 ' + (10 + 5 * (i % 5)));
    var shape = h.createShape();
    shape.setName('Shape');
    shape.insertSurface('Planar');
    var profile = shape.insertProfile('Box');
    profile.setParameter('uSize', '6');
    profile.setParameter('vSize', '4.28');
    shape.insertMaterial('Specular');
}}
tn.Clear();
tn.InsertScene(root);
print('GRAPHICS BENCHMARK FIXTURE PASS');
"""
    if not diagnostics:
        return source
    # Script-only coarse checkpoints. Distinct files preserve prior progress
    # even if the native process is killed during a later write.
    prefix = """var constructionStart = Date.now();
var constructionCheckpointIndex = 0;
function constructionCheckpoint(stage, completed) {
    var data = new DataObject;
    data.addRow('stage,completed,elapsed_ms');
    data.addRow(stage + ',' + completed + ',' + (Date.now() - constructionStart));
    var name = 'construction-progress-' + (++constructionCheckpointIndex) + '.csv';
    if (!data.write(name)) throw new Error('Cannot write ' + name);
}
constructionCheckpoint('detached_begin', 0);
"""
    source = source.replace("    shape.insertMaterial('Specular');",
        """    shape.insertMaterial('Specular');
    if ((i + 1) % 5000 === 0 || i + 1 === n)
        constructionCheckpoint('detached_progress', i + 1);""")
    source = source.replace("tn.Clear();", """constructionCheckpoint('detached_end', n);
constructionCheckpoint('clear_begin', n);
tn.Clear();
constructionCheckpoint('clear_end', n);""")
    source = source.replace("tn.InsertScene(root);", """constructionCheckpoint('insert_begin', n);
tn.InsertScene(root);
constructionCheckpoint('insert_end', n);""")
    source = source.replace("print('GRAPHICS BENCHMARK FIXTURE PASS');",
        """constructionCheckpoint('print_begin', n);
print('GRAPHICS BENCHMARK FIXTURE PASS');
constructionCheckpoint('print_end', n);""")
    return prefix + source


def summarize(report, count, shadows, frames):
    if (report.get("status") != "PASS" or
            report.get("mode") != "graphics-benchmark" or
            report.get("mirror_count") != count or report.get("shadows") != shadows or
            report.get("shadow_group_active") is not (shadows == "on") or
            report.get("gl_traversal_verified") is not True or
            report.get("viewport_source") != "SoGLRenderAction" or
            report.get("isolated_settings_verified") is not True):
        raise ValueError(f"Native report did not verify requested workload: {report}")
    values = report.get("frame_ns", [])
    if len(values) != frames or any(not isinstance(v, (int, float)) or
                                    not math.isfinite(v) or v <= 0 for v in values):
        raise ValueError("Invalid frame samples")
    for key in ("script_execution_ns", "first_explicit_frame_ns",
                "viewport_width_px", "viewport_height_px"):
        if not isinstance(report.get(key), (int, float)) or not math.isfinite(report[key]) or report[key] <= 0:
            raise ValueError(f"Invalid native metric: {key}")
    if report["viewport_width_px"] < 320 or report["viewport_height_px"] < 240:
        raise ValueError("Render viewport too small for representative timing")
    ms = sorted(v / 1e6 for v in values)
    return {
        "mirror_count": count, "shadows": shadows, "frames": frames,
        "width_px": report["viewport_width_px"], "height_px": report["viewport_height_px"],
        "script_s": report["script_execution_ns"] / 1e9,
        "first_explicit_frame_ms": report["first_explicit_frame_ns"] / 1e6,
        "median_frame_ms": statistics.median(ms),
        "p95_frame_ms": ms[math.ceil(0.95 * len(ms)) - 1],
        "max_frame_ms": ms[-1], "render_calls_per_s": 1000 / statistics.mean(ms),
    }


def digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest() if hasattr(hashlib, "file_digest") else hashlib.sha256(file.read()).hexdigest()


def construction_progress(folder):
    rows = []
    for path in sorted(folder.glob("construction-progress-*.csv"),
                       key=lambda p: int(p.stem.rsplit("-", 1)[1])):
        try:
            with path.open(encoding="utf-8-sig", newline="") as file:
                records = list(csv.DictReader(file))
            if len(records) != 1:
                continue
            row = records[0]
            rows.append((path.name, row["stage"], int(row["completed"]), int(row["elapsed_ms"])))
        except (OSError, KeyError, TypeError, ValueError):
            continue
    return rows


def show_construction_progress(folder, seen):
    for name, stage, completed, ms in construction_progress(folder):
        if name not in seen:
            print(f"  {stage}: {completed:,} mirrors, {ms/1000:.3f}s", flush=True)
            seen.add(name)


def run_case(gui, scene, folder, count, shadows, frames, timeout, diagnostics=False):
    folder.mkdir()
    script = folder / "field.tnhpps"
    script.write_text(fixture(count, diagnostics), encoding="utf-8")
    settings = folder / "settings"
    settings.mkdir()
    report_path = folder / "native_report.json"
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(("TONATIUHPP_NATIVE_GUI_", "TONATIUHPP_GRAPHICS_"))
           and k != "TONATIUHPP_CONSTRUCTION_DIAGNOSTICS"}
    env.update(TONATIUHPP_NATIVE_GUI_REPORT=str(report_path),
               TONATIUHPP_NATIVE_GUI_MODE="graphics-benchmark",
               TONATIUHPP_NATIVE_GUI_EXPORT_DIR=str(folder),
               TONATIUHPP_NATIVE_GUI_SCRIPT=str(script),
               TONATIUHPP_NATIVE_GUI_SETTINGS_DIR=str(settings),
               TONATIUHPP_GRAPHICS_COUNT=str(count),
               TONATIUHPP_GRAPHICS_FRAMES=str(frames),
               TONATIUHPP_GRAPHICS_SHADOWS=shadows)
    if diagnostics:
        env["TONATIUHPP_CONSTRUCTION_DIAGNOSTICS"] = "1"
    env["XDG_CONFIG_HOME"] = str(settings)
    if os.name == "nt":
        env["APPDATA"] = env["LOCALAPPDATA"] = str(settings)
    print(f"Starting {count:,} mirrors, shadows {shadows}: {folder}", flush=True)
    samples = []
    started = time.monotonic()
    seen_progress = set()
    with (folder / "stdout.txt").open("wb") as out, (folder / "stderr.txt").open("wb") as err:
        proc = subprocess.Popen([str(gui), str(scene)], cwd=folder, env=env, stdout=out, stderr=err)
        try:
            monitor = None
            if psutil:
                try:
                    monitor = psutil.Process(proc.pid)
                except (psutil.NoSuchProcess, psutil.AccessDenied):
                    pass
            while proc.poll() is None:
                seconds = time.monotonic() - started
                if seconds > timeout:
                    raise TimeoutError(f"GUI benchmark exceeded {timeout}s: {folder}")
                if monitor:
                    try:
                        info = monitor.memory_info()
                        samples.append({"seconds": seconds, "rss_mib": info.rss / 2**20,
                                        "private_mib": getattr(info, "private", 0) / 2**20
                                        if hasattr(info, "private") else None})
                    except (psutil.NoSuchProcess, psutil.AccessDenied):
                        monitor = None
                if diagnostics:
                    show_construction_progress(folder, seen_progress)
                time.sleep(0.25)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            (folder / "memory.json").write_text(json.dumps(samples, indent=2), encoding="utf-8")
            if diagnostics:
                show_construction_progress(folder, seen_progress)
    if proc.returncode != 0:
        raise RuntimeError(f"GUI exited {proc.returncode}; inspect {folder}")
    if not report_path.is_file():
        raise RuntimeError("No native report; check BUILD_TESTING and TONATIUHPP_ENABLE_GUI_BENCHMARK")
    report = json.loads(report_path.read_text(encoding="utf-8"))
    row = summarize(report, count, shadows, frames)
    row["wall_s"] = time.monotonic() - started
    row["peak_sampled_rss_mib"] = max((s["rss_mib"] for s in samples), default=None)
    row["peak_sampled_private_mib"] = max((s["private_mib"] for s in samples if s["private_mib"] is not None), default=None)
    row["memory_samples"] = len(samples)
    row["fixture_sha256"] = digest(script)
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gui", type=Path, required=True)
    parser.add_argument("--scene", type=Path, required=True, help="Small startup scene, replaced by fixture")
    parser.add_argument("--output", type=Path, required=True, help="New results folder")
    parser.add_argument("--counts", type=int, nargs="+", default=[1000, 10000, 70000, 100000])
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument("--repeats", type=int, default=1)
    parser.add_argument("--timeout", type=int, default=1200, help="Seconds per process")
    parser.add_argument("--shadows", nargs="+", choices=["on", "off"], default=["on", "off"])
    args = parser.parse_args()
    if (any(n < 1 or n > 100000 for n in args.counts) or len(set(args.counts)) != len(args.counts)
            or len(set(args.shadows)) != len(args.shadows)
            or not 8 <= args.frames <= 1000 or args.repeats < 1 or args.timeout < 1):
        parser.error("Invalid counts, frames, shadows, repeats or timeout")
    gui, scene, root = args.gui.resolve(), args.scene.resolve(), args.output.resolve()
    if not gui.is_file() or not scene.is_file():
        parser.error("GUI binary or startup scene not found")
    root.mkdir(parents=True, exist_ok=False)
    meta = {"schema": "tonatiuhpp.graphics-benchmark.v1", "gui": str(gui),
            "gui_sha256": digest(gui), "startup_scene_sha256": digest(scene),
            "platform": platform.platform(), "processor": platform.processor(),
            "psutil_available": psutil is not None, "rows": []}
    if not psutil:
        print("Memory sampling unavailable: install psutil in the current Python environment.", flush=True)
    def save():
        (root / "summary.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
        if meta["rows"]:
            with (root / "summary.csv").open("w", newline="", encoding="utf-8") as file:
                writer = csv.DictWriter(file, fieldnames=list(meta["rows"][0]))
                writer.writeheader()
                writer.writerows(meta["rows"])
    save()
    for count in args.counts:
        for repeat in range(1, args.repeats+1):
            order = args.shadows if repeat % 2 else args.shadows[::-1]
            for shadows in order:
                row = run_case(gui, scene, root / f"{count}-{shadows}-{repeat}", count, shadows, args.frames, args.timeout)
                row["repeat"] = repeat
                meta["rows"].append(row)
                save()
                print(f"{count:,} / shadows {shadows}: median {row['median_frame_ms']:.2f} ms; "
                      f"p95 {row['p95_frame_ms']:.2f} ms; {row['render_calls_per_s']:.2f} calls/s", flush=True)
    print(f"Results: {root / 'summary.csv'}")


if __name__ == "__main__":
    main()
