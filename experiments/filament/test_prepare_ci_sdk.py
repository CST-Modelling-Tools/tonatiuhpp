import hashlib
from pathlib import Path
import tempfile
import unittest

from prepare_ci_sdk import TAG, LINUX_VERIFIED_SHA, WINDOWS_ACCEPTED_SHA, release_asset, sdk_root, verify_archive


class SdkTests(unittest.TestCase):
    def test_release_asset(self):
        name = f"filament-{TAG}-windows.tgz"
        asset = dict(name=name, state="uploaded", digest="sha256:" + WINDOWS_ACCEPTED_SHA, size=1)
        metadata = dict(tag_name=TAG, draft=False, prerelease=False, assets=[asset])
        self.assertEqual(release_asset(metadata, name), asset)
        for change in (dict(tag_name="other"), dict(assets=[]), dict(assets=[asset, asset]),
                       dict(draft=True), dict(assets=[dict(asset, digest=None)]),
                       dict(assets=[dict(asset, digest="sha256:" + "a"*64)])):
            with self.subTest(change=change), self.assertRaises(ValueError):
                release_asset(dict(metadata, **change), name)

    def test_linux_release_asset_pin(self):
        name = f"filament-{TAG}-linux.tgz"
        asset = dict(name=name, state="uploaded", digest="sha256:" + LINUX_VERIFIED_SHA, size=1)
        metadata = dict(tag_name=TAG, draft=False, prerelease=False, assets=[asset])
        self.assertEqual(release_asset(metadata, name), asset)
        with self.assertRaises(ValueError):
            release_asset(dict(metadata, assets=[dict(asset, digest="sha256:" + "a"*64)]), name)

    def test_archive_digest(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "asset"
            archive.write_bytes(b"fixture")
            digest = hashlib.sha256(b"fixture").hexdigest()
            asset = dict(size=7, digest="sha256:" + digest)
            self.assertEqual(verify_archive(archive, asset), digest)
            with self.assertRaises(ValueError):
                verify_archive(archive, dict(asset, size=8))
            archive.write_bytes(b"changed")
            with self.assertRaises(ValueError):
                verify_archive(archive, asset)

    def test_sdk_layouts(self):
        for target, library, matc in (
            ("windows", "lib/x86_64/md/filament.lib", "bin/matc.exe"),
            ("linux", "lib/x86_64/libfilament.a", "bin/matc"),
            ("mac", "lib/arm64/libfilament.a", "bin/matc"),
        ):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as tmp:
                extracted = Path(tmp)
                root = extracted / "sdk"
                for name in ("include/filament/Engine.h", library, matc):
                    p = root / name
                    p.parent.mkdir(parents=True, exist_ok=True)
                    p.touch()
                if target == "linux":
                    (root / "lib/x86_64/libwebgpu_dawn.a").touch()
                self.assertEqual(sdk_root(extracted, target), root.resolve())
                (root / matc).unlink()
                with self.assertRaises(ValueError):
                    sdk_root(extracted, target)

    def test_linux_sdk_requires_dawn(self):
        with tempfile.TemporaryDirectory() as tmp:
            extracted = Path(tmp)
            for name in ("include/filament/Engine.h", "lib/x86_64/libfilament.a", "bin/matc"):
                p = extracted / name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.touch()
            with self.assertRaisesRegex(ValueError, "Missing official Linux SDK Dawn archive"):
                sdk_root(extracted, "linux")
            (extracted / "lib/x86_64/libwebgpu_dawn.a").touch()
            self.assertEqual(sdk_root(extracted, "linux"), extracted.resolve())


if __name__ == "__main__":
    unittest.main()
