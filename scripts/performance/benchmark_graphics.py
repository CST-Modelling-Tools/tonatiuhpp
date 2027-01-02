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


def fixture(count, diagnostics=False, surface="planar"):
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
    if surface == "parabolic":
        source = source.replace("    shape.insertSurface('Planar');",
            "    var optical = shape.insertSurface('Parabolic');\n"
            "    optical.setParameter('fX', String(100 + i * 0.01));\n"
            "    optical.setParameter('fY', String(100 + i * 0.01));")
    elif surface != "planar":
        raise ValueError(f"Unknown surface workload: {surface}")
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


def summarize_render_diagnostics(report, shadows, frames):
    modes = ["full_async", "full_sync", "away_sync"]
    if shadows == "off":
        modes += ["full_culling_sync", "away_culling_sync", "invisible_sync"]
    sections = report.get("render_diagnostics")
    if not isinstance(sections, list) or any(not isinstance(s, dict) for s in sections):
        raise ValueError("Missing or invalid render diagnostic sections")
    if [section.get("mode") for section in sections] != modes:
        raise ValueError("Unexpected render diagnostic modes")
    result = []
    gl_identity = None
    numeric = ("camera_ns", "render_ns", "action_ns", "pre_wait_ns", "post_wait_ns")
    for section in sections:
        mode = section["mode"]
        if section.get("synchronized") is not (mode != "full_async"):
            raise ValueError(f"Inconsistent synchronization: {mode}")
        identity = tuple(section.get(k) for k in ("gl_vendor", "gl_renderer", "gl_version"))
        if any(not isinstance(v, str) or not v.strip() for v in identity):
            raise ValueError(f"Missing OpenGL identity: {mode}")
        if gl_identity is not None and identity != gl_identity:
            raise ValueError("OpenGL implementation changed across diagnostic modes")
        gl_identity = identity
        if type(section.get("draw_style")) is not int or type(section.get("selection_culling")) is not int:
            raise ValueError(f"Missing visualization state: {mode}")
        if (section["selection_culling"] != sections[0]["selection_culling"]) != ("culling" in mode):
            raise ValueError(f"Unexpected selection culling state: {mode}")
        if (section["draw_style"] != sections[0]["draw_style"]) != (mode == "invisible_sync"):
            raise ValueError(f"Unexpected draw style: {mode}")
        samples = section.get("samples")
        if not isinstance(samples, list) or len(samples) != frames:
            raise ValueError(f"Unexpected diagnostic sample count: {mode}")
        outside = []
        for sample in samples:
            if not isinstance(sample, dict) or any(
                type(sample.get(k)) not in (int, float) or
                not math.isfinite(sample[k]) or sample[k] < 0 for k in numeric
            ):
                raise ValueError(f"Invalid render diagnostic times: {mode}")
            if (type(sample.get("action_calls")) is not int or sample["action_calls"] < 1
                    or sample["action_ns"] <= 0 or sample["render_ns"] <= 0):
                raise ValueError(f"Missing actual GL action: {mode}")
            if mode == "full_async" and (sample["pre_wait_ns"] or sample["post_wait_ns"]):
                raise ValueError("Unexpected GPU synchronization in async sample")
            rest = sample["render_ns"] - sum(sample[k] for k in
                ("action_ns", "pre_wait_ns", "post_wait_ns"))
            if rest < 0:
                raise ValueError(f"GL action timings exceed render call: {mode}")
            outside.append(rest / 1e6)
        row = {"mode": mode, "frames": frames, "gl_vendor": identity[0],
               "gl_renderer": identity[1], "gl_version": identity[2],
               "selection_culling": section["selection_culling"], "draw_style": section["draw_style"]}
        for key in numeric:
            row["median_" + key.replace("_ns", "_ms")] = statistics.median(sample[key] for sample in samples) / 1e6
        render_ms = sorted(sample["render_ns"] / 1e6 for sample in samples)
        row["p95_render_ms"] = render_ms[math.ceil(0.95 * frames) - 1]
        row["median_outside_action_ms"] = statistics.median(outside)
        row["median_action_calls"] = statistics.median(sample["action_calls"] for sample in samples)
        result.append(row)
    return result


def summarize_instancing_probe(report, count, frames, surface):
    probe = report.get("instancing_probe")
    if not isinstance(probe, dict) or report.get("coin_after_instancing_probe") is not True:
        raise ValueError("Missing isolated instancing probe or subsequent Coin traversal")
    row = {"status": probe.get("status"), "reason": probe.get("reason", ""),
           "context_major": probe.get("context_major"), "context_minor": probe.get("context_minor"),
           "context_profile": probe.get("context_profile"), "gl_vendor": probe.get("gl_vendor"),
           "gl_renderer": probe.get("gl_renderer"), "gl_version": probe.get("gl_version"),
           "width_px": report["viewport_width_px"], "height_px": report["viewport_height_px"],
           "individual_draw_calls": None, "instanced_draw_calls": None,
           "individual_median_ms": None, "instanced_median_ms": None,
           "paired_median_speedup": None, "minimum_visible_pixels": None,
           "max_different_pixels": None}
    if row["status"] == "UNAVAILABLE":
        if not isinstance(row["reason"], str) or not row["reason"]:
            raise ValueError("Unavailable probe must explain capability failure")
        return row
    if (row["status"] != "PASS" or probe.get("mirror_count") != count
            or probe.get("frames") != frames or probe.get("surface") != surface
            or probe.get("individual_draw_calls") != count or probe.get("instanced_draw_calls") != 1
            or probe.get("width_px") != row["width_px"] or probe.get("height_px") != row["height_px"]
            or any(not isinstance(row[k], str) or not row[k] for k in
                   ("gl_vendor", "gl_renderer", "gl_version"))
            or type(row["context_major"]) is not int or type(row["context_minor"]) is not int
            or (row["context_major"], row["context_minor"]) < (3, 3)):
        raise ValueError("Invalid instancing probe identity or workload")
    samples = probe.get("samples")
    if not isinstance(samples, list) or len(samples) != frames:
        raise ValueError("Invalid instancing sample inventory")
    for i, sample in enumerate(samples):
        if (not isinstance(sample, dict)
                or any(type(sample.get(k)) not in (int, float) or
                       not math.isfinite(sample[k]) or sample[k] <= 0
                       for k in ("individual_ns", "instanced_ns"))
                or type(sample.get("visible_pixels")) is not int
                or not row["width_px"] * row["height_px"] // 100 <= sample["visible_pixels"] <= row["width_px"] * row["height_px"]
                or type(sample.get("different_pixels")) is not int
                or sample["different_pixels"] != 0
                or sample.get("instanced_first") is not bool(i % 2)):
            raise ValueError("Invalid probe timings, draw order or pixel equivalence")
    row.update(individual_draw_calls=count, instanced_draw_calls=1,
               individual_median_ms=statistics.median(s["individual_ns"] for s in samples)/1e6,
               instanced_median_ms=statistics.median(s["instanced_ns"] for s in samples)/1e6,
               paired_median_speedup=statistics.median(s["individual_ns"]/s["instanced_ns"] for s in samples),
               minimum_visible_pixels=min(s["visible_pixels"] for s in samples),
               max_different_pixels=0)
    return row


def write_csv(path, rows):
    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def run_case(gui, scene, folder, count, shadows, frames, timeout,
             diagnostics=False, surface="planar", render_diagnostics=False, instancing_probe=False):
    folder.mkdir()
    script = folder / "field.tnhpps"
    script.write_text(fixture(count, diagnostics, surface), encoding="utf-8")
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
    if render_diagnostics:
        raise ValueError("Internal OpenGL action diagnostics were removed; use an external profiler")
    if instancing_probe:
        env["TONATIUHPP_GRAPHICS_INSTANCING_PROBE"] = "1"
        env["TONATIUHPP_GRAPHICS_PROBE_SURFACE"] = surface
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
    if render_diagnostics:
        diagnostic_rows = summarize_render_diagnostics(report, shadows, frames)
        write_csv(folder / "render-diagnostics.csv", diagnostic_rows)
    if instancing_probe:
        probe_row = summarize_instancing_probe(report, count, frames, surface)
        write_csv(folder / "instancing-probe.csv", [probe_row])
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
    parser.add_argument("--surface", choices=["planar", "parabolic"], default="planar")
    parser.add_argument("--render-diagnostics", action="store_true",
                        help="Measure extra synchronized GL and visibility controls")
    parser.add_argument("--instancing-probe", action="store_true",
                        help="Additional isolated GL submission experiment; requires shadows off")
    args = parser.parse_args()
    if args.render_diagnostics:
        parser.error("--render-diagnostics was retired; use an external graphics profiler")
    if args.instancing_probe and args.shadows != ["off"]:
        parser.error("--instancing-probe requires --shadows off")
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
    meta["surface"] = args.surface
    meta["render_diagnostics"] = args.render_diagnostics
    meta["instancing_probe"] = args.instancing_probe
    save()
    all_diagnostics = []
    all_instancing = []
    for count in args.counts:
        for repeat in range(1, args.repeats+1):
            order = args.shadows if repeat % 2 else args.shadows[::-1]
            for shadows in order:
                folder = root / f"{count}-{shadows}-{repeat}"
                row = run_case(gui, scene, folder, count, shadows, args.frames, args.timeout,
                               surface=args.surface, render_diagnostics=args.render_diagnostics,
                               instancing_probe=args.instancing_probe)
                if args.render_diagnostics:
                    native = json.loads((folder / "native_report.json").read_text(encoding="utf-8"))
                    for diagnostic in summarize_render_diagnostics(native, shadows, args.frames):
                        all_diagnostics.append({"mirror_count": count, "shadows": shadows,
                                                "surface": args.surface, "repeat": repeat, **diagnostic})
                    write_csv(root / "render-diagnostics.csv", all_diagnostics)
                if args.instancing_probe:
                    native = json.loads((folder / "native_report.json").read_text(encoding="utf-8"))
                    probe = summarize_instancing_probe(native, count, args.frames, args.surface)
                    all_instancing.append({"mirror_count": count, "surface": args.surface,
                                           "repeat": repeat, **probe})
                    write_csv(root / "instancing-probe.csv", all_instancing)
                    print(f"  Isolated instancing: {probe['status']}; "
                          f"paired speedup {probe['paired_median_speedup']}; {probe['reason']}", flush=True)
                row["repeat"] = repeat
                meta["rows"].append(row)
                save()
                print(f"{count:,} / shadows {shadows}: median {row['median_frame_ms']:.2f} ms; "
                      f"p95 {row['p95_frame_ms']:.2f} ms; {row['render_calls_per_s']:.2f} calls/s", flush=True)
    print(f"Results: {root / 'summary.csv'}")


if __name__ == "__main__":
    main()
