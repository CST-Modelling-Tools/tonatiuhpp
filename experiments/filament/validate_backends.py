#!/usr/bin/env python3
"""Isolated native-backend smoke checks; visual acceptance is separate."""
import argparse
import csv
from datetime import datetime, timezone
import json
from pathlib import Path
import platform
import subprocess
import sys

import psutil

from benchmark import summarize
from benchmark_matrix import sample_process, sha256, write_json

PLATFORM_BACKENDS = {
    "Windows": ("opengl", "vulkan"),
    "Linux": ("opengl", "vulkan"),
    "Darwin": ("metal",),
}
AA_MODES = ("none", "msaa4")


def default_backends(system):
    if system not in PLATFORM_BACKENDS:
        raise ValueError(f"Unsupported platform: {system}")
    return ("auto",) + PLATFORM_BACKENDS[system]


def plan_cases(backends, counts):
    for backend in backends:
        for count in counts:
            for aa in AA_MODES:
                for shadows in ("on", "off"):
                    yield backend, count, aa, shadows


def check_report(report, backend, system, count, aa, shadows, frames, warmup):
    row = summarize(report, count, shadows, frames, warmup, backend, 2048, 4, "on", aa)
    if row["backend"] not in PLATFORM_BACKENDS[system]:
        raise ValueError(f"Unexpected resolved backend on {system}: {row['backend']}")
    return row


def execute_case(exe, case, system, backend, count, aa, shadows, frames, warmup, timeout):
    report_path = case / "report.json"
    command = [str(exe), "--backend", backend, "--count", str(count),
               "--aa", aa, "--shadows", shadows, "--frames", str(frames),
               "--warmup", str(warmup), "--map-size", "2048",
               "--cascades", "4", "--stable", "on", "--output", str(report_path)]
    write_json(case / "command.json", command)
    memory = sample_process(command, case, timeout, 0.1)
    report = json.loads(report_path.read_text(encoding="utf-8"))
    row = check_report(report, backend, system, count, aa, shadows, frames, warmup)
    return row | memory


def run_validation(exe, root, system, backends, counts, frames, warmup, timeout):
    material = exe.with_name("heliostat.filamat").resolve(strict=True)
    hashes = {str(path): sha256(path) for path in (exe, material)}
    root.mkdir(parents=True, exist_ok=False)
    plan = list(plan_cases(backends, counts))
    write_json(root / "manifest.json", {
        "schema": "tonatiuhpp.filament-m23.v1",
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "platform": platform.platform(), "system": system, "machine": platform.machine(),
        "files_sha256": hashes, "cases": plan, "frames": frames, "warmup": warmup,
        "scope": "Native initialization and configuration only; visual correctness, "
                 "hardware acceleration and scientific acceptance are not assessed.",
    })
    signatures = {}
    fields = ("requested_backend", "resolved_backend", "mirror_count", "aa_mode",
              "shadows", "configuration_status", "visual_status", "qt_version",
              "width_px", "height_px", "median_frame_ms", "p95_frame_ms",
              "peak_sampled_rss_mib", "error", "case_directory")
    failed = 0
    with (root / "backend-validation.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=fields)
        writer.writeheader()
        for index, (backend, count, aa, shadows) in enumerate(plan, 1):
            case = root / f"{index:03d}-{backend}-{count}-{aa}-{shadows}"
            case.mkdir()
            result = dict(requested_backend=backend, mirror_count=count, aa_mode=aa,
                          shadows=shadows, visual_status="NOT_ASSESSED", case_directory=case.name)
            print(f"[{index}/{len(plan)}] {backend}, {count:,}, {aa}, shadows {shadows}", flush=True)
            try:
                row = execute_case(exe, case, system, backend, count, aa, shadows,
                                   frames, warmup, timeout)
                signature = tuple(row[k] for k in ("backend", "qt_version", "width_px", "height_px"))
                if backend in signatures and signatures[backend] != signature:
                    raise ValueError("Resolved backend, Qt version or viewport changed within backend")
                signatures[backend] = signature
                result.update(resolved_backend=row["backend"], configuration_status="PASS",
                              **{k: row[k] for k in ("qt_version", "width_px", "height_px",
                                                      "median_frame_ms", "p95_frame_ms",
                                                      "peak_sampled_rss_mib")})
            except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError, psutil.Error) as error:
                failed += 1
                result.update(configuration_status="FAIL", error=str(error))
                print(f"  FAIL: {error}", flush=True)
            else:
                print(f"  PASS (configuration only): {row['backend']}", flush=True)
            writer.writerow(result)
            file.flush()
    if {str(path): sha256(path) for path in (exe, material)} != hashes:
        raise ValueError("Executable or material changed during validation")
    write_json(root / "completed.json", {
        "cases": len(plan), "configuration_passed": len(plan) - failed,
        "configuration_failed": failed, "visual_status": "NOT_ASSESSED",
        "finished_utc": datetime.now(timezone.utc).isoformat(),
    })
    print(f"Configuration: {len(plan) - failed} passed, {failed} failed; "
          f"visual acceptance NOT ASSESSED. Evidence: {root}", flush=True)
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--backends", nargs="+", choices=("auto", "opengl", "vulkan", "metal"))
    parser.add_argument("--counts", nargs="+", type=int, default=[1000, 70000])
    parser.add_argument("--frames", type=int, default=15)
    parser.add_argument("--warmup", type=int, default=10)
    parser.add_argument("--timeout", type=int, default=120)
    args = parser.parse_args()
    system = platform.system()
    try:
        allowed = default_backends(system)
    except ValueError as error:
        parser.error(str(error))
    backends = args.backends or allowed
    if (len(set(backends)) != len(backends) or any(b not in allowed for b in backends)
            or len(set(args.counts)) != len(args.counts)
            or not all(1 <= n <= 1000000 for n in args.counts)
            or not 1 <= args.frames <= 10000 or not 5 <= args.warmup <= 10000 or args.timeout < 1):
        parser.error("Invalid or unsupported platform backend, counts or timing options")
    return run_validation(args.exe.resolve(strict=True), args.output.resolve(), system,
                          backends, args.counts, args.frames, args.warmup, args.timeout)


if __name__ == "__main__":
    sys.exit(main())
