#!/usr/bin/env python3
"""Build Tonatiuh++ from source with the native Qt/Eigen/Filament toolchain."""
import argparse
import os
from pathlib import Path
import platform
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TARGETS = {"Windows": "windows", "Linux": "linux", "Darwin": "mac"}


def run(*args, env):
    command = [str(arg) for arg in args]
    print("Running:", subprocess.list2cmdline(command), flush=True)
    subprocess.run(command, cwd=ROOT, env=env, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt", type=Path, default=os.environ.get("QT_ROOT_DIR"),
                        help="Qt installation prefix (or QT_ROOT_DIR)")
    parser.add_argument("--eigen", type=Path,
                        help="Eigen header root containing Eigen/Core; optional if CMake can find Eigen")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build-native")
    parser.add_argument("--parallel", type=int, default=4)
    parser.add_argument("--headless", action="store_true",
                        help="Build the scientific library and CLI, without Filament or the GUI")
    parser.add_argument("--no-tests", action="store_true", help="Build without CTest targets")
    parser.add_argument("--filament-sdk", type=Path,
                        help="Already verified official Filament v1.82.0 SDK; otherwise download the pinned SDK")
    parser.add_argument("--filament-runtime", type=Path,
                        help="Reuse an existing bridge and matching materials built with the same Qt kit")
    parser.add_argument("--filament-notices", type=Path,
                        help="Reviewed notices for the existing runtime; required with --filament-runtime")
    args = parser.parse_args()
    if args.qt is None:
        parser.error("Supply --qt or set QT_ROOT_DIR to the Qt installation prefix")
    if args.parallel < 1:
        parser.error("--parallel must be positive")
    if args.headless and any((args.filament_sdk, args.filament_runtime, args.filament_notices)):
        parser.error("--headless does not need Filament")
    if bool(args.filament_runtime) != bool(args.filament_notices):
        parser.error("--filament-runtime and --filament-notices must be supplied together")
    if args.filament_runtime and args.filament_sdk:
        parser.error("Choose a prebuilt runtime or an SDK, not both")

    qt = Path(args.qt).resolve()
    if not (qt / "lib/cmake/Qt6/Qt6Config.cmake").is_file():
        parser.error(f"Invalid Qt prefix: {qt}")
    env = dict(os.environ)
    env["PATH"] = str(qt / "bin") + os.pathsep + env.get("PATH", "")
    if args.eigen:
        eigen = args.eigen.resolve()
        if not (eigen / "Eigen/Core").is_file():
            parser.error(f"Invalid Eigen header root: {eigen}")
        env["EIGEN3_ROOT"] = str(eigen)
    build = args.build_dir.resolve()
    system = platform.system()
    if system not in TARGETS:
        parser.error(f"Unsupported desktop platform: {system}")

    options = [
        "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_PREFIX_PATH={qt}", f"-DQt6_DIR={qt / 'lib/cmake/Qt6'}",
        f"-DBUILD_TESTING={'OFF' if args.no_tests else 'ON'}",
        "-DTONATIUHPP_NUMERICAL_ONLY=OFF",
        f"-DTONATIUHPP_NATIVE_CLI_ONLY={'ON' if args.headless else 'OFF'}",
        f"-DTONATIUHPP_NATIVE_GUI={'OFF' if args.headless else 'ON'}",
    ]
    if args.eigen:
        options += [f"-DEIGEN3_INCLUDE_DIR={eigen}"]
    if system == "Darwin":
        options += ["-DCMAKE_OSX_ARCHITECTURES=arm64"]

    if not args.headless:
        if args.filament_runtime:
            runtime, notices = args.filament_runtime.resolve(), args.filament_notices.resolve()
        else:
            # Delegate downloading, digest verification, compilation and notices
            # to the same tools used by the release workflow.
            deps = build.with_name(build.name + "-filament")
            runtime, notices = deps / "runtime", deps / "notices"
            if runtime.exists() or notices.exists():
                parser.error(f"Existing generated runtime under {deps}; reuse it with "
                             "--filament-runtime/--filament-notices or choose a new --build-dir")
            if args.filament_sdk:
                sdk = args.filament_sdk.resolve()
            else:
                sys.path.insert(0, str(ROOT / "experiments/filament"))
                from prepare_ci_sdk import prepare
                sdk = prepare(TARGETS[system], deps / "sdk", deps / "evidence")
            run(sys.executable, ROOT / "installer/prepare_filament_runtime.py",
                "--sdk", sdk, "--qt", qt, "--build-dir", runtime,
                "--notices-dir", notices, env=env)
        if not (notices / "LICENSE").is_file() or not (notices / "UPSTREAM-NOTICES.txt").is_file():
            parser.error(f"Missing reviewed Filament notices: {notices}")
        options += [f"-DTONATIUHPP_FILAMENT_RUNTIME_DIR={runtime}",
                    f"-DTONATIUHPP_FILAMENT_NOTICES_DIR={notices}"]
    else:
        options += ["-DTONATIUHPP_FILAMENT_RUNTIME_DIR=", "-DTONATIUHPP_FILAMENT_NOTICES_DIR="]

    run("cmake", "-S", ROOT / "source", "-B", build, *options, env=env)
    run("cmake", "--build", build, "--config", "Release", "--parallel", args.parallel, env=env)
    if not args.no_tests:
        run("ctest", "--test-dir", build, "-C", "Release", "--parallel", args.parallel,
            "--output-on-failure", "--no-tests=error", env=env)


if __name__ == "__main__":
    main()
