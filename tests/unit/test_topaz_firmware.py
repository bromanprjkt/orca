"""Verify firmware packaging and read-only discovery without opening a device."""

import copy
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import topaz_firmware as firmware
import topaz_userdebug as session


class TopazFirmwareTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.work = Path(directory.name)
        self.tree = self.work / "tree"
        (self.tree / "sbin").mkdir(parents=True)
        self.cache = self.work / "cache"
        self.cache.mkdir()
        self.payload = b"unit test SQE fixture"
        self.spec = copy.deepcopy(firmware.SPEC)
        item = self.spec["firmware"]["qcom/a630_sqe.fw"]
        item.update(bytes=len(self.payload), sha256=firmware.sha256(self.payload))
        self.input = self.cache / "a630_sqe.fw"
        self.input.write_bytes(self.payload)
        self.tool_install = patch.object(firmware.firmware_tools, "install")
        self.tool_install.start()
        self.addCleanup(self.tool_install.stop)
        self.tool_check = patch.object(firmware.firmware_tools, "verify_files")
        self.tool_check.start()
        self.addCleanup(self.tool_check.stop)

    def install(self):
        with patch.object(firmware, "SPEC", self.spec), patch.dict(os.environ, ORCA_FIRMWARE_INPUTS=str(self.cache)):
            firmware.install(self.tree)

    def test_pin_and_redistribution_notices(self):
        self.assertRegex(firmware.SPEC["revision"], r"^[0-9a-f]{40}$")
        self.assertEqual(set(firmware.SPEC["firmware"]), {"qcom/a630_sqe.fw"})
        item = firmware.SPEC["firmware"]["qcom/a630_sqe.fw"]
        self.assertEqual(item["bytes"], 34188)
        self.assertEqual(item["sha256"], "1c21b527d9183487cc550dabbb3f43e555df5a977a461934fc61f0635a9aa90c")
        for source in firmware.NOTICES:
            self.assertEqual(firmware.sha256(source.read_bytes()), firmware.SPEC["notices"][source.name]["sha256"])
            self.assertIn(source, firmware.SOURCES)

    def test_install_exact_bytes_and_local_shader_links(self):
        self.install()
        dest = self.tree / "lib/firmware/qcom/a630_sqe.fw"
        self.assertEqual(dest.read_bytes(), self.payload)
        self.assertEqual(dest.stat().st_mode & 0o777, 0o644)
        for name in firmware.ZAP_NAMES:
            link = self.tree / "lib/firmware/qcom/xiaomi/topaz" / name
            self.assertEqual(str(link.readlink()), "/run/orca/device-firmware/image/" + name)
        self.assertEqual((self.tree / "sbin/orca-device-firmware").stat().st_mode & 0o777, 0o700)
        with self.assertRaises(FileExistsError):
            self.install()

    def test_corrupt_cache_is_rejected(self):
        self.input.write_bytes(self.payload + b"corrupt")
        with self.assertRaisesRegex(ValueError, "unexpected SQE"):
            self.install()
        self.assertFalse((self.tree / "lib/firmware").exists())

    def test_ext4_checks_payload_notices_and_link_targets(self):
        self.install()
        image = self.work / "firmware.ext4"
        with patch.object(session, "SIZE", 32 * 1024 ** 2), patch.object(firmware, "SPEC", self.spec):
            session.make_ext4(self.tree, image)
            firmware.check_ext4(image)
            session.tool("debugfs", "-w", "-R", "rm /lib/firmware/qcom/xiaomi/topaz/a610_zap.mdt", image)
            with self.assertRaisesRegex(ValueError, "firmware|ZAP"):
                firmware.check_ext4(image)

    def test_partition_discovery_rejects_other_storage_and_duplicates(self):
        text = firmware.SERVICE.read_text()
        subprocess.run(["sh", "-n", firmware.SERVICE], check=True)
        start = text.index("find_ufs_partition() {")
        end = text.index('\n[ "$(id -u)"', start)
        script = text[start:end]
        sysfs = self.work / "sys"
        block = sysfs / "devices/platform/soc/4804000.ufshc/host0/target0:0:0/0:0:0:0/block/sdb/sdb1"
        block.mkdir(parents=True)
        (block / "partition").write_text("1\n")
        (block / "uevent").write_text("DEVTYPE=partition\nPARTNAME=modem_a\n")
        links = sysfs / "class/block"
        links.mkdir(parents=True)
        link = links / "sdb1"
        link.symlink_to(block)

        def discover(suffix="_a"):
            return subprocess.run(["sh", "-ec", script + '\nfind_firmware_partition "$1" "$2"',
                                   "test", str(sysfs), suffix], capture_output=True, text=True)

        self.assertEqual(discover().stdout, "sdb1\n")
        self.assertNotEqual(discover("_b").returncode, 0)
        (links / "sdb2").symlink_to(block)
        self.assertNotEqual(discover().returncode, 0)
        (links / "sdb2").unlink()
        link.unlink()
        other = sysfs / "devices/platform/other-disk"
        other.mkdir(parents=True)
        (other / "partition").touch()
        (other / "uevent").write_text("PARTNAME=modem_a\n")
        link.symlink_to(other)
        self.assertNotEqual(discover().returncode, 0)
        self.assertIn("ro,nosuid,nodev,noexec", text)
        self.assertIn("ro,noload,nosuid,nodev,noexec", text)
        self.assertIn('--readonly "$target/table"', text)
        self.assertNotIn("dd ", text)
        self.assertNotIn("remount", text)
