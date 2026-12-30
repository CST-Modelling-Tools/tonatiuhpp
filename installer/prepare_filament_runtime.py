#!/usr/bin/env python3
"""Build the release bridge, collect its runtime dependencies and upstream notices.

This is a packaging tool only; it is not installed or linked into Tonatiuh++.
"""
import argparse
import hashlib
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

TAG = "v1.82.0"
REVISION = "7784a775b8ccc6ef5c88570c405384dd13924970"
SOURCE_ARCHIVE = f"https://codeload.github.com/google/filament/tar.gz/{REVISION}"
BRIDGE = {"Windows": "tonatiuhpp-filament-bridge.dll",
          "Linux": "libtonatiuhpp-filament-bridge.so",
          "Darwin": "libtonatiuhpp-filament-bridge.dylib"}
MATERIALS = ("heliostat", "transparent", "grid", "mirror", "hud")


def run(*args, **kwargs):
    subprocess.run([str(a) for a in args], check=True, **kwargs)


def output(*args, **kwargs):
    return subprocess.check_output([str(a) for a in args], **kwargs)


def extract_notices(archive, sdk, notices):
    # Read the pinned source archive without extracting its source tree.
    # This avoids Windows partial-clone/promisor-object checkout failures,
    # long path limits and one network round trip per notice blob.
    sdk_license = (sdk / "LICENSE").read_bytes()
    prefix = f"filament-{REVISION}/"
    manifest = [f"Filament {TAG}: {REVISION}", f"Source: {SOURCE_ARCHIVE}",
                "Conservative collection of upstream notices, including vendored components",
                "that may not be linked into this bridge. LICENSE is from the official SDK.",
                "Each source path is mapped to a flat filename below.", ""]
    seen = set()
    root_license = False
    third_party = False
    with tarfile.open(archive, "r:gz") as bundle:
        for member in bundle.getmembers():
            if not member.name.startswith(prefix):
                if member.name == prefix.rstrip("/") and member.isdir():
                    continue
                raise RuntimeError(f"Unexpected source archive path: {member.name}")
            path = member.name[len(prefix):]
            name = path.rsplit("/", 1)[-1]
            if member.isdir() or not ("/" not in path or path.startswith("third_party/")):
                continue
            if not re.fullmatch(
                r"(LICENSES?|LICENCES?|COPYING|COPYRIGHTS?|NOTICES?|PATENTS)([._-].*)?",
                name, re.IGNORECASE
            ):
                continue
            if path in seen:
                raise RuntimeError(f"Duplicate upstream notice: {path}")
            seen.add(path)
            item = bundle.extractfile(member)
            if item is None:
                raise RuntimeError(f"Cannot read upstream notice: {path}")
            with item:
                data = item.read()
            if path == "LICENSE":
                if data.replace(b"\r\n", b"\n") != sdk_license.replace(b"\r\n", b"\n"):
                    raise RuntimeError("Source and SDK LICENSE differ")
                root_license = True
                continue
            slug = re.sub(r"[^a-zA-Z0-9._-]", "_", name)[:60]
            filename = f"upstream-{hashlib.sha256(path.encode()).hexdigest()[:20]}-{slug}"
            (notices / filename).write_bytes(data)
            manifest.append(f"{filename}: {path}")
            third_party |= path.startswith("third_party/")
    if not root_license or not third_party:
        raise RuntimeError("Pinned archive is missing the root or vendored third-party notices")
    (notices / "LICENSE").write_bytes(sdk_license)
    (notices / "UPSTREAM-NOTICES.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")


def collect_notices(sdk, notices):
    print(f"Downloading pinned Filament source archive for notices ({REVISION})...",
          flush=True)
    with tempfile.TemporaryDirectory(prefix="filament-notices-") as tmp:
        archive = Path(tmp) / "filament-source.tar.gz"
        request = urllib.request.Request(SOURCE_ARCHIVE, headers={"User-Agent": "TonatiuhPP-packaging"})
        with urllib.request.urlopen(request, timeout=120) as response, archive.open("wb") as stream:
            shutil.copyfileobj(response, stream, length=1024 * 1024)
        print(f"Source archive downloaded ({archive.stat().st_size / 1024**2:.1f} MiB); collecting notices...",
              flush=True)
        extract_notices(archive, sdk, notices)


def collect_linux_runtime(bridge, runtime, notices, qt):
    env = dict(os.environ)
    env["LD_LIBRARY_PATH"] = str(qt / "lib")
    dependencies = output("ldd", bridge, env=env, text=True)
    if "not found" in dependencies:
        raise RuntimeError(f"Unresolved bridge dependencies:\n{dependencies}")
    approved = {"libc++.so.1", "libc++abi.so.1", "libunwind.so.1"}
    found = set()
    for line in dependencies.splitlines():
        match = re.match(r"\s*(\S+)\s+=>\s+(/\S+)\s+\(", line)
        if not match or match[1] not in approved:
            continue
        name, path = match.groups()
        actual = Path(path).resolve(strict=True)
        shutil.copyfile(actual, runtime / name)
        # Keep the distribution's copyright/redistribution text for each
        # copied LLVM runtime. Do not copy libc or GPU/driver libraries.
        owners = output("dpkg-query", "-S", actual, text=True).splitlines()
        if len(owners) != 1 or ": " not in owners[0]:
            raise RuntimeError(f"Cannot identify distribution package for {actual}")
        package = owners[0].split(": ", 1)[0].split(":", 1)[0]
        shutil.copyfile(Path("/usr/share/doc") / package / "copyright",
                        notices / f"{package}-copyright.txt")
        found.add(name)
    if not {"libc++.so.1", "libc++abi.so.1"} <= found:
        raise RuntimeError(f"Expected Clang/libc++ runtime was not resolved: {found}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--qt", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--notices-dir", type=Path, required=True)
    parser.add_argument("--reuse-build", action="store_true",
                        help="Reconfigure and incrementally build an existing packaging build after an interrupted run")
    args = parser.parse_args()
    sdk, qt, build, notices = (p.resolve() for p in
                            (args.sdk, args.qt, args.build_dir, args.notices_dir))
    system = platform.system()
    if system not in BRIDGE:
        raise RuntimeError(f"Unsupported platform: {system}")
    if not (sdk / "LICENSE").is_file() or not (qt / "lib/cmake/Qt6/Qt6Config.cmake").is_file():
        raise RuntimeError("Supply the official SDK and the application's Qt prefix")
    # By default require a fresh bridge build. An explicit recovery can reuse
    # the existing CMake cache; configuration, build and ABI test still run.
    if args.reuse_build:
        if not (build / "CMakeCache.txt").is_file():
            raise RuntimeError(f"No existing CMake build to reuse: {build}")
    else:
        build.mkdir(parents=True, exist_ok=False)
    notices.mkdir(parents=True, exist_ok=False)
    repo = Path(__file__).resolve().parents[1]
    command = ["cmake", "-S", repo / "experiments/filament", "-B", build,
               "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
               f"-DFILAMENT_SDK={sdk}", f"-DCMAKE_PREFIX_PATH={qt}",
               "-DTONATIUHPP_FILAMENT_EMBEDDED_MODULE=ON"]
    if system == "Linux":
        command += ["-DCMAKE_CXX_COMPILER=clang++-21"]
    elif system == "Darwin":
        command += ["-DCMAKE_OSX_ARCHITECTURES=arm64"]
    run(*command)
    run("cmake", "--build", build, "--target", "renderer-bridge-module-test", "--parallel", "4")
    run("ctest", "--test-dir", build, "-R", "^prototype.filament_bridge_module$",
        "--output-on-failure", "--no-tests=error")
    bridge = build / BRIDGE[system]
    for item in (bridge, *(build / f"{name}.filamat" for name in MATERIALS)):
        if not item.is_file() or not item.stat().st_size:
            raise RuntimeError(f"Missing release payload: {item}")
    collect_notices(sdk, notices)
    if system == "Linux":
        collect_linux_runtime(bridge, build, notices, qt)
    print(f"Filament runtime: {build}\nNotices: {notices}")


if __name__ == "__main__":
    main()
