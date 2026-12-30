"""Probe packaging and ELF parsing only. These tests never use a phone."""

import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import arm64_probe
import kernel
import topaz_kernel
import topaz_probe as probe


def fixture():
    image = bytearray(128)
    struct.pack_into("<I", image, 0, 0x14000010)
    struct.pack_into("<QQQ", image, 8, 0, 256, 10)
    image[56:60] = b"ARMd"
    elf = bytearray(120)
    elf[:7] = b"\x7fELF\x02\x01\x01"
    struct.pack_into("<HHIQQ", elf, 16, 2, 183, 1, 0, 64)
    struct.pack_into("<HHH", elf, 52, 64, 56, 1)
    struct.pack_into("<II6Q", elf, 64, 1, 5, 120, 0, 0, len(image), 256, 16)
    return bytes(elf + image)


class ProbeTests(unittest.TestCase):
    def test_elf_materializes_bss_and_arm64_header(self):
        image = probe.image_from_elf(fixture())
        self.assertEqual(len(image), 256)
        self.assertEqual(image[128:], bytes(128))
        self.assertEqual(probe.check_image(image)["memory_bytes"], 256)

    def test_reject_wrong_elf_abi_entry_and_truncation(self):
        original = fixture()
        for offset in (0, 4, 5, 6, 16, 18, 20, 24, 32, 52, 54, 56):
            data = bytearray(original)
            data[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                probe.image_from_elf(data)
        for length in (0, 63, 119, len(original) - 1):
            with self.subTest(length=length), self.assertRaises(ValueError):
                probe.image_from_elf(original[:length])

    def test_reject_dynamic_and_out_of_range_segments(self):
        for field, value in ((0, 2), (0, 3), (2, 4096), (3, 1),
                             (4, probe.LIMIT), (5, 257), (6, probe.LIMIT + 1)):
            data = bytearray(fixture())
            fields = list(struct.unpack_from("<II6Q", data, 64))
            fields[field] = value
            struct.pack_into("<II6Q", data, 64, *fields)
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                probe.image_from_elf(data)

    def test_reject_damaged_probe_header(self):
        image = probe.image_from_elf(fixture())
        for offset in (3, 4, 8, 16, 24, 32, 56, 60):
            data = bytearray(image)
            data[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                probe.check_image(data)

    def test_reject_overlapping_elf_segments(self):
        original = fixture()
        data = bytearray(original[:120] + bytes(56) + original[120:])
        struct.pack_into("<H", data, 56, 2)
        struct.pack_into("<Q", data, 72, 176)
        struct.pack_into("<II6Q", data, 120, 1, 4, 176, 0, 0, 16, 16, 16)
        with self.assertRaisesRegex(ValueError, "overlapping"):
            probe.image_from_elf(data)

    def test_probe_bundle_is_separate_from_the_linux_session(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            image = probe.image_from_elf(fixture())
            (folder / "Image").write_bytes(image)
            (folder / "probe.elf").write_bytes(fixture())
            topaz_kernel.package(folder / "Image", folder / "boot-probe.img")
            spec = json.loads(probe.LOCK.read_text())
            topaz_kernel.package(folder / "Image", folder / "boot-probe-reference.img",
                                 os_version=spec["reference_boot_os_version"])
            (folder / "build.log").write_text("format test fixture\n")
            (folder / "COPYING").write_bytes((ROOT / "LICENSES/GPL-2.0").read_bytes())
            spec = json.loads(probe.LOCK.read_text())
            text = "libfdt from Linux " + spec["linux_commit"] + "\n" + "\n".join(spec["copyright_notices"]) + "\n"
            (folder / "libfdt-license.txt").write_text(text + (ROOT / "LICENSES/BSD-2-Clause").read_text())
            pins = json.loads(arm64_probe.LOCK.read_text())["profiles"]["arch"]
            info = dict(project="ORCA", profile="topaz-boot-probe", toolchain="arch",
                        source_sha256=arm64_probe.digest_files(ROOT, probe.SOURCES),
                        image=probe.check_image(image), boot_sha256=kernel.digest(folder / "boot-probe.img"),
                        reference_boot_sha256=kernel.digest(folder / "boot-probe-reference.img"),
                        implementation="IMPLEMENTED", verification="COMPILED", device="NOT_TESTED",
                        kernel="NOT_INCLUDED", storage_access="NONE", slot_operations="NONE",
                        native_tests="PASSED", framebuffer="DT_RESERVED_ONLY",
                        tools={name: dict(sha256=pins[name + "_sha256"]) for name in ("clang", "lld")})

            def verify(**changes):
                (folder / "manifest.json").write_text(json.dumps({**info, **changes}))
                (folder / "SHA256SUMS").write_text(kernel.checksums(folder))
                return probe.verify(folder)

            self.assertEqual(verify(), probe.check_image(image)["sha256"])
            for changes in (dict(device="VERIFIED"), dict(kernel="7.3.11-orca"),
                            dict(storage_access="UFS"), dict(slot_operations="set_active"),
                            dict(native_tests="NOT_TESTED"), dict(profile="topaz-userdebug")):
                with self.subTest(changes=changes), self.assertRaises(ValueError):
                    verify(**changes)
            verify()
            (folder / "COPYING").write_text("missing license")
            with self.assertRaisesRegex(ValueError, "license notices"):
                verify()
            (folder / "COPYING").write_bytes((ROOT / "LICENSES/GPL-2.0").read_bytes())
            target = folder / "unexpected"
            target.write_text("extra")
            with self.assertRaisesRegex(ValueError, "unsafe probe bundle"):
                verify()

    def test_runtime_byte_operations_on_host(self):
        functions = ("memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "strnlen", "strchr", "strrchr")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "runtime-test"
            subprocess.run(["gcc", "-std=c11", "-D_DEFAULT_SOURCE", "-ffreestanding", "-fno-builtin",
                            "-Wall", "-Wextra", "-Werror",
                            *("-D" + name + "=probe_" + name for name in functions),
                            ROOT / "tests/kernel/topaz_probe_string_test.c",
                            probe.SOURCE / "string.c", "-o", binary], check=True, timeout=30)
            result = subprocess.run([binary], capture_output=True, text=True, check=True, timeout=5)
            self.assertIn("runtime tests passed", result.stdout)
