import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import userland


class UserLandTests(unittest.TestCase):
    def test_launcher_rejects_developer_options(self):
        subprocess.run(["sh", "-n", userland.RUN], check=True)
        for options in (["--terminal"], ["--preview-network"], ["--files", "/"], ["--package-root", "/"],
                        ["--compact", "--terminal"]):
            with self.subTest(options=options):
                result = subprocess.run(["sh", userland.RUN, *options], capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("Gunakan ./run", result.stderr)

    def test_mixed_and_stale_inputs_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in (userland.RUNTIME, "orca-shell"):
                (folder / name).write_bytes(b"fixture")
            arm = userland.shell_arm64
            source = userland.digest_files(ROOT, [*arm.SOURCES, arm.PHONE])
            info = dict(project="ORCA", target="aarch64-linux-musl", qt=arm.profile()["qt_version"],
                        runtime_kind="testing-sysroot", runtime=userland.RUNTIME, android_images=False,
                        waydroid_cli=False, source_sha256=source, build_id="qt-arm64-" + source[:12])

            def write_inputs(**changed):
                (folder / "manifest.json").write_text(json.dumps({**info, **changed}))
                (folder / "SHA256SUMS").write_text("".join(
                    f"{userland.digest(folder / name)}  {name}\n"
                    for name in ("manifest.json", userland.RUNTIME, "orca-shell")))

            write_inputs()
            self.assertEqual(userland.verified_inputs(folder), info)
            (folder / "orca-shell").write_bytes(b"different")
            with self.assertRaisesRegex(ValueError, "corrupt orca-shell"):
                userland.verified_inputs(folder)
            for change in (dict(waydroid_cli=True), dict(android_images=True), dict(target="x86_64-linux-gnu"),
                           dict(build_id="incorrect"), dict(source_sha256="0" * 64)):
                write_inputs(**change)
                with self.subTest(change=change), self.assertRaises(ValueError):
                    userland.verified_inputs(folder)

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
                userland.copy_member(tar, "lib/valid", folder / "result")
                self.assertFalse((folder / "result").is_symlink())
                self.assertEqual((folder / "result").read_bytes(), b"abc")
                for name in ("escape", "absolute", "chain"):
                    with self.subTest(name=name), self.assertRaises(ValueError):
                        userland.copy_member(tar, "lib/" + name, folder / name)
                    self.assertFalse((folder / name).exists())

    def test_archive_is_reproducible_and_contains_private_regular_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            results = []
            for i in range(2):
                client = folder / str(i)
                client.mkdir()
                (client / "run").write_bytes(userland.RUN.read_bytes())
                (client / "data").write_bytes(b"example")
                bundle = folder / f"{i}.tar.gz"
                userland.pack(client, bundle)
                results.append(userland.digest(bundle))
            self.assertEqual(*results)
            with tarfile.open(bundle) as archive:
                self.assertTrue(all(p.isfile() and p.name.startswith("orca-userland/") and p.mode & 0o077 == 0
                                    for p in archive))
                self.assertEqual(archive.getmember("orca-userland/run").mode, 0o700)
                self.assertEqual(archive.getmember("orca-userland/data").mode, 0o600)
                expected = hashlib.sha256(b"example").hexdigest() + "  data\n"
                self.assertIn(expected, archive.extractfile("orca-userland/SHA256SUMS").read().decode())
