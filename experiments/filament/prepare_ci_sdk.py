#!/usr/bin/env python3
"""Download the pinned official desktop SDK and verify its release-asset digest."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import tarfile

TAG = "v1.82.0"
REPO = "google/filament"
TARGETS = {
    "linux": ("Linux", "x86_64"),
    "mac": ("Darwin", "arm64"),
    "windows": ("Windows", "x86_64"),
}
LINUX_VERIFIED_SHA = "3812b82ed832a151c4011e3d18c5368e1572633a745fee1e06caea3ff08e1230"
WINDOWS_ACCEPTED_SHA = "acf6c7fe79226235b82bdfdcd507bffb3c0ef1ee807426085b1e646c03f8a8b3"


def release_asset(metadata, name):
    if metadata.get("tag_name") != TAG or metadata.get("draft") or metadata.get("prerelease"):
        raise ValueError("Unexpected Filament release metadata")
    matches = [a for a in metadata.get("assets", []) if a.get("name") == name]
    if len(matches) != 1:
        raise ValueError(f"Expected exactly one asset named {name}")
    asset = matches[0]
    digest = asset.get("digest")
    if asset.get("state") != "uploaded" or not isinstance(digest, str) or not re.fullmatch(r"sha256:[0-9a-f]{64}", digest):
        raise ValueError(f"Missing or invalid published digest for {name}")
    if name.endswith("-windows.tgz") and digest[7:] != WINDOWS_ACCEPTED_SHA:
        raise ValueError("Windows SDK differs from maintainer's accepted archive")
    if name.endswith("-linux.tgz") and digest[7:] != LINUX_VERIFIED_SHA:
        raise ValueError("Linux SDK differs from the previously verified archive")
    if type(asset.get("size")) is not int or asset["size"] <= 0:
        raise ValueError("Invalid asset size")
    return asset


def verify_archive(path, asset):
    with path.open("rb") as stream:
        actual = hashlib.file_digest(stream, "sha256").hexdigest()
    if path.stat().st_size != asset["size"] or "sha256:" + actual != asset["digest"]:
        raise ValueError(f"SDK size or digest mismatch: {path.name}")
    return actual


def sdk_root(extracted, target):
    _, arch = TARGETS[target]
    roots = [p.parent.parent.parent for p in extracted.rglob("Engine.h")
             if p.parent.name == "filament" and p.parent.parent.name == "include"]
    if len(roots) != 1:
        raise ValueError(f"Expected one SDK root, found {len(roots)}")
    root = roots[0].resolve()
    lib = root / "lib" / arch
    if target == "windows":
        library = lib / "md" / "filament.lib"
        matc = root / "bin" / "matc.exe"
    else:
        library = lib / "libfilament.a"
        matc = root / "bin" / "matc"
    if not library.is_file() or not matc.is_file():
        raise ValueError(f"Missing expected SDK library or compiler: {library}, {matc}")
    if target == "linux":
        # The pinned official Linux release is built with WebGPU enabled.
        # Fail before CMake configuration rather than link a partial SDK.
        dawn = lib / "libwebgpu_dawn.a"
        if not dawn.is_file():
            raise ValueError(f"Missing official Linux SDK Dawn archive: {dawn}")
    return root


def prepare(target, destination, evidence):
    system, arch = TARGETS[target]
    actual_arch = platform.machine().lower()
    actual_arch = {"amd64": "x86_64", "aarch64": "arm64"}.get(actual_arch, actual_arch)
    if (platform.system(), actual_arch) != (system, arch):
        raise ValueError(f"Runner architecture does not match SDK target: {system}/{arch}")
    destination.mkdir(parents=True, exist_ok=False)
    evidence.mkdir(parents=True, exist_ok=True)
    name = f"filament-{TAG}-{target}.tgz"
    metadata = json.loads(subprocess.check_output(
        ["gh", "api", f"repos/{REPO}/releases/tags/{TAG}"], text=True))
    asset = release_asset(metadata, name)
    subprocess.run(["gh", "release", "download", TAG, "--repo", REPO,
                    "--pattern", name, "--dir", str(destination)], check=True)
    archive = destination / name
    actual = verify_archive(archive, asset)
    provenance = {"repo": REPO, "tag": TAG, "asset": name, "asset_id": asset.get("id"),
                  "published_digest": asset["digest"], "verified_sha256": actual,
                  "bytes": archive.stat().st_size, "platform": system, "architecture": arch}
    (evidence / "sdk-provenance.json").write_text(json.dumps(provenance, indent=2) + "\n",
                                                   encoding="utf-8")
    extracted = destination / "extracted"
    extracted.mkdir()
    with tarfile.open(archive, "r:gz") as bundle:
        bundle.extractall(extracted, filter="data")
    root = sdk_root(extracted, target)
    print(f"Verified {name}: {actual}\nSDK: {root}", flush=True)
    if "GITHUB_ENV" in os.environ:
        with open(os.environ["GITHUB_ENV"], "a", encoding="utf-8") as env:
            env.write(f"FILAMENT_CI_SDK={root}\n")
    return root


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=TARGETS, required=True)
    parser.add_argument("--destination", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    args = parser.parse_args()
    prepare(args.target, args.destination, args.evidence)


if __name__ == "__main__":
    main()
