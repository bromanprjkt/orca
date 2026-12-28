import json
from pathlib import Path
import sys
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))

import alpine_sysroot
import arm64_probe


class ProbeTests(unittest.TestCase):
    # Parser fixtures only. Integration checks use readelf on the built binary.
    header = """Class: ELF64
Data: 2's complement, little endian
Machine: AArch64
Type: DYN
Entry point address: 0x10434
[Requesting program interpreter: /lib/ld-musl-aarch64.so.1]
(NEEDED) Shared library: [libc.musl-aarch64.so.1]
"""

    def test_musl_headers(self):
        arm64_probe.check_headers(self.header)

    def test_invalid_elf(self):
        for bad in (
            self.header.replace("AArch64", "Advanced Micro Devices X86-64"),
            self.header.replace("ELF64", "ELF32"),
            self.header.replace("little endian", "big endian"),
            self.header.replace("0x10434", "0x0"),
            self.header.replace("ld-musl-aarch64.so.1", "ld-linux-aarch64.so.1"),
            self.header.replace("libc.musl-aarch64.so.1", "libc.so.6"),
            self.header + "(NEEDED) Shared library: [libfoo.so]",
            self.header + "(RUNPATH) Library runpath: [/usr/lib]",
        ):
            with self.subTest(header=bad), self.assertRaises(ValueError):
                arm64_probe.check_headers(bad)

    def test_apk_members(self):
        member = zlib.compress(b"metadata", wbits=31)
        self.assertEqual(alpine_sysroot.gzip_member(member + b"rest"), (b"metadata", b"rest"))
        with self.assertRaisesRegex(ValueError, "incomplete APK"):
            alpine_sysroot.gzip_member(member[:-1])

    def test_toolchain_pins(self):
        lock = json.loads(arm64_probe.LOCK.read_text())
        alpine = lock["alpine"]
        self.assertEqual(lock["target"], "aarch64-linux-musl")
        self.assertEqual(set(alpine["packages"]), {"musl", "musl-dev"})
        for name, pkg in alpine["packages"].items():
            self.assertTrue(pkg["url"].endswith(f"/aarch64/{name}-{alpine['version']}.apk"))
        for profile in lock["profiles"].values():
            for tool in ("clang", "lld"):
                self.assertRegex(profile[tool + "_sha256"], r"^[a-f0-9]{64}$")
        for item in [*alpine["packages"].values(), alpine["key"],
                     lock["profiles"]["ubuntu-24.04"]["lld_deb"]]:
            self.assertTrue(item["url"].startswith("https://"))
            self.assertRegex(item["sha256"], r"^[a-f0-9]{64}$")

    def test_workflow_actions_are_pinned(self):
        for path in (ROOT / ".github/workflows").glob("*.yml"):
            for line in path.read_text().splitlines():
                if "uses:" in line:
                    ref = line.split("uses:", 1)[1].split()[0]
                    self.assertRegex(ref, r"^actions/[-a-z]+@[0-9a-f]{40}$", str(path))
