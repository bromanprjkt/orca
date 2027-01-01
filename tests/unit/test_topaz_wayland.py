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
        for name, target in wayland.DRIVER_LINKS.items():
            (tree / name).symlink_to(target)
        record = tree / wayland.RECORD
        record.parent.mkdir(parents=True)
        record.write_text(json.dumps(wayland.layout_record(tree)))

    def test_pinned_closure_matches_qt_phone_and_mobile_packages(self):
        spec = wayland.specification()
        self.assertEqual(spec["world"], ["firefox", "mesa-dri-gallium"])
        self.assertEqual(spec["packages"]["firefox"]["version"], "161.0.1-r0")
        qt = json.loads((ROOT / "build/qt/alpine.json").read_text())["packages"]
        for name, package in spec["packages"].items():
            if name in qt:
                self.assertEqual(package, {key: value for key, value in qt[name].items() if key != "role"})
        self.assertEqual(qt["qt6-qtwayland-dev"]["role"], "headers")
        self.assertEqual(qt["qt6-qtwayland-dev"]["version"], qt["qt6-qtwayland"]["version"])

    def test_browser_has_a_system_mesa_driver_and_gtk_caches(self):
        spec = wayland.specification()
        self.assertIn("mesa-dri-gallium", spec["world"])
        self.assertIn("mesa-dri-gallium", spec["packages"])
        for name in ("usr/lib/dri/libdril_dri.so", "usr/share/glib-2.0/schemas/gschemas.compiled",
                     "usr/lib/gtk-3.0/3.0.0/immodules.cache",
                     "usr/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache"):
            self.assertIn(name, wayland.FILES)

    def test_native_clients_get_density_and_input_from_wayland(self):
        source = (ROOT / "ui/shell/ClientEnvironment.h").read_text()
        private = source.split("const QStringList privateNames{", 1)[1].split("};", 1)[0]
        for name in ("QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_FONT_DPI"):
            self.assertIn(f'"{name}"', private)
        self.assertIn('environment.insert("GTK_IM_MODULE", "wayland")', source)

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

    def test_layout_rejects_missing_or_redirected_system_drivers(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary)
            self.fixture(tree)
            driver = tree / "usr/lib/dri/msm_dri.so"
            driver.unlink()
            with self.assertRaisesRegex(ValueError, "system Mesa driver link"):
                wayland.verify_layout(tree)
            driver.symlink_to("/usr/lib/dri/libdril_dri.so")
            with self.assertRaisesRegex(ValueError, "system Mesa driver link"):
                wayland.verify_layout(tree)

    def test_ext4_verification_rejects_damaged_payload_and_metadata(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary)
            self.fixture(tree)
            mode = "0755"
            link = "libdril_dri.so"

            def tool(name, flag, command, image):
                self.assertEqual((name, flag), ("debugfs", "-R"))
                args = shlex.split(command)
                source = tree / args[1].lstrip("/")
                if args[0] == "cat":
                    return source.read_text()
                if args[0] == "stat":
                    if args[1].lstrip("/") in wayland.DRIVER_LINKS:
                        return ('Type: symlink    Mode: 0777\nUser: 0 Group: 0\n'
                                f'Fast link dest: "{link}"\n')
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
            link = "other.so"
            with self.assertRaisesRegex(ValueError, "wrong system Mesa driver link"):
                wayland.verify_ext4(tree / "image", tool)
            link = "libdril_dri.so"
            (tree / "usr/lib/firefox/libxul.so").write_bytes(b"corrupt")
            with self.assertRaisesRegex(ValueError, "corrupt Wayland image file"):
                wayland.verify_ext4(tree / "image", tool)

    def test_gtk_cache_compilers_use_an_offline_private_root(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            tree = work / "root"
            for name in wayland.GTK_CACHES:
                (tree / name).parent.mkdir(parents=True, exist_ok=True)
            calls = []
            def run(*command):
                calls.append(command)
                self.assertEqual(command[0], "bwrap")
                for flag in ("--clearenv", "--unshare-all", "--die-with-parent", "--ro-bind"):
                    self.assertIn(flag, command)
                self.assertIn(tree.resolve(), command)
                self.assertIn(work / "qemu-aarch64", command)
                self.assertIn("/lib/ld-musl-aarch64.so.1", command)
                if "/usr/bin/glib-compile-schemas" in command:
                    (work / "gtk-cache/gschemas.compiled").write_bytes(b"compiled fixture")
                    self.assertIn("--strict", command)
                    return ""
                if command[-1] == "/usr/bin/gtk-query-immodules-3.0":
                    return '"/usr/lib/gtk-3.0/3.0.0/immodules/im-wayland.so"'
                self.assertEqual(command[-1], "/usr/bin/gdk-pixbuf-query-loaders")
                return '"/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/libpixbufloader-xpm.so"'
            with patch.object(wayland.rootfs, "run", side_effect=run):
                wayland.compile_gtk_caches(work, tree, work / "qemu-aarch64")
            self.assertEqual(len(calls), 3)
            for name in wayland.GTK_CACHES:
                target = tree / name
                self.assertTrue(target.is_file())
                self.assertEqual(target.stat().st_mode & 0o777, 0o644)
                self.assertNotIn(str(work), target.read_text())

    def test_gtk_cache_generation_rejects_empty_schema_or_host_paths(self):
        for invalid in ("empty", "host", "missing-im", "missing-loader"):
            with self.subTest(invalid=invalid), tempfile.TemporaryDirectory() as temporary:
                work = Path(temporary)
                tree = work / "root"
                tree.mkdir()
                def run(*command):
                    if "/usr/bin/glib-compile-schemas" in command:
                        (work / "gtk-cache/gschemas.compiled").write_bytes(b"" if invalid == "empty" else b"fixture")
                        return ""
                    if command[-1] == "/usr/bin/gtk-query-immodules-3.0":
                        return (str(tree) + " im-wayland.so") if invalid == "host" else ("" if invalid == "missing-im" else "im-wayland.so")
                    return "" if invalid == "missing-loader" else "libpixbufloader-xpm.so"
                with patch.object(wayland.rootfs, "run", side_effect=run), self.assertRaisesRegex(ValueError, "GTK"):
                    wayland.compile_gtk_caches(work, tree, work / "qemu-aarch64")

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
