"""Offline regression tests for the pinned dependency source manager."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from dependency_sources import dependency_fingerprint, prepare_pinned_source


def git(path, *args):
    return subprocess.check_output(["git", "-C", str(path), *args], text=True).strip()


class DependencySourcesTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root / "source"
        self.source.mkdir()
        git(self.source, "init", "-q")
        git(self.source, "config", "user.name", "Test")
        git(self.source, "config", "user.email", "test@example.invalid")
        git(self.source, "config", "core.autocrlf", "false")
        (self.source / "file.txt").write_bytes(b"before\n")
        git(self.source, "add", ".")
        git(self.source, "commit", "-qm", "base")
        self.dep = {"name": "Sample", "repo": str(self.source),
                    "revision": git(self.source, "rev-parse", "HEAD"),
                    "patches": ["change.patch"]}
        self.patch = self.root / "change.patch"
        (self.source / "file.txt").write_bytes(b"after\n")
        self.patch.write_bytes((git(self.source, "diff", "-U0") + "\n").encode("utf-8"))
        git(self.source, "restore", "file.txt")

    def test_apply_and_reuse_exact_patch(self):
        checkout = self.root / "managed"
        prepare_pinned_source(self.dep, checkout, self.root)
        self.assertEqual((checkout / "file.txt").read_text(), "after\n")
        self.assertEqual(git(checkout, "diff", "--name-only"), "")
        prepare_pinned_source(self.dep, checkout, self.root)
        (checkout / "unexpected.txt").write_text("preserve")
        with self.assertRaises(RuntimeError):
            prepare_pinned_source(self.dep, checkout, self.root)
        self.assertEqual((checkout / "unexpected.txt").read_text(), "preserve")

    def test_accept_crlf_patch(self):
        data = self.patch.read_bytes().replace(b"\n", b"\r\n")
        self.patch.write_bytes(data)
        checkout = self.root / "managed-crlf"
        prepare_pinned_source(self.dep, checkout, self.root)
        self.assertEqual((checkout / "file.txt").read_text(), "after\n")
        prepare_pinned_source(self.dep, checkout, self.root)

    def test_refuse_unrelated_staged_changes(self):
        (self.source / "file.txt").write_bytes(b"unrelated\n")
        git(self.source, "add", "file.txt")
        with self.assertRaises(RuntimeError):
            prepare_pinned_source(self.dep, self.source, self.root)

    def test_fingerprint_changes_with_patch_and_config(self):
        a = dependency_fingerprint(self.dep, self.root, "Release", False)
        self.assertNotEqual(a, dependency_fingerprint(self.dep, self.root, "Debug", False))
        self.assertNotEqual(a, dependency_fingerprint(self.dep, self.root, "Release", False, ["upstream"]))
        self.patch.write_bytes(self.patch.read_bytes() + b"\n")
        self.assertNotEqual(a, dependency_fingerprint(self.dep, self.root, "Release", False))


if __name__ == "__main__":
    unittest.main()
