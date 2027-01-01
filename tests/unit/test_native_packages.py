from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import unittest

import test_native_base as base_tests

native = base_tests.native
ROOT = native.ROOT


class NativePackageTests(unittest.TestCase):
    def test_buildroot_package_builds_and_stages_actual_host_programs(self):
        # Execute the real package macros with the host compiler. ARM64 source
        # compilation and boot remain separate CI results.
        with tempfile.TemporaryDirectory(prefix="orca-native-package-") as temporary:
            work = Path(temporary)
            source, staging, target = work / "source", work / "staging", work / "target"
            for part in ("core", "framework", "graphics", "runtime", "ui/native", "applications/native"):
                (source / part).parent.mkdir(parents=True, exist_ok=True)
                shutil.copytree(ROOT / part, source / part)
            for part in ("core", "graphics"):
                subprocess.run(["make", "-C", source / part, "BUILD_DIR=" + str(staging / "usr/lib")],
                               check=True, capture_output=True, timeout=30)
            recipe = native.EXTERNAL / "package/orca-native/orca-native.mk"
            makefile = work / "package.mk"
            makefile.write_text(
                f"TARGET_DIR = {target}\nSTAGING_DIR = {staging}\n"
                "TARGET_CONFIGURE_OPTS = CC=gcc AR=ar\nTARGET_CFLAGS = -O2\nINSTALL = install\n"
                f"include {recipe}\n{source}/package-stamp:\n"
                "\t$(ORCA_NATIVE_BUILD_CMDS)\n\t$(ORCA_NATIVE_INSTALL_TARGET_CMDS)\n"
                "\t$(ORCA_NATIVE_INSTALL_STAGING_CMDS)\n")
            subprocess.run(["make", "--no-print-directory", "-f", makefile],
                           check=True, capture_output=True, timeout=90)
            for name in native.NATIVE_PROGRAMS:
                with self.subTest(program=name):
                    program = target / name
                    self.assertTrue(program.is_file())
                    self.assertEqual(program.stat().st_mode & 0o777, 0o755)
                    report = subprocess.check_output(["readelf", "-dW", program], text=True, timeout=5)
                    self.assertNotIn("libQt", report)
                    self.assertNotIn("libwayland", report)
                    self.assertNotIn("libapk", report)
            for name, source_header in native.NATIVE_HEADERS.items():
                self.assertEqual((staging / "usr" / name).read_bytes(), source_header.read_bytes())
            for name, expected in native.NATIVE_LIBRARIES.items():
                report = subprocess.check_output(["readelf", "-sW", staging / "usr" / name],
                                                 text=True, timeout=5)
                import re
                exported = set(re.findall(
                    r"^\s*\d+:\s+[0-9a-f]+\s+\d+\s+FUNC\s+GLOBAL\s+DEFAULT\s+\d+\s+(\S+)$",
                    report, re.M))
                self.assertEqual(exported, expected, name)
            metadata = "usr/lib/orca/applications/org.orca.calculator/application.conf"
            self.assertEqual((target / metadata).read_bytes(),
                             (ROOT / "applications/native/org.orca.calculator/application.conf").read_bytes())

    def test_native_rootfs_requires_compiled_programs_metadata_and_lab_contract(self):
        # Structural ELF fixtures are inspected by readelf and never executed.
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            records = base_tests.native_rootfs_records()
            for name in ("usr/lib/orca", "usr/lib/orca/applications",
                         "usr/lib/orca/applications/org.orca.calculator"):
                item = tarfile.TarInfo(name)
                item.type, item.mode = tarfile.DIRTYPE, 0o755
                records[name] = item, None
            files = {name: (base_tests.synthetic_core_elf(), 0o755) for name in native.NATIVE_PROGRAMS}
            files["usr/lib/orca/applications/org.orca.calculator/application.conf"] = (
                (ROOT / "applications/native/org.orca.calculator/application.conf").read_bytes(), 0o644)
            for source in ("native-ui-check",):
                files["usr/libexec/orca/" + source] = (
                    (native.EXTERNAL / source).read_bytes(), 0o755)
            for name, (data, mode) in files.items():
                item = tarfile.TarInfo(name)
                item.size, item.mode = len(data), mode
                records[name] = item, data
            base_tests.write_native_rootfs(archive, records)
            native.check_rootfs(archive, native_components=True)
            for name in files:
                missing = {key: value for key, value in records.items() if key != name}
                base_tests.write_native_rootfs(archive, missing)
                with self.subTest(missing=name), self.assertRaises(ValueError):
                    native.check_rootfs(archive, native_components=True)
            metadata = "usr/lib/orca/applications/org.orca.calculator/application.conf"
            item, data = records[metadata]
            records[metadata] = item, data.replace(b"org.orca.calculator", b"org.orca.suspicious")
            records[metadata][0].size = len(records[metadata][1])
            base_tests.write_native_rootfs(archive, records)
            with self.assertRaises(ValueError):
                native.check_rootfs(archive, native_components=True)
