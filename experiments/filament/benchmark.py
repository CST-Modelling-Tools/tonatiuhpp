#!/usr/bin/env python3
"""Run the isolated, visible Filament benchmark sequentially."""
import argparse
import csv
import json
import math
from pathlib import Path
import statistics
import subprocess


AA_MODES = ("none", "msaa4", "msaa8", "post", "fxaa", "taa")


def summarize(report, count, shadows, frames, warmup, backend, map_size, cascades, stable, aa="none"):
    if aa not in AA_MODES:
        raise ValueError(f"Unknown AA mode: {aa}")
    samples = {"msaa4": 4, "msaa8": 8}.get(aa, 1)
    post = aa in {"post", "fxaa", "taa"}
    if (report.get("schema") != "tonatiuhpp.filament-prototype.v2"
            or report.get("status") != "PASS"
            or report.get("aa_mode") != aa
            or report.get("aa_configured") is not True
            or type(report.get("msaa_configured_samples")) is not int
            or report.get("msaa_configured_samples") != samples
            or report.get("fxaa_enabled") is not (aa == "fxaa")
            or report.get("taa_enabled") is not (aa == "taa")
            or report.get("post_processing") is not post
            or report.get("mirror_count") != count
            or report.get("shadows_requested") is not (shadows == "on")
            or report.get("shadowing_enabled") is not (shadows == "on")
            or report.get("cpu_pick_verified") is not True
            or report.get("warmup_intervals") != warmup
            or report.get("backend") not in {"opengl", "vulkan", "metal"}
            or (backend != "auto" and report.get("backend") != backend)
            or report.get("shadow_map_size") != map_size
            or report.get("shadow_cascades") != cascades
            or report.get("stable_shadows") is not (stable == "on")
            or report.get("sdk_target") != "v1.82.0"):
        raise ValueError(f"Unverified workload: {report}")
    values = report["frame_ns"]
    if len(values) != frames or any(type(v) not in (int, float)
                                    or not math.isfinite(v) or v <= 0 for v in values):
        raise ValueError("Invalid submission intervals")
    for key in ("matrix_payload_bytes", "assembly_ms", "first_submit_ms", "width_px",
                "height_px", "batch_capacity", "batch_count"):
        v = report[key]
        if type(v) not in (float, int) or not math.isfinite(v) or v <= 0:
            raise ValueError(f"Invalid {key}")
    capacity = report["batch_capacity"]
    batches = report["batch_count"]
    skipped = report["skipped_begin_frame"]
    if (int(capacity) != capacity or int(batches) != batches
            or not math.ceil(count / capacity) <= batches <= count
            or report["matrix_payload_bytes"] != count * 64
            or report["width_px"] < 320 or report["height_px"] < 240
            or type(skipped) not in (int, float) or not math.isfinite(skipped)
            or skipped < 0 or int(skipped) != skipped):
        raise ValueError("Invalid capacity, payload, viewport or skipped-frame count")
    ms = sorted(v / 1e6 for v in values)
    return {
        "mirror_count": count, "shadows": shadows, "backend": report["backend"],
        "aa_mode": aa, "msaa_configured_samples": samples, "post_processing": post,
        "qt_version": report["qt_version"], "frames": frames,
        "width_px": report["width_px"], "height_px": report["height_px"],
        "shadow_map_size": map_size, "shadow_cascades": cascades, "stable": stable,
        "batch_capacity": int(capacity), "batch_count": int(batches),
        "matrix_payload_mib": report["matrix_payload_bytes"] / 2**20,
        "assembly_ms": report["assembly_ms"],
        "first_submit_ms": report["first_submit_ms"],
        "median_frame_ms": statistics.median(ms),
        "p95_frame_ms": ms[math.ceil(0.95 * len(ms)) - 1],
        "submissions_per_s": 1000 / statistics.mean(ms),
        "skipped_begin_frame": int(skipped), "cpu_pick_verified": True,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--counts", nargs="+", type=int, default=[1000, 10000, 70000, 100000])
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument("--warmup", type=int, default=30)
    parser.add_argument("--repeats", type=int, default=2)
    parser.add_argument("--backend", choices=["auto", "opengl", "vulkan", "metal"], default="auto")
    parser.add_argument("--aa", choices=AA_MODES, default="none")
    parser.add_argument("--map-size", type=int, choices=[1024, 2048, 4096], default=2048)
    parser.add_argument("--cascades", type=int, choices=range(1, 5), default=4)
    parser.add_argument("--stable", choices=["on", "off"], default="on")
    parser.add_argument("--timeout", type=int, default=180)
    args = parser.parse_args()
    if (not all(1 <= n <= 1000000 for n in args.counts)
            or len(set(args.counts)) != len(args.counts)
            or not 1 <= args.frames <= 10000 or not 5 <= args.warmup <= 10000
            or args.repeats < 1 or args.timeout < 1):
        parser.error("Invalid counts, frames, warmup, repeats or timeout")
    exe = args.exe.resolve(strict=True)
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    with (root / "summary.csv").open("w", newline="", encoding="utf-8") as file:
        writer = None
        for count in args.counts:
            for repeat in range(1, args.repeats + 1):
                order = ("on", "off") if repeat % 2 else ("off", "on")
                for shadows in order:
                    case = root / f"{count}-{shadows}-{repeat}"
                    case.mkdir()
                    report = case / "report.json"
                    command = [str(exe), "--count", str(count), "--shadows", shadows,
                               "--frames", str(args.frames), "--warmup", str(args.warmup),
                               "--backend", args.backend, "--aa", args.aa, "--map-size", str(args.map_size),
                               "--cascades", str(args.cascades), "--stable", args.stable,
                               "--output", str(report)]
                    print(f"{count:,} heliostats, shadows {shadows}, AA {args.aa}, repeat {repeat}", flush=True)
                    with (case / "console.log").open("wb") as log:
                        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT,
                                       timeout=args.timeout, check=True)
                    row = summarize(json.loads(report.read_text(encoding="utf-8")), count,
                                    shadows, args.frames, args.warmup, args.backend,
                                    args.map_size, args.cascades, args.stable, args.aa)
                    row["repeat"] = repeat
                    if writer is None:
                        writer = csv.DictWriter(file, fieldnames=row.keys())
                        writer.writeheader()
                    writer.writerow(row)
                    file.flush()
                    print(f"  {row['backend']}: {row['median_frame_ms']:.2f} ms; "
                          f"p95 {row['p95_frame_ms']:.2f} ms; {row['batch_count']} batches",
                          flush=True)
    print(f"Results: {root / 'summary.csv'}")


if __name__ == "__main__":
    main()
