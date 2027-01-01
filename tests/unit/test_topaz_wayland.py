import json
from pathlib import Path
import shlex
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import topaz_wayland as wayland


class TopazWaylandTests(unittest.TestCase):
    def fixture(self, tree):
        packages = wayland.packages()
        database = tree / "lib/apk/db/installed"
        database.parent.mkdir(parents=True)
        database.write_text("\n\n".join(
            f"P:{name}\nV:{meta['version']}\nA:aarch64\nc:{meta['aports_commit']}\nL:{meta['license']}"
            for name, meta in packages.items()) + "\n\n")
        for name in wayland.FILES:
            path = tree / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes((name + " fixture\n").encode())
            path.chmod(0o755 if name in ("usr/bin/firefox", "usr/lib/firefox/firefox") else 0o644)
        launcher = tree / "usr/bin/firefox"
        launcher.write_text('#!/bin/sh\nexec /usr/lib/firefox/firefox "$@"\n')
        for name in wayland.FONTS:
            source = tree / "opt/orca/fonts" / name
            source.parent.mkdir(parents=True, exist_ok=True)
            source.write_bytes((tree / "usr/share/fonts/TTF" / name).read_bytes())
        record = tree / wayland.RECORD
        record.parent.mkdir(parents=True)
        record.write_text(json.dumps(wayland.layout_record(tree)))

    def test_pinned_closure_matches_qt_phone_and_mobile_packages(self):
        spec = wayland.specification()
        self.assertEqual(spec["world"], ["firefox"])
        self.assertEqual(spec["packages"]["firefox"]["version"], "161.0.1-r0")
        qt = json.loads((ROOT / "build/qt/alpine.json").read_text())["packages"]
        for name, package in spec["packages"].items():
            if name in qt:
                self.assertEqual(package, {key: value for key, value in qt[name].items() if key != "role"})
        self.assertEqual(qt["qt6-qtwayland-dev"]["role"], "headers")
        self.assertEqual(qt["qt6-qtwayland-dev"]["version"], qt["qt6-qtwayland"]["version"])

    def test_firefox_reports_the_locked_executable_version(self):
        wayland.check_firefox_version("Mozilla Firefox 161.0.1\n")
        for value in ("Mozilla Firefox 160.0", "missing binary", "Mozilla Firefox 161.0.1-beta"):
            with self.subTest(value=value), self.assertRaisesRegex(ValueError, "version"):
                wayland.check_firefox_version(value)

    def test_layout_checks_package_versions_payload_and_launcher(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary)
            self.fixture(tree)
            self.assertEqual(wayland.verify_layout(tree)["sandbox"], "Firefox default")
            database = tree / "lib/apk/db/installed"
            original = database.read_text()
            database.write_text(original.replace("V:161.0.1-r0\n", "V:0-r0\n"))
            with self.assertRaisesRegex(ValueError, "different installed package firefox"):
                wayland.verify_layout(tree)
            database.write_text(original)
            binary = tree / "usr/lib/firefox/libxul.so"
            original_binary = binary.read_bytes()
            binary.write_bytes(b"damaged")
            with self.assertRaisesRegex(ValueError, "different Wayland payload record"):
                wayland.verify_layout(tree)
            binary.write_bytes(original_binary)
            font = tree / "opt/orca/fonts/DejaVuSans.ttf"
            original_font = font.read_bytes()
            font.write_bytes(b"different font")
            with self.assertRaisesRegex(ValueError, "system font differs"):
                wayland.verify_layout(tree)
            font.write_bytes(original_font)
            launcher = tree / "usr/bin/firefox"
            launcher.unlink()
            launcher.symlink_to("/bin/sh")
            with self.assertRaisesRegex(ValueError, "missing .*firefox"):
                wayland.verify_layout(tree)

    def test_ext4_verification_rejects_damaged_payload_and_metadata(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary)
            self.fixture(tree)
            mode = "0755"

            def tool(name, flag, command, image):
                self.assertEqual((name, flag), ("debugfs", "-R"))
                args = shlex.split(command)
                source = tree / args[1].lstrip("/")
                if args[0] == "cat":
                    return source.read_text()
                if args[0] == "stat":
                    actual = mode if args[1] in ("/usr/bin/firefox", "/usr/lib/firefox/firefox") else "0644"
                    return f"Type: regular    Mode: {actual}\nUser: 0 Group: 0\n"
                self.assertEqual(args[0], "dump")
                shutil.copyfile(source, args[2])
                return ""

            self.assertEqual(wayland.verify_ext4(tree / "image", tool)["format"], 1)
            mode = "0777"
            with self.assertRaisesRegex(ValueError, "wrong Wayland image metadata"):
                wayland.verify_ext4(tree / "image", tool)
            mode = "0755"
            (tree / "usr/lib/firefox/libxul.so").write_bytes(b"corrupt")
            with self.assertRaisesRegex(ValueError, "corrupt Wayland image file"):
                wayland.verify_ext4(tree / "image", tool)

    def test_download_failure_keeps_original_apk_database(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary) / "root"
            self.fixture(tree)
            original = (tree / "lib/apk/db/installed").read_bytes()
            def corrupt(item, target, *, maximum):
                self.assertEqual(maximum, wayland.APK_LIMIT)
                target.write_bytes(b"corrupt")

            with patch.object(wayland.rootfs, "acquire", return_value=("apk", "qemu", [])), \
                    patch.object(wayland.kernel, "download", side_effect=corrupt), \
                    patch.dict(wayland.os.environ, {"ORCA_WAYLAND_INPUTS": ""}):
                with self.assertRaisesRegex(ValueError, "unrecognized Wayland input"):
                    wayland.install(Path(temporary) / "work", tree)
            self.assertEqual((tree / "lib/apk/db/installed").read_bytes(), original)
