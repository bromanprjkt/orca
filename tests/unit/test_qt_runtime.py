import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import qt_runtime
import topaz_qt


class QtRuntimeTests(unittest.TestCase):
    def test_topaz_identity_covers_multimedia_package_lock(self):
        arm = qt_runtime.shell_arm64
        source = qt_runtime.digest_files(ROOT, [*arm.SOURCES, arm.PHONE])
        self.assertEqual(topaz_qt.identity()["source_sha256"], source)
        self.assertEqual(topaz_qt.identity()["build_id"], "qt-arm64-" + source[:12])

    def test_multimedia_selection_resolves_private_pulseaudio(self):
        plugin = "multimedia/libffmpegmediaplugin.so"
        qml = "lib/qt6/qml/QtMultimedia/"
        dependencies = {"libffmpegmediaplugin.so": ["libavformat.so.63"],
                        "libquickmultimediaplugin.so": ["libQt6MultimediaQuick.so.6"],
                        "libQt6MultimediaQuick.so.6": ["libQt6Multimedia.so.6"],
                        "libQt6Multimedia.so.6": ["libpulse.so.0"],
                        "libpulse.so.0": ["libpulsecommon-17.0.so"],
                        "libpulsecommon-17.0.so": ["libc.musl-aarch64.so.1"]}
        files = {"usr/bin/orca-shell", "lib/" + qt_runtime.LOADER,
                 "usr/share/fonts/dejavu/DejaVuSans.ttf", "usr/share/fonts/dejavu/DejaVuSans-Bold.ttf",
                 "usr/share/icu/78.3/icudt78l.dat", "usr/lib/qt6/plugins/" + plugin,
                 "usr/" + qml + "Video.qml", "usr/" + qml + "libquickmultimediaplugin.so",
                 "usr/lib/libcrypto.so.3", "usr/lib/libavformat.so.63",
                 "usr/lib/libQt6MultimediaQuick.so.6", "usr/lib/libQt6Multimedia.so.6",
                 "usr/lib/libpulse.so.0", "usr/lib/pulseaudio/libpulsecommon-17.0.so",
                 "usr/bin/firefox", "usr/lib/libQt6Test.so.6"}
        files.update("usr/lib/qt6/qml/" + module + "/qmldir" for module in qt_runtime.MODULES)
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            with tarfile.open(folder / "runtime.tar", "w") as archive:
                for name in sorted(files):
                    entry = tarfile.TarInfo(name)
                    entry.size = 7
                    archive.addfile(entry, io.BytesIO(b"fixture"))
            with tarfile.open(folder / "runtime.tar") as archive, \
                    patch.object(qt_runtime, "needed", side_effect=lambda path, dest: dependencies.get(path.name, [])):
                qt_runtime.select_files(archive, folder / "client", (plugin,))
            selected = {str(path.relative_to(folder / "client")) for path in (folder / "client").rglob("*")
                        if path.is_file()}
            self.assertTrue({qml + "qmldir", qml + "Video.qml", qml + "libquickmultimediaplugin.so",
                             "lib/qt6/plugins/" + plugin, "lib/libavformat.so.63",
                             "lib/libQt6MultimediaQuick.so.6", "lib/libQt6Multimedia.so.6",
                             "lib/libpulse.so.0", "lib/libpulsecommon-17.0.so"} <= selected)
            self.assertNotIn("bin/firefox", selected)
            self.assertNotIn("lib/libQt6Test.so.6", selected)

    def test_pulseaudio_runpath_is_limited_to_locked_directory(self):
        with tempfile.TemporaryDirectory() as temporary:
            dest = Path(temporary)
            library = dest / "lib/libpulse.so.0"
            for directory in ("/usr/lib/pulseaudio", "/tmp/pulseaudio"):
                elf = ("Machine: AArch64\n"
                       "(NEEDED) Shared library: [libpulsecommon-17.0.so]\n"
                       f"(RUNPATH) Library runpath: [{directory}]\n")
                with patch.object(qt_runtime.subprocess, "check_output", return_value=elf):
                    if directory == "/usr/lib/pulseaudio":
                        self.assertEqual(qt_runtime.needed(library, dest), ["libpulsecommon-17.0.so"])
                    else:
                        with self.assertRaisesRegex(ValueError, "search path"):
                            qt_runtime.needed(library, dest)

    def test_mixed_and_stale_inputs_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in (qt_runtime.RUNTIME, "orca-shell"):
                (folder / name).write_bytes(b"fixture")
            arm = qt_runtime.shell_arm64
            source = qt_runtime.digest_files(ROOT, [*arm.SOURCES, arm.PHONE])
            info = dict(project="ORCA", target="aarch64-linux-musl", qt=arm.profile()["qt_version"],
                        runtime_kind="testing-sysroot", runtime=qt_runtime.RUNTIME, android_images=False,
                        waydroid_cli=False, source_sha256=source, build_id="qt-arm64-" + source[:12])

            def write_inputs(**changed):
                (folder / "manifest.json").write_text(json.dumps({**info, **changed}))
                (folder / "SHA256SUMS").write_text("".join(
                    f"{qt_runtime.digest(folder / name)}  {name}\n"
                    for name in ("manifest.json", qt_runtime.RUNTIME, "orca-shell")))

            write_inputs()
            self.assertEqual(qt_runtime.verified_inputs(folder), info)
            (folder / "orca-shell").write_bytes(b"different")
            with self.assertRaisesRegex(ValueError, "corrupt orca-shell"):
                qt_runtime.verified_inputs(folder)
            for change in (dict(waydroid_cli=True), dict(android_images=True), dict(target="x86_64-linux-gnu"),
                           dict(build_id="incorrect"), dict(source_sha256="0" * 64)):
                write_inputs(**change)
                with self.subTest(change=change), self.assertRaises(ValueError):
                    qt_runtime.verified_inputs(folder)

    def test_library_links_are_flattened_and_confined(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            with tarfile.open(folder / "input.tar", "w") as tar:
                regular = tarfile.TarInfo("lib/libvalid.so.1")
                regular.size = 3
                tar.addfile(regular, io.BytesIO(b"abc"))
                for name, target in (("valid", "libvalid.so.1"), ("escape", "../../outside"),
                                     ("absolute", "/etc/passwd"), ("chain", "valid")):
                    link = tarfile.TarInfo("lib/" + name)
                    link.type = tarfile.SYMTYPE
                    link.linkname = target
                    tar.addfile(link)
            with tarfile.open(folder / "input.tar") as tar:
                qt_runtime.copy_member(tar, "lib/valid", folder / "result")
                self.assertFalse((folder / "result").is_symlink())
                self.assertEqual((folder / "result").read_bytes(), b"abc")
                for name in ("escape", "absolute", "chain"):
                    with self.subTest(name=name), self.assertRaises(ValueError):
                        qt_runtime.copy_member(tar, "lib/" + name, folder / name)
                    self.assertFalse((folder / name).exists())
