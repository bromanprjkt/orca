"""Verify radio image metadata with local build and debugfs shims."""

import importlib
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
radio = importlib.import_module("topaz_radio_runtime")


class RadioRuntimeTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.tree = self.base / "root"
        self.tree.mkdir()
        self.binary = self.base / "synthetic-checker"
        self.binary.write_bytes(b"synthetic compiled fixture")

    def install(self):
        with mock.patch.object(radio, "build", return_value=self.binary) as build:
            record = radio.install(self.base / "build", self.tree)
        build.assert_called_once_with(self.base / "build", profile="ubuntu-24.04")
        return record

    def tool(self, executable, option, command, image):
        self.assertEqual((executable, option, image), ("debugfs", "-R", "synthetic.ext4"))
        action, source, *destination = command.split()
        path = self.tree / source.lstrip("/")
        if action == "cat":
            return path.read_text()
        if action == "dump":
            shutil.copyfile(path, destination[0])
            return ""
        self.assertEqual(action, "stat")
        if path.is_symlink():
            return f'Type: symlink Mode: 0777 User: 0 Group: 0\nFast link dest: "{path.readlink()}"\n'
        return f"Type: regular Mode: {path.stat().st_mode & 0o777:04o} User: 0 Group: 0\n"

    def test_install_contains_only_fixed_links_and_private_executables(self):
        record = self.install()
        self.assertEqual(record["device"], "NOT_TESTED")
        self.assertEqual(record["default_action"], "discover")
        self.assertIs(record["modem_auto_boot"], False)
        self.assertEqual(len(radio.FIRMWARE_NAMES), 101)
        self.assertIn("modem.b99", radio.FIRMWARE_NAMES)
        self.assertNotIn("modem.b100", radio.FIRMWARE_NAMES)
        for name in radio.FIRMWARE_NAMES:
            path = self.tree / radio.FIRMWARE_PREFIX / name
            self.assertTrue(path.is_symlink())
            self.assertEqual(str(path.readlink()), radio.RUNTIME_PREFIX + name)
        for name in (radio.SERVICE_PATH, radio.CHECKER_PATH):
            self.assertEqual((self.tree / name).stat().st_mode & 0o777, 0o700)
        self.assertEqual((self.tree / radio.RECORD).stat().st_mode & 0o777, 0o644)
        self.assertEqual(set(record["files"]), {radio.SERVICE_PATH, radio.CHECKER_PATH})
        self.assertTrue(radio.INCLUDE.joinpath("linux/soc/qcom/mdt-elf64.h").is_file())

    def test_install_preserves_preexisting_firmware_and_refuses_collision(self):
        existing = self.tree / radio.FIRMWARE_PREFIX / "a610_zap.mdt"
        existing.parent.mkdir(parents=True)
        existing.symlink_to("/run/orca/device-firmware/image/a610_zap.mdt")
        self.install()
        self.assertEqual(str(existing.readlink()), "/run/orca/device-firmware/image/a610_zap.mdt")
        with self.assertRaisesRegex(ValueError, "already exists"):
            self.install()

    def test_verify_checks_metadata_contents_links_and_checker_elf(self):
        expected = self.install()
        with mock.patch.object(radio.arm64, "inspect", return_value="synthetic ELF inspected") as inspect:
            self.assertEqual(radio.verify_ext4("synthetic.ext4", self.tool), expected)
        inspect.assert_called_once()
        self.assertFalse(inspect.call_args.args[0].exists())

    def test_verify_rejects_forged_runtime_or_unexpected_links(self):
        self.install()
        record_path = self.tree / radio.RECORD
        original = record_path.read_text()
        data = json.loads(original)
        for key, value in (("device", "PASS"), ("default_action", "start-modem"), ("modem_auto_boot", True)):
            with self.subTest(key=key):
                record_path.write_text(json.dumps(dict(data, **{key: value})))
                with self.assertRaisesRegex(ValueError, "record"):
                    radio.verify_ext4("synthetic.ext4", self.tool)
        record_path.write_text(original)
        link = self.tree / radio.FIRMWARE_PREFIX / "modem.b02"
        link.unlink()
        link.symlink_to("/run/foreign/modem.b02")
        with mock.patch.object(radio.arm64, "inspect", return_value="fixture"):
            with self.assertRaisesRegex(ValueError, "firmware link"):
                radio.verify_ext4("synthetic.ext4", self.tool)

    def test_verify_rejects_wrong_permissions_or_executable_hash(self):
        self.install()
        path = self.tree / radio.CHECKER_PATH
        path.chmod(0o755)
        with self.assertRaisesRegex(ValueError, "metadata"):
            radio.verify_ext4("synthetic.ext4", self.tool)
        path.chmod(0o700)
        path.write_bytes(b"corrupt synthetic checker")
        with self.assertRaisesRegex(ValueError, "executable"):
            radio.verify_ext4("synthetic.ext4", self.tool)

    def test_build_requires_two_identical_pinned_arm64_musl_outputs(self):
        lock = json.loads(radio.arm64.LOCK.read_text())
        calls = []

        def compile_probe(directory, target, sysroot, clang, linker, **options):
            calls.append((directory, target, sysroot, clang, linker, options))
            return self.binary

        with mock.patch.object(radio.arm64, "tools", return_value=("clang", "lld", {"pinned": True})), \
                mock.patch.object(radio, "prepare_sysroot", return_value=self.base / "sysroot"), \
                mock.patch.object(radio.arm64, "digest_files", return_value=lock["alpine"]["sysroot_sha256"]), \
                mock.patch.object(radio.arm64, "compile_probe", side_effect=compile_probe), \
                mock.patch.object(radio.arm64, "inspect", return_value="synthetic verified ELF") as inspect:
            self.assertEqual(radio.build(self.base / "build"), self.binary)
        self.assertEqual(len(calls), 2)
        self.assertEqual([item[0].name for item in calls], ["first", "second"])
        for call in calls:
            self.assertEqual(call[1], "aarch64-linux-musl")
            self.assertEqual(call[5]["source"], radio.CHECKER)
            self.assertIn(radio.INCLUDE, call[5]["extra_cflags"])
        inspect.assert_called_once_with(self.binary)

    def test_build_rejects_nonreproducible_checker(self):
        other = self.base / "different-checker"
        other.write_bytes(b"different synthetic output")
        lock = json.loads(radio.arm64.LOCK.read_text())
        with mock.patch.object(radio.arm64, "tools", return_value=("clang", "lld", {})), \
                mock.patch.object(radio, "prepare_sysroot", return_value=self.base / "sysroot"), \
                mock.patch.object(radio.arm64, "digest_files", return_value=lock["alpine"]["sysroot_sha256"]), \
                mock.patch.object(radio.arm64, "compile_probe", side_effect=[self.binary, other]):
            with self.assertRaisesRegex(ValueError, "reproducible"):
                radio.build(self.base / "build")


if __name__ == "__main__":
    unittest.main()
