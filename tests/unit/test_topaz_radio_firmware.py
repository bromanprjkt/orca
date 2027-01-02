"""Use synthetic sysfs, payloads and shell tools for local radio discovery."""

from pathlib import Path
import os
import shlex
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SERVICE = ROOT / "system/native/radio-firmware.sh"
CHECKER = ROOT / "system/native/radio-firmware-check.c"
INCLUDE = ROOT / "device/xiaomi/redmi-note-12-4g/kernel/include"


class RadioFirmwareTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.sysfs = self.base / "sys"
        self.devices = self.base / "dev"
        self.payload = self.base / "payload"
        self.target = self.base / "runtime"
        self.mountinfo = self.base / "mountinfo"
        self.log = self.base / "tools.log"
        self.helper = self.base / "validator"
        self.functions = SERVICE.read_text().rsplit('\nradio_main "$@"', 1)[0]
        for directory in (self.sysfs / "class/block", self.devices, self.payload):
            directory.mkdir(parents=True)
        self.mountinfo.touch()
        self.helper.write_text('#!/bin/sh\nprintf "validate\\n" >>"$RADIO_TEST_LOG"\n')
        self.helper.chmod(0o700)

    def shell(self, body, success=True, tools=""):
        assignments = {
            "test_sysfs": self.sysfs, "test_devices": self.devices,
            "test_payload": self.payload, "test_target": self.target,
            "test_mountinfo": self.mountinfo, "test_log": self.log,
            "test_helper": self.helper,
        }
        prefix = "\n".join(f"{key}={shlex.quote(str(value))}" for key, value in assignments.items())
        shims = r'''
radio_block_device() { [ -f "$1" ]; }
radio_mount_partition() {
    mount -t vfat -o ro,nosuid,nodev,noexec,shortname=lower,fmask=077,dmask=077 "$1" "$2"
}
radio_unmount_partition() { umount "$1"; }
radio_validate_metadata() { "$1" "$2" "$3"; }
radio_request_modem_start() {
    printf 'start-request\n' >>"$test_log"
    printf 'running\n' >"$1/state"
}
mount() {
    printf 'mount %s\n' "$*" >>"$test_log"
    [ "$1" = -t ] && [ "$2" = vfat ] && [ "$3" = -o ] || return 1
    [ "$4" = ro,nosuid,nodev,noexec,shortname=lower,fmask=077,dmask=077 ] || return 1
    source_name=$(basename "$5")
    mkdir "$6/image"
    cp -R "$test_payload/$source_name/." "$6/image/"
    printf '3 2 8:1 / %s ro,nosuid,nodev,noexec - vfat %s ro\n' "$6" "$5" >"$test_mountinfo"
}
umount() {
    printf 'umount %s\n' "$*" >>"$test_log"
    rm -rf "$1/image"
    : >"$test_mountinfo"
}
'''
        result = subprocess.run(["sh", "-c", self.functions + "\n" + prefix + shims + tools + "\n" + body],
                                env={**os.environ, "RADIO_TEST_LOG": str(self.log)},
                                capture_output=True, text=True, timeout=20)
        if success:
            self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        else:
            self.assertNotEqual(result.returncode, 0, result.stderr + result.stdout)
        return result

    def partition(self, name="sda1", label="modem_a", ufs=True):
        parent = "devices/platform/soc/4804000.ufshc/host0/target0:0:0/0:0:0:0/block/sda"
        if not ufs:
            parent = "devices/platform/usb/host0/target0:0:0/0:0:0:0/block/sda"
        node = self.sysfs / parent / name
        node.mkdir(parents=True)
        (node / "partition").write_text("1\n")
        (node / "uevent").write_text(f"DEVTYPE=partition\nPARTNAME={label}\n")
        (self.sysfs / "class/block" / name).symlink_to(node)
        (self.devices / name).touch()
        source = self.payload / name
        source.mkdir()
        return node, source

    def remoteproc(self, index=0):
        device = self.sysfs / "devices/platform/soc/6080000.remoteproc-mss"
        device.mkdir(parents=True, exist_ok=True)
        tree = self.sysfs / "firmware/devicetree/base/soc/remoteproc-mss@6080000"
        tree.mkdir(parents=True, exist_ok=True)
        (tree / "compatible").write_bytes(b"qcom,sm6225-mpss-pas\0")
        driver = self.sysfs / "bus/platform/drivers/qcom_q6v5_pas"
        driver.mkdir(parents=True, exist_ok=True)
        if not (device / "of_node").exists():
            (device / "of_node").symlink_to(tree)
            (device / "driver").symlink_to(driver)
        proc = device / f"remoteproc/remoteproc{index}"
        proc.mkdir(parents=True)
        (proc / "device").symlink_to(device)
        (proc / "state").write_text("offline\n")
        (proc / "firmware").write_text("qcom/xiaomi/topaz/modem.mdt\n")
        entry = self.sysfs / f"class/remoteproc/remoteproc{index}"
        entry.parent.mkdir(exist_ok=True)
        entry.symlink_to(proc)
        return proc, tree, device

    def ready_start(self):
        self.partition()
        proc, tree, device = self.remoteproc()
        source = self.target / "partition/image"
        source.mkdir(parents=True)
        (source / "modem.mdt").write_bytes(b"synthetic metadata")
        exposed = self.target / "image"
        exposed.mkdir()
        (exposed / "modem.mdt").symlink_to(source / "modem.mdt")
        self.mountinfo.write_text(f"3 2 8:1 / {self.target}/partition ro,nosuid,nodev,noexec - vfat /dev/sda1 ro\n")
        return proc, tree, device

    def start(self, success=True, tools=""):
        return self.shell('radio_start_modem "$test_sysfs" "$test_target" "$test_helper" "$test_mountinfo"',
                          success=success, tools=tools)

    def assert_rejection(self, result, reason):
        self.assertEqual(result.stdout, "")
        self.assertEqual(result.stderr, f"ORCA modem start rejected ({reason})\n")

    def test_service_syntax_and_host_guard(self):
        subprocess.run(["sh", "-n", SERVICE], check=True, timeout=5)
        self.assertIn("radio_action=discover", self.functions)
        self.assertNotIn("dd ", self.functions)
        self.assertNotIn("modprobe", self.functions)
        self.assertNotIn("crbtfw", self.functions)
        self.assertNotIn("board.bin", self.functions)
        subprocess.run(["sh", "-n", SERVICE.with_name('radio-service')], check=True, timeout=5)

    def test_native_worker_is_opt_in_bounded_and_independent_of_graphics(self):
        service = SERVICE.with_name('radio-service').read_text()
        self.assertIn('topaz-session --requested', service)
        self.assertIn('--background --make-pidfile', service)
        self.assertIn('timeout -s TERM -k 2 45', service)
        self.assertIn('radio-firmware bring-up', service)
        self.assertNotIn('before orca-topaz', service)
        self.assertIn('topaz-native)', self.functions)
        self.assertIn('/usr/libexec/orca/radio-mdt-validate', self.functions)

    def test_partition_requires_unique_verified_ufs_parent_and_label(self):
        self.partition()
        result = self.shell('radio_find_modem_partition "$test_sysfs" modem_a')
        self.assertEqual(result.stdout, "sda1\n")
        self.shell('radio_find_modem_partition "$test_sysfs" userdata', success=False)
        self.partition("sda2", "modem_a")
        self.shell('radio_find_modem_partition "$test_sysfs" modem_a', success=False)

    def test_partition_rejects_foreign_device_or_nonpartition(self):
        node, _ = self.partition(ufs=False)
        self.shell('radio_find_modem_partition "$test_sysfs" modem_a', success=False)
        (node / "uevent").write_text("DEVTYPE=disk\nPARTNAME=modem_a\n")
        self.shell('radio_find_modem_partition "$test_sysfs" modem_a', success=False)

    def test_discovery_falls_back_and_publishes_only_fixed_names(self):
        self.partition()
        _, source = self.partition("sda2", "modem_b")
        for name in ("modem.mdt", "modem.b00", "modem.b99", "modem.b100", "unrelated.bin"):
            (source / name).write_bytes(b"synthetic fixture")
        self.shell('radio_discover_modem "$test_sysfs" "$test_devices" "$test_mountinfo" "$test_target"')
        self.assertEqual(sorted(path.name for path in (self.target / "image").iterdir()),
                         ["modem.b00", "modem.b99", "modem.mdt"])
        self.assertTrue((self.target / "image/modem.mdt").is_symlink())
        self.assertEqual(self.target.stat().st_mode & 0o777, 0o700)
        self.assertEqual(len(self.log.read_text().splitlines()), 3)
        self.assertNotIn("start", self.log.read_text())
        self.assertTrue((self.target / "partition/image/modem.mdt").exists())

    def test_discovery_preserves_an_existing_runtime_directory(self):
        self.target.mkdir()
        existing = self.target / "keep"
        existing.write_bytes(b"owned by another invocation")
        self.shell('radio_discover_modem "$test_sysfs" "$test_devices" "$test_mountinfo" "$test_target"',
                   success=False)
        self.assertEqual(existing.read_bytes(), b"owned by another invocation")
        self.assertFalse(self.log.exists())

    def test_bounded_files_reject_empty_symlink_and_large_sidecar(self):
        source = self.base / "image"
        source.mkdir()
        metadata = source / "modem.mdt"
        metadata.write_bytes(b"synthetic")
        self.shell('radio_check_image ' + shlex.quote(str(source)))
        segment = source / "modem.b02"
        segment.touch()
        self.shell('radio_check_image ' + shlex.quote(str(source)), success=False)
        with segment.open("wb") as stream:
            stream.truncate(110100481)
        self.shell('radio_check_image ' + shlex.quote(str(source)), success=False)
        segment.unlink()
        segment.symlink_to(metadata)
        self.shell('radio_check_image ' + shlex.quote(str(source)), success=False)

    def test_discovery_rejects_a_writable_mount_and_cleans_owned_state(self):
        _, source = self.partition()
        (source / "modem.mdt").write_bytes(b"synthetic")
        self.shell('radio_discover_modem "$test_sysfs" "$test_devices" "$test_mountinfo" "$test_target"',
                   tools='radio_mount_matches() { return 1; }', success=False)
        self.assertFalse(self.target.exists())
        self.assertIn("umount ", self.log.read_text())

    def test_failed_unmount_preserves_the_mount_directory(self):
        self.partition()
        self.shell('radio_discover_modem "$test_sysfs" "$test_devices" "$test_mountinfo" "$test_target"',
                   tools='umount() { printf "unmount rejected\\n" >>"$test_log"; return 1; }', success=False)
        self.assertTrue((self.target / "partition/image").is_dir())

    def test_start_requires_exact_binding_firmware_and_offline_state(self):
        proc, tree, _ = self.ready_start()
        for path, bad, good, reason in (
            (tree / "compatible", b"qcom,sm6115-mpss-pas\0", b"qcom,sm6225-mpss-pas\0",
             "remoteproc compatible"),
            (proc / "firmware", b"modem.mdt\n", b"qcom/xiaomi/topaz/modem.mdt\n",
             "firmware property"),
            (proc / "state", b"running\n", b"offline\n", "remoteproc not offline"),
        ):
            with self.subTest(path=path.name):
                path.write_bytes(bad)
                self.assert_rejection(self.start(success=False), reason)
                self.assertEqual(path.read_bytes(), bad)
                self.assertFalse(self.log.exists())
                path.write_bytes(good)

    def test_start_rejects_missing_validator_and_duplicate_modem(self):
        proc, _, _ = self.ready_start()
        self.helper.chmod(0o600)
        self.assert_rejection(self.start(success=False), "validator unavailable")
        self.assertEqual((proc / "state").read_text(), "offline\n")
        self.helper.chmod(0o700)
        self.remoteproc(1)
        self.assert_rejection(self.start(success=False), "remoteproc ambiguous")
        self.assertFalse(self.log.exists())

    def test_start_rejects_bad_driver_mount_or_forged_source(self):
        proc, _, device = self.ready_start()
        (device / "driver").unlink()
        (device / "driver").symlink_to(self.base)
        self.assert_rejection(self.start(success=False), "remoteproc driver")
        (device / "driver").unlink()
        (device / "driver").symlink_to(self.sysfs / "bus/platform/drivers/qcom_q6v5_pas")
        good_mount = self.mountinfo.read_text()
        self.mountinfo.write_text(good_mount.replace(" ro,", " rw,"))
        self.assert_rejection(self.start(success=False), "firmware mount options")
        self.mountinfo.write_text(good_mount)
        link = self.target / "image/modem.mdt"
        link.unlink()
        link.symlink_to(self.base / "foreign.mdt")
        self.assert_rejection(self.start(success=False), "firmware link target")
        self.assertEqual((proc / "state").read_text(), "offline\n")
        self.assertFalse(self.log.exists())

    def test_start_calls_validator_before_explicit_state_write(self):
        proc, _, _ = self.ready_start()
        self.start()
        self.assertEqual(self.log.read_text(), "validate\nstart-request\n")
        self.assertEqual((proc / "state").read_text(), "running\n")

    def test_start_requires_a_confirmed_running_state_after_request(self):
        proc, _, _ = self.ready_start()
        result = self.start(tools='radio_request_modem_start() { return 0; }', success=False)
        self.assert_rejection(result, "remoteproc not running")
        self.assertEqual((proc / "state").read_text(), "offline\n")

    def test_start_rechecks_the_source_partition_label(self):
        proc, _, _ = self.ready_start()
        node = (self.sysfs / "class/block/sda1").resolve()
        (node / "uevent").write_text("DEVTYPE=partition\nPARTNAME=userdata\n")
        self.assert_rejection(self.start(success=False), "firmware partition label")
        self.assertEqual((proc / "state").read_text(), "offline\n")
        self.assertFalse(self.log.exists())

    def test_failed_validation_or_changed_state_prevents_start(self):
        proc, _, _ = self.ready_start()
        self.helper.write_text("#!/bin/sh\nexit 1\n")
        self.assert_rejection(self.start(success=False), "firmware metadata validation")
        self.assertEqual((proc / "state").read_text(), "offline\n")
        self.helper.write_text("#!/bin/sh\nprintf 'running\\n' >" + shlex.quote(str(proc / "state")) + "\n")
        self.assert_rejection(self.start(success=False), "remoteproc state changed")
        self.assertEqual((proc / "state").read_text(), "running\n")

    def test_start_reports_absent_remoteproc_without_touching_firmware(self):
        self.assert_rejection(self.start(success=False), "remoteproc absent")
        self.assertFalse(self.log.exists())
        self.assertFalse(self.target.exists())

    def test_start_reports_kernel_rejection_and_retains_validated_firmware(self):
        proc, _, _ = self.ready_start()
        result = self.start(success=False, tools='radio_request_modem_start() { return 1; }')
        self.assert_rejection(result, "kernel start request")
        self.assertEqual((proc / "state").read_text(), "offline\n")
        self.assertEqual(self.log.read_text(), "validate\n")
        self.assertTrue((self.target / "image/modem.mdt").is_symlink())

    def test_start_diagnostics_do_not_echo_rejected_values(self):
        proc, _, _ = self.ready_start()
        (proc / "firmware").write_text("private-unit-value\n")
        result = self.start(success=False)
        self.assert_rejection(result, "firmware property")
        self.assertNotIn("private-unit-value", result.stderr)


class RadioFirmwareMetadataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.build.cleanup)
        cls.validator = Path(cls.build.name) / "check"
        subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-I", INCLUDE,
                        CHECKER, "-o", cls.validator], check=True, timeout=30)

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.image = self.base / "image"
        self.tree = self.base / "tree"
        self.image.mkdir()
        self.modem = self.tree / "soc/remoteproc-mss@6080000"
        self.reserved = self.tree / "reserved-memory"
        self.memory = self.reserved / "modem@4ab00000"
        self.memory.mkdir(parents=True)
        self.modem.mkdir(parents=True)
        (self.modem / "memory-region").write_bytes(struct.pack(">I", 77))
        for name in ("#address-cells", "#size-cells"):
            (self.reserved / name).write_bytes(struct.pack(">I", 2))
        (self.memory / "phandle").write_bytes(struct.pack(">I", 77))
        (self.memory / "no-map").touch()
        self.memory_base = 0x4AB00000
        self.set_reservation()
        self.make_image()

    def set_reservation(self, base=None, size=0x6900000):
        if base is None:
            base = self.memory_base
        (self.memory / "reg").write_bytes(struct.pack(">QQ", base, size))

    def make_image(self, monolithic=False, external_hash=False):
        header_size = 64 + 3 * 56
        self.data = bytearray(0x1004 if monolithic else header_size + (0 if external_hash else 16))
        self.data[:7] = b"\x7fELF\x02\x01\x01"
        struct.pack_into("<I", self.data, 20, 1)
        struct.pack_into("<Q", self.data, 32, 64)
        struct.pack_into("<HHHH", self.data, 52, 64, 56, 3, 0)
        headers = (
            (0, 0, 0, 0, 0, header_size, 0, 0),
            (0, 2 << 24, header_size, 0, 0, 16, 0, 0),
            (1, (1 << 27) | 5, 0x1000, 0, 0x100000000, 4, 4096, 4096),
        )
        for index, values in enumerate(headers):
            struct.pack_into("<IIQQQQQQ", self.data, 64 + index * 56, *values)
        if not external_hash:
            self.data[header_size:header_size + 16] = b"synthetic hash!!"
        if monolithic:
            self.data[0x1000:0x1004] = b"data"
        else:
            (self.image / "modem.b02").write_bytes(b"data")
        if external_hash:
            (self.image / "modem.b01").write_bytes(b"synthetic hash!!")
        self.save()

    def save(self):
        (self.image / "modem.mdt").write_bytes(self.data)

    def validate(self, success=True):
        result = subprocess.run([self.validator, self.image, self.tree], capture_output=True, timeout=5)
        if success:
            self.assertEqual(result.returncode, 0, result.stderr.decode())
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout.decode())
        self.assertNotIn(b"4ab00000", result.stdout + result.stderr)
        return result

    def test_complete_split_image_and_relocated_reservation_pass(self):
        self.validate()
        self.set_reservation(base=0x14AB00000)
        self.validate()

    def test_monolithic_image_requires_no_split_files(self):
        self.make_image(monolithic=True)
        (self.image / "modem.b02").unlink()
        self.validate()

    def test_external_hash_file_is_required_with_exact_size(self):
        self.make_image(external_hash=True)
        self.validate()
        hash_file = self.image / "modem.b01"
        hash_file.unlink()
        self.validate(success=False)
        hash_file.write_bytes(b"short")
        self.validate(success=False)

    def test_split_segment_rejects_missing_wrong_size_symlink_and_fifo(self):
        segment = self.image / "modem.b02"
        segment.unlink()
        self.validate(success=False)
        for data in (b"", b"bad", b"extra"):
            segment.write_bytes(data)
            self.validate(success=False)
        segment.unlink()
        target = self.image / "foreign.bin"
        target.write_bytes(b"data")
        segment.symlink_to(target)
        self.validate(success=False)
        segment.unlink()
        os.mkfifo(segment)
        self.validate(success=False)

    def test_metadata_rejects_symlinks_fifo_truncation_and_invalid_elf(self):
        metadata = self.image / "modem.mdt"
        metadata.unlink()
        target = self.image / "foreign.mdt"
        target.write_bytes(self.data)
        metadata.symlink_to(target)
        self.validate(success=False)
        metadata.unlink()
        os.mkfifo(metadata)
        self.validate(success=False)
        metadata.unlink()
        metadata.write_bytes(self.data[:63])
        self.validate(success=False)
        self.data[4] = 1
        self.save()
        self.validate(success=False)

    def test_metadata_rejects_oversized_mapping(self):
        struct.pack_into("<Q", self.data, 64 + 2 * 56 + 40, 0x6901000)
        self.save()
        self.validate(success=False)

    def test_reservation_requires_exact_size_alignment_and_no_map(self):
        for base, size in ((0, 0x6900000), (0x4AB00001, 0x6900000),
                           (0x4AB00000, 0x6900001), (0xFFFFFFFFFFFFF000, 0x6900000)):
            with self.subTest(base=base, size=size):
                self.set_reservation(base, size)
                self.validate(success=False)
        self.set_reservation()
        (self.memory / "no-map").unlink()
        self.validate(success=False)

    def test_reservation_rejects_duplicate_or_unresolved_phandle(self):
        duplicate = self.reserved / "duplicate"
        duplicate.mkdir()
        for name in ("phandle", "reg", "no-map"):
            (duplicate / name).write_bytes((self.memory / name).read_bytes())
        self.validate(success=False)
        (duplicate / "phandle").write_bytes(struct.pack(">I", 88))
        self.validate()
        (self.modem / "memory-region").write_bytes(struct.pack(">I", 99))
        self.validate(success=False)


if __name__ == "__main__":
    unittest.main()
