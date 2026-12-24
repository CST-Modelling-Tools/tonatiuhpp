"""Desktop registration contracts without touching the actual user's settings."""
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ASSETS = ROOT / "source" / "application" / "desktop"
sys.path.insert(0, str(ROOT / "installer"))
from prepare_ifw_payload import (  # noqa: E402
    validate_macos_document_types, verify_linux_desktop_assets,
)


class DesktopMetadataTests(unittest.TestCase):
    def test_macos_document_types_and_icon(self):
        info = plistlib.loads((ASSETS / "Info.plist.in").read_bytes())
        info["CFBundleIdentifier"] = "org.cst-modelling-tools.tonatiuhpp"
        with tempfile.TemporaryDirectory() as directory:
            contents = Path(directory)
            resources = contents / "Resources"
            resources.mkdir()
            shutil.copyfile(ASSETS / "Tonatiuh.icns", resources / "Tonatiuh.icns")
            validate_macos_document_types(info, contents)
            info["CFBundleDocumentTypes"].pop()
            with self.assertRaises(SystemExit):
                validate_macos_document_types(info, contents)

    def test_linux_desktop_assets(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            assets = root / "share" / "tonatiuhpp" / "desktop"
            shutil.copytree(ASSETS, assets)
            (assets / "register-linux-desktop.sh").chmod(0o755)
            verify_linux_desktop_assets(root)
            (assets / "tonatiuhpp-mime.xml").unlink()
            with self.assertRaises(SystemExit):
                verify_linux_desktop_assets(root)


@unittest.skipUnless(sys.platform.startswith("linux") and shutil.which("bash")
                     and shutil.which("sha256sum"), "native Linux desktop registration")
class LinuxDesktopRegistrationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.xdg = self.root / "isolated XDG"
        self.xdg.mkdir()
        self.env = dict(os.environ, XDG_DATA_HOME=str(self.xdg),
                        XDG_DATA_DIRS="/usr/local/share:/usr/share",
                        XDG_CONFIG_HOME=str(self.root / "isolated config"),
                        HOME=str(self.root))

    def fixture(self, name):
        root = self.root / name
        assets = root / "share" / "tonatiuhpp" / "desktop"
        shutil.copytree(ASSETS, assets)
        bin_dir = root / "bin"
        bin_dir.mkdir()
        gui = bin_dir / "tonatiuhpp-gui"
        gui.write_text("#!/bin/sh\nexit 0\n")
        gui.chmod(0o755)
        return root

    def change(self, root, action):
        subprocess.run(["bash", str(ASSETS / "register-linux-desktop.sh"),
                        action, str(root), str(self.xdg)],
                       env=self.env, check=True, capture_output=True, text=True)

    def test_install_upgrade_uninstall_preserve_preferences_and_other_installation(self):
        first = self.fixture("Tonatiuh++ First")
        second = self.fixture("Tonatiuh++ Second")
        defaults = self.xdg / "applications" / "mimeapps.list"
        defaults.parent.mkdir()
        preferences = "[Default Applications]\napplication/x-tonatiuhpp-script=other.desktop;\n"
        defaults.write_text(preferences)
        self.change(first, "install")
        entry = next(defaults.parent.glob("org.cst-modelling-tools*.desktop"))
        self.assertIn(f'Exec=/usr/bin/env "{first}/bin/tonatiuhpp-gui" %f', entry.read_text())
        self.assertIn(f"Icon={first}/share/tonatiuhpp/desktop/Tonatiuh.png", entry.read_text())
        if shutil.which("desktop-file-validate"):
            subprocess.run(["desktop-file-validate", str(entry)], check=True,
                           capture_output=True, text=True)
        self.change(first, "install")  # repeated installation, same ID
        self.change(second, "install")
        self.assertEqual(len(list(defaults.parent.glob("*.desktop"))), 2)
        icons = self.xdg / "icons/hicolor/256x256/mimetypes"
        self.assertEqual(len(list(icons.glob("*.png"))), 2)
        self.change(first, "uninstall")
        self.assertFalse(entry.exists())
        self.assertEqual(len(list(defaults.parent.glob("*.desktop"))), 1)
        self.assertEqual(len(list(icons.glob("*.png"))), 2)
        self.change(second, "uninstall")
        self.assertEqual(list(defaults.parent.glob("*.desktop")), [])
        self.assertEqual(list((self.xdg / "mime/packages").glob("*.xml")), [])
        self.assertEqual(list(icons.glob("*.png")), [])
        self.assertEqual(defaults.read_text(), preferences)

    @unittest.skipUnless(shutil.which("gio"), "GIO desktop launcher is unavailable")
    def test_actual_desktop_launcher_quotes_one_document(self):
        root = self.fixture('Tonatiuh++ spaces "$%a` back\\slash')
        result = self.root / "launch-arguments.txt"
        gui = root / "bin" / "tonatiuhpp-gui"
        gui.write_text('#!/bin/sh\nprintf "%s\\n" "$@" > "$TEST_RESULT"\n')
        self.env["TEST_RESULT"] = str(result)
        self.change(root, "install")
        entry = next((self.xdg / "applications").glob("*.desktop"))
        doc = self.root / "Test script.TNHPPs"
        doc.write_text('print("not executed");\n')
        subprocess.run(["gio", "launch", str(entry), str(doc)], env=self.env,
                       check=True, capture_output=True, text=True)
        for _ in range(50):
            if result.exists() and result.read_text():
                break
            time.sleep(0.1)
        self.assertEqual(result.read_text().splitlines(), [str(doc)])

    def test_customized_entry_is_retained_and_not_overwritten(self):
        root = self.fixture("Tonatiuh++")
        self.change(root, "install")
        entry = next((self.xdg / "applications").glob("*.desktop"))
        entry.write_text("customized by user\n")
        self.change(root, "install")
        self.assertEqual(entry.read_text(), "customized by user\n")
        self.change(root, "uninstall")
        self.assertEqual(entry.read_text(), "customized by user\n")


if __name__ == "__main__":
    unittest.main()
