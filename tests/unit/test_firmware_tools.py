"""Verify read-only logical vendor mapping without accessing a block device."""

import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import firmware_tools as tools


TEXT = """Slot 0:
Metadata version: 10.0
Header flags: none
Partition table:
------------------------
  Name: vendor_a
  Group: default
  Attributes: readonly
  Extents:
    0 .. 2047 linear super 2048
    2048 .. 4095 linear super 8192
------------------------
  Name: vendor_b
  Group: default
  Attributes: readonly
  Extents:
    0 .. 2047 linear super 4096
------------------------
Super partition layout:
------------------------
Block device table:
------------------------
  Partition name: super
  First sector: 2048
  Size: 33554432 bytes
  Flags: none
------------------------
Group table:
  Name: default
"""


class FirmwareToolTests(unittest.TestCase):
    def parse(self, text=TEXT, want="vendor_a", slot="0", backing="/dev/sda24", limit="65536"):
        return subprocess.run(["awk", "-v", "want=" + want, "-v", "slot=" + slot,
                               "-v", "backing=" + backing, "-v", "limit=" + limit,
                               "-f", tools.TABLE], input=text, capture_output=True, text=True, timeout=5)

    def test_vendor_table_has_contiguous_logical_and_bounded_physical_extents(self):
        result = self.parse()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "0 2048 linear /dev/sda24 2048\n2048 2048 linear /dev/sda24 8192\n")
        self.assertEqual(self.parse(want="vendor_b").stdout, "0 2048 linear /dev/sda24 4096\n")
        self.assertEqual(self.parse(TEXT.replace("Slot 0:", "Slot 1:"), slot="1").returncode, 0)

    def test_vendor_table_rejects_unsafe_metadata_without_partial_output(self):
        changes = [
            ("readonly", "none"),
            ("0 .. 2047 linear super 2048", "0 .. 2047 zero super 2048"),
            ("0 .. 2047 linear super 2048", "0 .. 2047 linear other 2048"),
            ("0 .. 2047 linear super 2048", "0 .. 2047 linear super 0"),
            ("0 .. 2047 linear super 2048", "1 .. 2047 linear super 2048"),
            ("2048 .. 4095 linear super 8192", "2048 .. 4095 linear super 3072"),
            ("2048 .. 4095 linear super 8192", "2049 .. 4095 linear super 8192"),
            ("2048 .. 4095 linear super 8192", "2048 .. 4095 linear super 65535"),
            ("2048 .. 4095 linear super 8192", "2048 .. 4095 linear super -2"),
            ("2048 .. 4095 linear super 8192", "2048 .. 4095 linear super 8192; reboot"),
            ("Size: 33554432 bytes", "Size: 33554431 bytes"),
            ("Partition name: super", "Partition name: userdata"),
            ("Flags: none", "Flags: slot_suffixed"),
            ("Name: vendor_b", "Name: vendor_a"),
            ("Header flags: none", "Header flags: unknown"),
            ("Slot 0:", "Slot 1:"),
        ]
        for old, new in changes:
            with self.subTest(new=new):
                result = self.parse(TEXT.replace(old, new, 1))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
        for options in ({"want": "system_a"}, {"backing": "/dev/sda;reboot"},
                        {"backing": "/dev/mapper/other"}, {"slot": "2"}, {"limit": "0"}):
            with self.subTest(options=options):
                result = self.parse(**options)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")

    @unittest.skipUnless(shutil.which("lpmake") and shutil.which("lpdump"), "requires Android liblp image tools")
    def test_pinned_format_matches_real_liblp_output(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "super.img"
            subprocess.run(["lpmake", "--metadata-size=65536", "--metadata-slots=2", "--device-size=33554432",
                            "--super-name=super", "--partition=vendor_a:readonly:1048576",
                            "--partition=vendor_b:readonly:1048576", "--force-full-image", "--output=" + str(image)],
                           check=True, capture_output=True, timeout=10)
            for slot in ("0", "1"):
                text = subprocess.check_output(["lpdump", "--slot=" + slot, image], text=True, timeout=15)
                self.assertEqual(self.parse(text, slot=slot).returncode, 0)

    def test_manifest_locks_only_two_elf_executables_and_libraries(self):
        spec = tools.specification()
        self.assertEqual({name for name in spec["files"] if name.startswith("bin/")},
                         {"bin/lpdump", "bin/dmsetup"})
        self.assertEqual(tools.PREFIX, "opt/orca/firmware-tools")
        self.assertIn(b"No Android services, ADB", tools.notice())
        invalid = copy.deepcopy(spec)
        invalid["files"]["bin/adb"] = dict(invalid["files"]["bin/lpdump"])
        with patch.object(tools, "SPEC", invalid), self.assertRaisesRegex(ValueError, "unexpected firmware executable"):
            tools.specification()

    def test_runtime_keeps_mapping_and_mount_read_only(self):
        text = (ROOT / "system/userdebug/device-firmware.sh").read_text()
        subprocess.run(["sh", "-n"], input=text, text=True, check=True)
        self.assertIn('create orca-gpu-vendor --readonly "$target/table"', text)
        self.assertIn("ro,noload,nosuid,nodev,noexec", text)
        self.assertIn("ro,nosuid,nodev,noexec,shortname=lower", text)
        self.assertIn("leaving it unchanged", text)
        self.assertNotIn("dmsetup reload", text)
        self.assertNotIn("lpunpack", text)
        self.assertNotIn("fastboot", text)

    def test_vendor_mapping_passes_table_file_without_inline_table_option(self):
        text = (ROOT / "system/userdebug/device-firmware.sh").read_text()
        call = next(line.strip() for line in text.splitlines()
                    if "firmware_tool dmsetup create orca-gpu-vendor" in line)
        self.assertTrue(call.startswith("if ! "))
        call = call.removeprefix("if ! ").split(" >/dev/null", 1)[0]
        script = '''
set -eu
target=$1
firmware_tool() {
    [ "$#" = 5 ]
    [ "$1" = dmsetup ] && [ "$2" = create ]
    [ "$3" = orca-gpu-vendor ] && [ "$4" = --readonly ]
    [ "$5" = "$target/table" ]
    cat "$5"
}
'''
        table = self.parse().stdout
        with tempfile.TemporaryDirectory(prefix="orca-dm-table-") as folder:
            (Path(folder) / "table").write_text(table)
            result = subprocess.run(["sh", "-ec", script + call, "test", folder],
                                    capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, table)

    def service_functions(self):
        text = (ROOT / "system/userdebug/device-firmware.sh").read_text()
        return text[text.index("find_ufs_partition() {"):text.index('\n[ "$(id -u)"')]

    def test_private_dmsetup_never_waits_for_absent_udev_rules(self):
        script = self.service_functions().replace("/bin/busybox timeout", "fixture_timeout")
        script = script.replace("/lib/ld-musl-aarch64.so.1", "fixture_loader")
        script += '''
tools=/private/tools
fixture_timeout() {
    [ "$1 $2 $3 $4 $5" = '-s TERM -k 1 5' ] || return 1
    shift 5
    "$@"
}
fixture_loader() { printf '<%s>' "$@"; printf '\\n'; }
firmware_tool dmsetup create orca-gpu-vendor --readonly /private/table
firmware_tool dmsetup mknodes orca-gpu-vendor
firmware_tool dmsetup remove orca-gpu-vendor
firmware_tool lpdump --slot=0 /dev/sda1
'''
        result = subprocess.run(["sh", "-ec", script], capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        lines = result.stdout.splitlines()
        for line, command in zip(lines[:3], ("create", "mknodes", "remove")):
            self.assertIn(f"<dmsetup><--noudevsync><--noudevrules><{command}>",
                          line.replace("</private/tools/bin/dmsetup>", "<dmsetup>"))
        self.assertTrue(lines[0].endswith("<--readonly></private/table>"))
        self.assertTrue(lines[-1].endswith("</private/tools/bin/lpdump><--slot=0></dev/sda1>"))
        self.assertNotIn("--noudev", lines[-1])

    def test_firmware_cleanup_only_releases_owned_resources(self):
        script = self.service_functions() + '''
target=/private/runtime
mounted=$1
mapped=$2
keep_firmware=$3
umount() { printf 'umount %s\\n' "$*"; }
firmware_tool() { printf 'tool %s\\n' "$*"; }
rmdir() { printf 'rmdir %s\\n' "$*"; }
release_firmware
printf 'state %s %s\\n' "$mounted" "$mapped"
'''
        for mounted, mapped, keep in ((0, 0, 0), (1, 0, 0), (1, 1, 0), (1, 1, 1)):
            with self.subTest(mounted=mounted, mapped=mapped, keep=keep):
                result = subprocess.run(["sh", "-ec", script, "test", str(mounted), str(mapped), str(keep)],
                                        capture_output=True, text=True, timeout=5)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual("umount /private/runtime/partition" in result.stdout, bool(mounted and not keep))
                # Production redirects dmsetup output, so state confirms its release.
                self.assertTrue(result.stdout.endswith(
                    f"state {mounted if keep else 0} {mapped if keep else 0}\n"))

    def test_usb_starts_before_bounded_firmware_discovery(self):
        text = (ROOT / "system/userdebug/topaz-session.sh").read_text()
        usb = text.index("/bin/sh /sbin/orca-usb-log &")
        discovery = text.index("timeout -s TERM -k 2 20 /bin/sh /sbin/orca-device-firmware")
        self.assertLess(usb, discovery)
        self.assertEqual(text.count("/bin/sh /sbin/orca-usb-log &"), 1)
        self.assertIn('trap release_firmware EXIT', (ROOT / "system/userdebug/device-firmware.sh").read_text())
        self.assertIn('unavailable (exit $result), continuing boot', text)


if __name__ == "__main__":
    unittest.main()
