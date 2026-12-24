"""Portable checks of the hosted-only transaction harness (no registry writes)."""

import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / "integration/installation/run_windows_ifw_registration.py"
SPEC = importlib.util.spec_from_file_location("windows_ifw_registration", SCRIPT)
ifw = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ifw)


class WindowsIfwRegistrationHarnessTests(unittest.TestCase):
    def test_refuses_local_and_self_hosted_execution(self):
        hosted = {"GITHUB_ACTIONS": "true", "RUNNER_OS": "Windows",
                  "RUNNER_ENVIRONMENT": "github-hosted"}
        ifw.require_hosted_windows(hosted, "win32")
        for environment, platform in (({}, "win32"), (hosted, "linux"),
                                      (dict(hosted, RUNNER_ENVIRONMENT="self-hosted"), "win32")):
            with self.subTest(environment=environment, platform=platform):
                with self.assertRaises(RuntimeError):
                    ifw.require_hosted_windows(environment, platform)

    def test_transaction_arguments_preserve_paths_with_spaces(self):
        target = Path("Tonatiuh++ Test Installation")
        cache = Path("Metadata Cache")
        arguments = ifw.install_arguments(Path("candidate.exe"), target, cache)
        self.assertEqual(arguments[arguments.index("--root") + 1], str(target))
        self.assertEqual(arguments[arguments.index("--cache-path") + 1], str(cache))
        self.assertEqual(arguments[-3:], ["install", "com.tonatiuhpp.app", "AllUsers=false"])
        self.assertEqual(ifw.purge_arguments(target / "MaintenanceTool.exe", cache)[-1], "purge")

    def test_registry_inventory_covers_both_extensions(self):
        values = set(ifw.registration_values())
        for extension, progid in ifw.EXTENSIONS.items():
            self.assertIn((ifw.CAPABILITIES + r"\FileAssociations", extension), values)
            self.assertIn((ifw.CLASSES + "\\" + extension + r"\OpenWithProgIds", progid), values)
            self.assertIn((ifw.CLASSES + "\\" + progid + r"\shell\Open\Command", ""), values)
            self.assertIn((ifw.CLASSES + r"\Applications" + "\\" + progid
                           + r"\shell\Open\Command", ""), values)

    def test_cleanup_rejects_changed_or_new_registry_values(self):
        ifw.require_unchanged({"a": None}, {"a": None}, "cleanup")
        for after in ({}, {"a": ("left behind", 1)}, {"a": None, "b": "new"}):
            with self.subTest(after=after):
                with self.assertRaisesRegex(RuntimeError, "cleanup"):
                    ifw.require_unchanged({"a": None}, after, "cleanup")

    def test_logged_command_fails_closed_and_retains_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            log = root / "failure.log"
            with self.assertRaisesRegex(RuntimeError, "exited 7"):
                ifw.run_logged([sys.executable, "-c", "print('diagnostic'); raise SystemExit(7)"],
                               log, cwd=root)
            self.assertIn(b"diagnostic", log.read_bytes())


if __name__ == "__main__":
    unittest.main()
