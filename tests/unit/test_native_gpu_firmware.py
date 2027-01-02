"""Read-only synthetic liblp and shell fixtures. No device or firmware is accessed."""
import hashlib
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SYSTEM = ROOT / 'system/native'


def digest_field(data, offset):
    data[offset:offset + 32] = bytes(32)
    data[offset:offset + 32] = hashlib.sha256(data).digest()


def metadata_fixture(*, modify_header=None, modify_tables=None, modify_geometry=None,
                     valid_geometry=(0, 1), valid_metadata=(0, 1), slot=0,
                     extent_records=None, header_minor=2):
    image = bytearray(2 * 1024 * 1024)
    geometry = bytearray(struct.pack('<II32sIII', 0x616c4467, 52, bytes(32), 4096, 2, 4096))
    if modify_geometry:
        modify_geometry(geometry)
    digest_field(geometry, 8)
    for copy in valid_geometry:
        image[4096 + copy * 4096:4096 + copy * 4096 + 52] = geometry
    if extent_records is None:
        extent_records = ((128, 0, 2048, 0),)
    partition = struct.pack('<36sIIII', b'vendor_a', 1, 0, len(extent_records), 0)
    extent = b''.join(struct.pack('<QIQI', *record) for record in extent_records)
    group = struct.pack('<36sIQ', b'default', 0, 0)
    block = struct.pack('<QIIQ36sI', 2048, 1048576, 0, len(image), b'super', 0)
    tables = bytearray(partition + extent + group + block)
    if modify_tables:
        modify_tables(tables)
    header = bytearray(128 if header_minor < 2 else 256)
    struct.pack_into('<IHHI', header, 0, 0x414c5030, 10, header_minor, len(header))
    struct.pack_into('<I', header, 44, len(tables))
    header[48:80] = hashlib.sha256(tables).digest()
    descriptors = ((0, 1, 52), (52, len(extent_records), 24),
                   (52 + len(extent), 1, 48), (100 + len(extent), 1, 64))
    for offset, entry in zip((80, 92, 104, 116), descriptors):
        struct.pack_into('<III', header, offset, *entry)
    if header_minor >= 2:
        struct.pack_into('<I', header, 128, 1)
    if modify_header:
        modify_header(header)
    digest_field(header, 12)
    for copy in valid_metadata:
        offset = 12288 + 4096 * (slot + copy * 2)
        image[offset:offset + len(header + tables)] = header + tables
    return image


class NativeGpuVendorTableTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.compiled = tempfile.TemporaryDirectory(prefix='orca-gpu-table-build-')
        cls.helper = Path(cls.compiled.name) / 'gpu-vendor-table'
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-pedantic', '-O2',
                        SYSTEM / 'gpu-vendor-table.c', '-lcrypto', '-o', cls.helper],
                       check=True, capture_output=True, timeout=120)

    @classmethod
    def tearDownClass(cls):
        cls.compiled.cleanup()

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-gpu-table-fixture-')
        self.addCleanup(self.temporary.cleanup)
        self.image = Path(self.temporary.name) / 'super.img'

    def inspect(self, data=None, expected=0, slot=0, partition='vendor_a'):
        if data is not None:
            self.image.write_bytes(data)
        before = hashlib.sha256(self.image.read_bytes()).digest()
        result = subprocess.run([self.helper, '--slot=' + str(slot), '--partition=' + partition,
                                 '--image=' + str(self.image)], capture_output=True, text=True, timeout=3)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        self.assertEqual(before, hashlib.sha256(self.image.read_bytes()).digest())
        if expected:
            self.assertEqual(result.stdout, '')
        return result

    def test_primary_and_backup_geometry_and_metadata_are_read_only(self):
        for geometry in ((0,), (1,)):
            for metadata in ((0,), (1,)):
                for slot in (0, 1):
                    result = self.inspect(metadata_fixture(valid_geometry=geometry,
                                                          valid_metadata=metadata, slot=slot), slot=slot)
                    self.assertEqual(result.stdout, '0 128 linear /dev/sda1 2048\n')

    def test_block_ioctl_compiles_with_musl_integer_request_prototype(self):
        header = self.image.with_name('ioctl-prototype.h')
        header.write_text('#ifndef _GNU_SOURCE\n#define _GNU_SOURCE\n#endif\n#include <sys/ioctl.h>\n'
                          'int orca_test_ioctl(int descriptor, int request, ...);\n'
                          '#define ioctl orca_test_ioctl\n')
        result = subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-pedantic',
                                 '-include', header, '-fsyntax-only', SYSTEM / 'gpu-vendor-table.c'],
                                capture_output=True, text=True, timeout=20)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_legacy_headers_and_discontiguous_physical_extents(self):
        for minor in (0, 1, 2):
            result = self.inspect(metadata_fixture(header_minor=minor,
                                                  extent_records=((128, 0, 2048, 0), (128, 0, 2304, 0))))
            self.assertEqual(result.stdout, '0 128 linear /dev/sda1 2048\n128 128 linear /dev/sda1 2304\n')
        self.inspect(metadata_fixture(extent_records=((128, 0, 2048, 0), (128, 0, 2112, 0))), 1)
        self.inspect(metadata_fixture(extent_records=((128, 0, 2048, 0),) * 129), 1)

    def test_geometry_magic_layout_slots_size_and_block_bounds(self):
        for offset, value in ((0, 0), (4, 51), (40, 0), (40, 2 ** 30), (40, 513),
                              (44, 0), (44, 5), (48, 0), (48, 768), (48, 131072)):
            with self.subTest(offset=offset, value=value):
                self.inspect(metadata_fixture(modify_geometry=lambda b: struct.pack_into('<I', b, offset, value)), 1)

    def test_header_version_flags_reserved_table_bounds_and_entry_sizes(self):
        cases = ((0, '<I', 0), (4, '<H', 11), (6, '<H', 3), (8, '<I', 128),
                 (44, '<I', 4096), (80, '<I', 999), (84, '<I', 129), (88, '<I', 53),
                 (92, '<I', 0), (96, '<I', 0), (120, '<I', 2), (128, '<I', 2), (132, '<I', 1))
        for offset, kind, value in cases:
            with self.subTest(offset=offset, value=value):
                self.inspect(metadata_fixture(modify_header=lambda b: struct.pack_into(kind, b, offset, value)), 1)

    def test_corruption_of_each_checksum_rejects_both_copies(self):
        data = metadata_fixture()
        for offset in (4096 + 8, 8192 + 8):
            data[offset] ^= 1
        self.inspect(data, 1)
        for field in (12, 48, 256):
            data = metadata_fixture()
            for copy in (0, 1):
                data[12288 + 8192 * copy + field] ^= 1
            self.inspect(data, 1)

    def test_vendor_attributes_extents_sources_and_backing_bounds(self):
        cases = ((36, '<I', 0), (36, '<I', 5), (40, '<I', 2), (44, '<I', 0), (44, '<I', 129),
                 (48, '<I', 1), (52, '<Q', 0), (52, '<Q', 4096), (60, '<I', 1),
                 (64, '<Q', 0), (64, '<Q', 4096), (64, '<Q', 2049), (72, '<I', 1),
                 (124, '<Q', 1), (140, '<Q', 1048576), (184, '<I', 1))
        for offset, kind, value in cases:
            with self.subTest(offset=offset, value=value):
                self.inspect(metadata_fixture(modify_tables=lambda b: struct.pack_into(kind, b, offset, value)), 1)
        self.inspect(metadata_fixture(), 1, partition='vendor_b')

    def test_unsafe_names_symlinks_fifo_and_non_device_path_are_rejected(self):
        for name in (b'../vendor_a', b'vendor-a', b'vendor_a\0hidden'):
            self.inspect(metadata_fixture(modify_tables=lambda b: b.__setitem__(slice(0, 36), name.ljust(36, b'\0'))), 1)
        self.image.write_bytes(metadata_fixture())
        link = self.image.with_name('link')
        link.symlink_to(self.image)
        result = subprocess.run([self.helper, '--slot=0', '--partition=vendor_a', '--image=' + str(link)],
                                capture_output=True, timeout=3)
        self.assertEqual(result.returncode, 1)
        fifo = self.image.with_name('fifo')
        os.mkfifo(fifo)
        result = subprocess.run([self.helper, '--slot=0', '--partition=vendor_a', '--image=' + str(fifo)],
                                capture_output=True, timeout=3)
        self.assertEqual(result.returncode, 1)
        result = subprocess.run([self.helper, '--slot=0', '--partition=vendor_a', '--device=' + str(self.image)],
                                capture_output=True, timeout=3)
        self.assertEqual(result.returncode, 2)


class NativeGpuFirmwareScriptTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-gpu-firmware-fixture-')
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = (SYSTEM / 'gpu-firmware.sh').read_text().split('if [ "$#" -gt 0 ]', 1)[0]

    def shell(self, body, *args, expected=0):
        result = subprocess.run(['sh', '-eu', '-c', self.source + '\n' + body, 'fixture', *map(str, args)],
                                capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def test_all_operations_are_bounded_and_mounts_mapping_are_read_only(self):
        body = r'''
gpu_tool() { printf '%s\n' "$*"; return 1; }
gpu_mount_modem /dev/sda1 /run/test || :
gpu_mount_vendor /dev/mapper/orca-gpu-vendor /run/test || :
gpu_dm create orca-gpu-vendor --readonly /run/table || :
'''
        result = self.shell(body)
        self.assertIn('-t vfat -o ro,nosuid,nodev,noexec,', result.stdout)
        self.assertIn('-t ext4 -o ro,noload,nosuid,nodev,noexec', result.stdout)
        self.assertIn('--noudevsync --noudevrules create orca-gpu-vendor --readonly', result.stdout)
        self.assertIn('/bin/busybox timeout -s TERM -k 1 5', self.source)

    def test_shader_requires_complete_bounded_regular_files_without_links(self):
        source = self.root / 'shader'
        source.mkdir()
        for name in ('a610_zap.mdt', 'a610_zap.b00', 'a610_zap.b01', 'a610_zap.b02'):
            (source / name).write_bytes(b'fixture')
        self.shell('gpu_shader_available "$1"', source)
        extra = source / 'a610_zap.b03'
        extra.symlink_to(source / 'a610_zap.b02')
        self.shell('gpu_shader_available "$1"', source, expected=1)
        extra.unlink()
        (source / 'a610_zap.b02').write_bytes(b'')
        self.shell('gpu_shader_available "$1"', source, expected=1)

    def test_mount_table_requires_exact_source_target_read_only_and_noexec(self):
        table = self.root / 'mountinfo'
        good = '15 1 253:0 / /run/test ro,nosuid,nodev,noexec - ext4 /dev/mapper/orca-gpu-vendor ro\n'
        for value, status in ((good, 0), (good.replace('ro,nosuid', 'rw,nosuid'), 1),
                              (good.replace(',noexec', ''), 1), (good + good, 1),
                              (good.replace(' - ext4 ', ' - f2fs '), 1)):
            table.write_text(value)
            self.shell('gpu_mount_matches /dev/mapper/orca-gpu-vendor /run/test vendor "$1"', table, expected=status)

    def test_existing_runtime_directory_is_not_modified_or_removed(self):
        target = self.root / 'device-firmware'
        target.mkdir()
        marker = target / 'unrelated'
        marker.write_text('untouched')
        helper = self.root / 'helper'
        helper.write_text('fixture')
        self.shell('gpu_discover "$1" "$1" "$1" "$2" "$3"', self.root, target, helper, expected=1)
        self.assertEqual(marker.read_text(), 'untouched')

    def test_service_orders_after_debug_and_never_blocks_cpu_on_discovery_failure(self):
        service = (SYSTEM / 'gpu-firmware-service').read_text()
        self.assertIn('after orca-native-debug', service)
        self.assertIn('before orca-topaz', service)
        self.assertIn('timeout -s TERM -k 2 20', service)
        self.assertIn('eend 0', service)
        body = service + '\ngpu_firmware_requested() { return 3; }\neinfo() { :; }\nstart\n'
        subprocess.run(['sh', '-eu', '-c', body], check=True, capture_output=True, timeout=3)
        subprocess.run(['sh', '-n', SYSTEM / 'gpu-firmware.sh'], check=True, capture_output=True, timeout=3)
        subprocess.run(['sh', '-n', SYSTEM / 'gpu-firmware-service'], check=True, capture_output=True, timeout=3)

    def test_partition_discovery_requires_unique_ufs_supplier(self):
        sysfs = self.root / 'sys'
        block = sysfs / 'devices/platform/soc/4804000.ufshc/host0/target0:0:0/0:0:0:0/block/sda/sda1'
        block.mkdir(parents=True)
        (block / 'partition').write_text('1\n')
        (block / 'uevent').write_text('PARTNAME=super\nDEVTYPE=partition\n')
        directory = sysfs / 'class/block'
        directory.mkdir(parents=True)
        (directory / 'sda1').symlink_to(block)
        self.assertEqual(self.shell('gpu_find_partition "$1" super', sysfs).stdout, 'sda1\n')
        (directory / 'sda2').symlink_to(block)
        self.shell('gpu_find_partition "$1" super', sysfs, expected=1)
        (directory / 'sda2').unlink()
        wrong = sysfs / 'devices/platform/soc/4805000.ufshc/host0/target0:0:0/0:0:0:0/block/sda/sda1'
        wrong.parent.mkdir(parents=True)
        block.rename(wrong)
        (directory / 'sda1').unlink()
        (directory / 'sda1').symlink_to(wrong)
        self.shell('gpu_find_partition "$1" super', sysfs, expected=1)

    def vendor_fixture(self, *, invalid_mount=False, existing_mapping=False):
        target, log, mounts = self.root / 'target', self.root / 'operations', self.root / 'mountinfo'
        helper = self.root / 'helper'
        helper.write_text('#!/bin/sh\nexit 1\n')
        helper.chmod(0o700)
        body = r'''
log=$1
target=$2
mounts=$3
helper=$4
bad=$5
exists=$6
gpu_find_partition() { [ "$2" = super ] && printf 'sda1\n'; }
gpu_block_device() { return 0; }
gpu_make_table() {
    printf 'TABLE %s %s\n' "$2" "$3" >>"$log"
    [ "$2" = 1 ] && [ "$3" = vendor_a ] || return 1
    printf '0 128 linear /dev/sda1 2048\n'
}
gpu_dm() {
    printf 'DM %s\n' "$*" >>"$log"
    case "$1" in
        info) [ "$exists" = 1 ] ;;
        create) [ "$3" = --readonly ] && [ "$4" = "$target/table" ] ;;
        mknodes|remove) return 0 ;;
        *) return 1 ;;
    esac
}
gpu_mount_vendor() {
    printf 'MOUNT\n' >>"$log"
    mkdir "$2/firmware"
    for name in a610_zap.mdt a610_zap.b00 a610_zap.b01 a610_zap.b02; do
        printf 'synthetic fixture\n' >"$2/firmware/$name"
    done
    opts=ro,nosuid,nodev,noexec
    [ "$bad" = 0 ] || opts=rw,nosuid,nodev,noexec
    printf '15 1 253:0 / %s %s - ext4 %s ro\n' "$2" "$opts" "$1" >"$mounts"
}
gpu_unmount() {
    printf 'UNMOUNT\n' >>"$log"
    for name in a610_zap.mdt a610_zap.b00 a610_zap.b01 a610_zap.b02; do
        rm "$1/firmware/$name"
    done
    rmdir "$1/firmware"
    : >"$mounts"
}
gpu_discover /unused /dev "$mounts" "$target" "$helper"
'''
        result = self.shell(body, log, target, mounts, helper, int(invalid_mount), int(existing_mapping),
                            expected=1 if invalid_mount or existing_mapping else 0)
        return result, target, log.read_text()

    def test_vendor_discovery_tries_both_metadata_slots_then_publishes_read_only_mount(self):
        result, target, operations = self.vendor_fixture()
        self.assertIn('source=device-vendor mode=read-only', result.stdout)
        self.assertEqual(os.readlink(target / 'image'), str(target / 'partition/firmware'))
        self.assertFalse((target / 'table').exists())
        self.assertIn('TABLE 0 vendor_a\nTABLE 0 vendor_b\nTABLE 1 vendor_a', operations)
        self.assertIn('DM create orca-gpu-vendor --readonly', operations)
        self.assertNotIn('DM remove', operations)
        self.assertNotIn('UNMOUNT', operations)

    def test_failed_vendor_mount_verification_releases_only_its_own_resources(self):
        _, target, operations = self.vendor_fixture(invalid_mount=True)
        self.assertFalse(target.exists())
        self.assertEqual(operations.count('DM create'), 1)
        self.assertEqual(operations.count('DM remove'), 1)
        self.assertEqual(operations.count('UNMOUNT'), 1)

    def test_existing_vendor_mapping_is_never_removed(self):
        _, target, operations = self.vendor_fixture(existing_mapping=True)
        self.assertFalse(target.exists())
        self.assertEqual(operations, 'DM info orca-gpu-vendor\n')


if __name__ == '__main__':
    unittest.main()
