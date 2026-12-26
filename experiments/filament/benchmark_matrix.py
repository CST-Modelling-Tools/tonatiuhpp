#!/usr/bin/env python3
"""Matched Filament AA benchmarks with sampled host-process memory."""
import argparse
import csv
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import platform
import statistics
import subprocess
import sys
import time

import psutil

from benchmark import summarize

MODES = ("none", "msaa4", "msaa8")
MIB = 1024 ** 2


def workload_order(counts, repeats):
    """Rotate AA order within each matched block; alternate shadow state order."""
    for count in counts:
        for repeat in range(1, repeats + 1):
            shift = (repeat - 1) % len(MODES)
            modes = MODES[shift:] + MODES[:shift]
            shadows = ("on", "off") if repeat % 2 else ("off", "on")
            for shadow in shadows:
                for mode in modes:
                    yield count, repeat, shadow, mode


def sample_process(command, case, timeout, interval):
    """Sample RSS (and Windows private bytes when exposed) for the child lifetime."""
    samples = []
    start = time.monotonic()
    with (case / "console.log").open("wb") as log, \
            (case / "memory.csv").open("w", newline="", encoding="utf-8") as memory:
        writer = csv.DictWriter(memory, fieldnames=("elapsed_s", "rss_bytes", "private_bytes"))
        writer.writeheader()
        child = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
        try:
            try:
                process = psutil.Process(child.pid)
            except psutil.NoSuchProcess:
                process = None
            while child.poll() is None:
                if process is not None:
                    try:
                        info = process.memory_info()
                    except psutil.NoSuchProcess:
                        process = None
                    else:
                        row = {"elapsed_s": time.monotonic() - start,
                               "rss_bytes": info.rss,
                               "private_bytes": getattr(info, "private", None)}
                        samples.append(row)
                        writer.writerow(row)
                        memory.flush()
                remaining = timeout - (time.monotonic() - start)
                if remaining <= 0:
                    raise subprocess.TimeoutExpired(command, timeout)
                try:
                    child.wait(timeout=min(interval, remaining))
                except subprocess.TimeoutExpired:
                    pass
            if child.returncode:
                raise subprocess.CalledProcessError(child.returncode, command)
        finally:
            if child.poll() is None:
                child.kill()
                child.wait()
    return memory_summary(samples)


def memory_summary(samples):
    positive = [s for s in samples if s["rss_bytes"] > 0]
    if not positive:
        raise ValueError("No valid process RSS samples")
    private = [s["private_bytes"] for s in positive if s["private_bytes"] is not None]
    return {"memory_samples": len(positive),
            "peak_sampled_rss_mib": max(s["rss_bytes"] for s in positive) / MIB,
            "peak_sampled_private_mib": max(private) / MIB if private else None}


def match_signature(row):
    # Same native workload/display/device selection, not the AA mode itself.
    return tuple(row[k] for k in ("backend", "qt_version", "width_px", "height_px",
                                  "shadow_map_size", "shadow_cascades", "stable",
                                  "frames", "batch_capacity"))


def compare(rows):
    """Within each count/shadow group, compare matched repeat blocks to none."""
    groups = {}
    for row in rows:
        key = (row["mirror_count"], row["shadows"])
        block = groups.setdefault(key, {}).setdefault(row["repeat"], {})
        if row["aa_mode"] in block:
            raise ValueError("Duplicate AA case")
        block[row["aa_mode"]] = row
    if not groups:
        raise ValueError("No measurements")
    result = []
    for (count, shadows), blocks in groups.items():
        for block in blocks.values():
            if set(block) != set(MODES):
                raise ValueError("Incomplete matched AA block")
            if len({match_signature(r) for r in block.values()}) != 1:
                raise ValueError("Workload mismatch within AA block")
        if len({match_signature(r) for b in blocks.values() for r in b.values()}) != 1:
            raise ValueError("Workload mismatch between repeats")
        for mode in MODES:
            candidate = [b[mode] for b in blocks.values()]
            baseline = [b["none"] for b in blocks.values()]
            effects = [100 * (r["median_frame_ms"] / b["median_frame_ms"] - 1)
                       for r, b in zip(candidate, baseline)]
            private = [r["peak_sampled_private_mib"] for r in candidate]
            result.append({
                "mirror_count": count, "shadows": shadows, "aa_mode": mode,
                "backend": candidate[0]["backend"], "repeats": len(candidate),
                "median_frame_ms": statistics.median(r["median_frame_ms"] for r in candidate),
                "median_p95_frame_ms": statistics.median(r["p95_frame_ms"] for r in candidate),
                "paired_median_frame_change_pct": statistics.median(effects),
                "min_paired_change_pct": min(effects), "max_paired_change_pct": max(effects),
                "median_peak_sampled_rss_mib": statistics.median(r["peak_sampled_rss_mib"] for r in candidate),
                "median_peak_sampled_private_mib": statistics.median(private)
                if all(v is not None for v in private) else None,
                "total_skipped_begin_frame": sum(r["skipped_begin_frame"] for r in candidate),
            })
    return result


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--counts", nargs="+", type=int, default=[10000, 70000, 100000])
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument("--warmup", type=int, default=30)
    parser.add_argument("--backend", choices=("auto", "opengl", "vulkan", "metal"), default="auto")
    parser.add_argument("--map-size", type=int, choices=(1024, 2048, 4096), default=2048)
    parser.add_argument("--cascades", type=int, choices=range(1, 5), default=4)
    parser.add_argument("--stable", choices=("on", "off"), default="on")
    parser.add_argument("--timeout", type=int, default=180)
    parser.add_argument("--sample-interval", type=float, default=0.1)
    args = parser.parse_args()
    if (not all(1 <= n <= 1000000 for n in args.counts)
            or len(set(args.counts)) != len(args.counts)
            or args.repeats < 1 or not 1 <= args.frames <= 10000
            or not 5 <= args.warmup <= 10000 or args.timeout < 1
            or not math.isfinite(args.sample_interval) or not 0.05 <= args.sample_interval <= 1):
        parser.error("Invalid counts, repeats, frames, warmup, timeout or sample interval")
    exe = args.exe.resolve(strict=True)
    material = exe.with_name("heliostat.filamat").resolve(strict=True)
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    hashes = {str(path): sha256(path) for path in (exe, material)}
    plan = list(workload_order(args.counts, args.repeats))
    write_json(root / "manifest.json", {
        "schema": "tonatiuhpp.filament-m22.v1",
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "platform": platform.platform(), "machine": platform.machine(),
        "python": sys.version, "psutil": psutil.__version__, "files_sha256": hashes,
        "settings": {k: v for k, v in vars(args).items() if k not in ("exe", "output")},
        "plan": plan,
        "memory": "Sampled child process RSS and optional private bytes, not GPU memory",
        "timing": "Successful endFrame submission intervals, not GPU/presentation time",
    })
    rows = []
    signature = None
    with (root / "summary.csv").open("w", newline="", encoding="utf-8") as file:
        writer = None
        for index, (count, repeat, shadows, mode) in enumerate(plan, 1):
            case = root / f"{index:03d}-{count}-{shadows}-{mode}-r{repeat}"
            case.mkdir()
            report = case / "report.json"
            command = [str(exe), "--count", str(count), "--shadows", shadows, "--aa", mode,
                       "--frames", str(args.frames), "--warmup", str(args.warmup),
                       "--backend", args.backend, "--map-size", str(args.map_size),
                       "--cascades", str(args.cascades), "--stable", args.stable,
                       "--output", str(report)]
            print(f"[{index}/{len(plan)}] {count:,} heliostats, shadows {shadows}, "
                  f"AA {mode}, repeat {repeat}", flush=True)
            memory = sample_process(command, case, args.timeout, args.sample_interval)
            row = summarize(json.loads(report.read_text(encoding="utf-8")), count,
                            shadows, args.frames, args.warmup, args.backend,
                            args.map_size, args.cascades, args.stable, mode)
            if signature is None:
                signature = match_signature(row)
            elif match_signature(row) != signature:
                raise ValueError("Backend, viewport or other matched settings changed")
            row.update(memory)
            row.update(repeat=repeat, run_index=index)
            rows.append(row)
            if writer is None:
                writer = csv.DictWriter(file, fieldnames=row.keys())
                writer.writeheader()
            writer.writerow(row)
            file.flush()
            print(f"  {row['median_frame_ms']:.2f} ms; p95 {row['p95_frame_ms']:.2f} ms; "
                  f"sampled peak RSS {row['peak_sampled_rss_mib']:.1f} MiB", flush=True)
    if {str(path): sha256(path) for path in (exe, material)} != hashes:
        raise ValueError("Executable or material changed during benchmark")
    comparison = compare(rows)
    with (root / "comparison.csv").open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=comparison[0].keys())
        writer.writeheader()
        writer.writerows(comparison)
    write_json(root / "completed.json", {"cases": len(rows),
                                         "finished_utc": datetime.now(timezone.utc).isoformat()})
    print(f"Completed {len(rows)} matched cases: {root / 'comparison.csv'}")


if __name__ == "__main__":
    main()
