#!/usr/bin/env python3
"""Real IFW install/registry/purge acceptance, only on disposable hosted Windows CI."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

PACKAGE = "com.tonatiuhpp.app"
CAPABILITIES = r"Software\TonatiuhPP\Capabilities"
CLASSES = r"Software\Classes"
EXTENSIONS = {".tnhpp": "TonatiuhPP.Project", ".tnhpps": "TonatiuhPP.Script"}


def require_hosted_windows(environment, platform):
    if (platform != "win32" or environment.get("GITHUB_ACTIONS") != "true"
            or environment.get("RUNNER_OS") != "Windows"
            or environment.get("RUNNER_ENVIRONMENT") != "github-hosted"):
        raise RuntimeError("Refusing to install or purge outside a GitHub-hosted Windows runner")


def registration_values():
    yield r"Software\RegisteredApplications", "Tonatiuh++"
    for name in ("ApplicationName", "ApplicationDescription", "ApplicationIcon"):
        yield CAPABILITIES, name
    for extension, progid in EXTENSIONS.items():
        yield CAPABILITIES + r"\FileAssociations", extension
        extkey = CLASSES + "\\" + extension
        yield extkey, ""
        yield extkey, "Content Type"
        yield extkey + r"\OpenWithProgIds", progid
        progkey = CLASSES + "\\" + progid
        yield progkey, ""
        yield progkey + r"\DefaultIcon", ""
        yield progkey + r"\shell\Open\Command", ""
        yield CLASSES + r"\Applications" + "\\" + progid + r"\shell\Open\Command", ""


def registry_value(registry, hive, path, name):
    try:
        with registry.OpenKey(hive, path, 0,
                              registry.KEY_READ | registry.KEY_WOW64_64KEY) as key:
            return registry.QueryValueEx(key, name)
    except FileNotFoundError:
        return None


def snapshot_registration(registry):
    return {
        label + "\\" + path + " [" + name + "]": registry_value(registry, hive, path, name)
        for label, hive in (("HKCU", registry.HKEY_CURRENT_USER),
                            ("HKLM", registry.HKEY_LOCAL_MACHINE))
        for path, name in registration_values()
    }


def snapshot_user_choice(registry):
    return {
        extension + " [" + name + "]": registry_value(
            registry, registry.HKEY_CURRENT_USER,
            r"Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts"
            + "\\" + extension + r"\UserChoice", name)
        for extension in EXTENSIONS
        for name in ("ProgId", "Hash")
    }


def require_unchanged(before, after, description):
    differences = [key for key, value in before.items()
                   if key not in after or after[key] != value]
    differences.extend(key for key in after if key not in before)
    if differences:
        raise RuntimeError(description + ": " + ", ".join(sorted(differences)))


def install_arguments(installer, target, cache):
    return [str(installer), "--root", str(target), "--cache-path", str(cache),
            "--accept-licenses", "--default-answer", "--confirm-command",
            "install", PACKAGE, "AllUsers=false"]


def purge_arguments(maintenance, cache):
    return [str(maintenance), "--cache-path", str(cache),
            "--default-answer", "--confirm-command", "purge"]


def run_logged(arguments, log, *, cwd, timeout=600):
    print(f"Running {Path(arguments[0]).name}; log: {log}", flush=True)
    with log.open("wb") as stream:
        result = subprocess.run(arguments, cwd=cwd, stdout=stream,
                                stderr=subprocess.STDOUT, timeout=timeout)
    if result.returncode:
        # Give CI a short diagnostic while retaining the complete log artifact.
        with log.open("rb") as stream:
            stream.seek(max(0, log.stat().st_size - 8192))
            print(stream.read().decode("utf-8", errors="replace"), flush=True)
        raise RuntimeError(f"{Path(arguments[0]).name} exited {result.returncode}; see {log}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", required=True, type=Path)
    args = parser.parse_args()
    require_hosted_windows(os.environ, sys.platform)
    import winreg

    source = Path(__file__).resolve().parents[3]
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="tonatiuh-ifw-", dir=os.environ["RUNNER_TEMP"]))
    target = scratch / "Tonatiuh++ Test Installation"
    cache = scratch / "metadata-cache"
    cache.mkdir()
    repository = scratch / "repository"
    installer = scratch / "candidate.exe"
    maintenance = target / "MaintenanceTool.exe"
    gui = target / "bin" / "tonatiuhpp-gui.exe"
    cli = target / "bin" / "tonatiuhpp-cli.exe"
    report = {"schema": "tonatiuhpp.windows-ifw-registration.v1",
              "scope": "current user, fresh install and purge",
              "source_sha": os.environ.get("GITHUB_SHA"), "target": str(target),
              "status": "RUNNING"}
    baseline = snapshot_registration(winreg)
    choices = snapshot_user_choice(winreg)
    report["before"] = baseline
    report["user_choice_before"] = choices

    try:
        # Never overwrite pre-existing Tonatiuh++ registrations, even on CI.
        if any(value is not None for value in baseline.values()):
            raise RuntimeError("Runner is not clean: existing association values detected")
        repogen = shutil.which("repogen")
        binarycreator = shutil.which("binarycreator")
        pwsh = shutil.which("pwsh")
        if not (repogen and binarycreator and pwsh):
            raise RuntimeError("repogen, binarycreator and pwsh must be available")
        # Use the exact production payload already prepared by CI, and an
        # isolated local repository; never contact the production update feed.
        run_logged([sys.executable, str(source / "installer/create_ifw_repository.py"),
                    "--repogen", repogen, "--repository-dir", str(repository),
                    "--platform", "windows"], output / "repository.log", cwd=source)
        run_logged([sys.executable, str(source / "installer/create_installer.py"),
                    "--binarycreator", binarycreator, "--output-dir", str(scratch),
                    "--output-name", "candidate", "--repository-url", repository.as_uri()],
                   output / "installer-build.log", cwd=source)
        if not installer.is_file():
            raise RuntimeError("binarycreator did not produce the candidate installer")
        try:
            run_logged(install_arguments(installer, target, cache),
                       output / "install.log", cwd=scratch)
            if not all(path.is_file() for path in (gui, cli, maintenance)):
                raise RuntimeError("Installed GUI, CLI or MaintenanceTool missing")
            report["installed"] = snapshot_registration(winreg)
            report["user_choice_installed"] = snapshot_user_choice(winreg)
            require_unchanged(choices, report["user_choice_installed"],
                              "Installer changed Explorer UserChoice")
            # In a per-user install the system registry must remain untouched.
            system_before = {key: value for key, value in baseline.items() if key.startswith("HKLM")}
            system_after = {key: value for key, value in report["installed"].items()
                            if key.startswith("HKLM")}
            require_unchanged(system_before, system_after, "Unexpected system registration")
            checker = source / "tests/integration/installation/check_windows_file_associations.ps1"
            run_logged([pwsh, "-NoProfile", "-NonInteractive", "-File", str(checker),
                        "-InstallRoot", str(target), "-Scope", "User"],
                       output / "registration.log", cwd=scratch, timeout=120)
            report["registration"] = "PASS"
        finally:
            # Even a failed checker must exercise the genuine IFW cleanup if
            # installation created a MaintenanceTool. Do not repair the registry.
            if maintenance.is_file():
                run_logged(purge_arguments(maintenance, cache),
                           output / "purge.log", cwd=scratch)
                deadline = time.monotonic() + 60
                while (gui.exists() or cli.exists()
                       or snapshot_registration(winreg) != baseline):
                    if time.monotonic() >= deadline:
                        break
                    time.sleep(0.5)
                report["after_purge"] = snapshot_registration(winreg)
                report["user_choice_after_purge"] = snapshot_user_choice(winreg)
                require_unchanged(baseline, report["after_purge"],
                                  "MaintenanceTool did not restore association values")
                require_unchanged(choices, report["user_choice_after_purge"],
                                  "MaintenanceTool changed Explorer UserChoice")
                if gui.exists() or cli.exists():
                    raise RuntimeError("MaintenanceTool left installed executables")
                report["purge"] = "PASS"

        if report.get("registration") != "PASS" or report.get("purge") != "PASS":
            raise RuntimeError("Install and uninstall must both be verified")
        report["status"] = "PASS"
        print("PASS: actual Windows IFW installation, association checks and purge")
    except Exception as error:
        report["status"] = "FAIL"
        report["error"] = str(error)
        raise
    finally:
        # Report exact evidence even on failure. Registry tuples include type.
        (output / "report.json").write_text(json.dumps(report, indent=2, default=str) + "\n",
                                             encoding="utf-8")


if __name__ == "__main__":
    main()
