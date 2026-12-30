import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import qt_runtime


class QtRuntimeTests(unittest.TestCase):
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
