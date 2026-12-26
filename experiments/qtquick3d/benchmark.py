#!/usr/bin/env python3
"""Sequential, visible Qt Quick 3D benchmark; no third-party Python packages."""
import argparse
import csv
import json
import math
import os
from pathlib import Path
import statistics
import subprocess


def summarize(report, count, shadows, frames, warmup, backend):
    if (report.get("schema") != "tonatiuhpp.quick3d-prototype.v1"
            or report.get("status") != "PASS"
            or report.get("mirror_count") != count
            or report.get("shadows_requested") is not (shadows == "on")
            or report.get("pick_verified") is not True
            or report.get("warmup_intervals") != warmup
            or report.get("backend") not in {"opengl", "d3d11", "metal", "vulkan"}
            or (backend != "auto" and report.get("backend") != backend)):
        raise ValueError(f"Unverified workload: {report}")
    values = report["frame_ns"]
    if len(values) != frames or any(type(v) not in (int, float)
                                    or not math.isfinite(v) or v <= 0 for v in values):
        raise ValueError("Invalid frame intervals")
    for key in ("instance_bytes", "table_construction_ms", "first_swap_ms",
                "width_px", "height_px"):
        v = report[key]
        if type(v) not in (float, int) or not math.isfinite(v) or v <= 0:
            raise ValueError(f"Invalid {key}")
    if report["width_px"] < 320 or report["height_px"] < 240:
        raise ValueError("Viewport too small")
    ms = sorted(v / 1e6 for v in values)
    return {
        "mirror_count": count, "shadows": shadows, "backend": report["backend"],
        "qt_version": report["qt_version"], "frames": frames,
        "width_px": report["width_px"], "height_px": report["height_px"],
        "instance_mib": report["instance_bytes"] / 2**20,
        "table_ms": report["table_construction_ms"],
        "first_swap_ms": report["first_swap_ms"],
        "median_frame_ms": statistics.median(ms),
        "p95_frame_ms": ms[math.ceil(0.95 * len(ms)) - 1],
        "swaps_per_s": 1000 / statistics.mean(ms), "pick_verified": True,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--counts", nargs="+", type=int, default=[1000, 10000, 70000, 100000])
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument("--warmup", type=int, default=30)
    parser.add_argument("--repeats", type=int, default=2)
    parser.add_argument("--backend", choices=["auto", "opengl", "d3d11", "metal", "vulkan"], default="auto")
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
    env = os.environ.copy()
    # Do not silently inherit a software scene graph or a different RHI backend.
    env.pop("QT_QUICK_BACKEND", None)
    env.pop("QSG_RHI_BACKEND", None)
    if args.backend != "auto":
        env["QSG_RHI_BACKEND"] = args.backend
    env["QSG_INFO"] = "1"
    with (root / "summary.csv").open("w", newline="", encoding="utf-8") as csvfile:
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
                               "--output", str(report)]
                    print(f"{count:,} heliostats, shadows {shadows}, repeat {repeat}", flush=True)
                    with (case / "console.log").open("wb") as log:
                        subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT,
                                       timeout=args.timeout, check=True)
                    row = summarize(json.loads(report.read_text(encoding="utf-8")), count, shadows,
                                    args.frames, args.warmup, args.backend)
                    row["repeat"] = repeat
                    if writer is None:
                        writer = csv.DictWriter(csvfile, fieldnames=row.keys())
                        writer.writeheader()
                    writer.writerow(row)
                    csvfile.flush()
                    print(f"  {row['backend']}: {row['median_frame_ms']:.2f} ms; "
                          f"p95 {row['p95_frame_ms']:.2f} ms", flush=True)
    print(f"Results: {root / 'summary.csv'}")


if __name__ == "__main__":
    main()
