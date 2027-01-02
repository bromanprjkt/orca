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
            native.stage_sources(source)
            self.assertEqual((source / native.RADIO_HEADER.relative_to(ROOT)).read_bytes(),
                             native.RADIO_HEADER.read_bytes())
            self.assertEqual((source / 'LICENSES/GPL-2.0').read_bytes(),
                             (ROOT / 'LICENSES/GPL-2.0').read_bytes())
            for part in ("core", "graphics"):
                try:
                    subprocess.run(["make", "-C", source / part, "BUILD_DIR=" + str(staging / "usr/lib")],
                                   check=True, capture_output=True, timeout=120)
                except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as failure:
                    output = (failure.stdout or b'') + (failure.stderr or b'')
                    self.fail(type(failure).__name__ + '\n' + output[-16384:].decode('utf-8', errors='replace'))
            recipe = native.EXTERNAL / "package/orca-native/orca-native.mk"
            self.assertIn('GPL-2.0-only (radio-mdt-validate)', recipe.read_text())
            self.assertIn('ORCA_NATIVE_LICENSE_FILES = LICENSES/GPL-2.0', recipe.read_text())
            makefile = work / "package.mk"
            compiler = Path(shutil.which('rustc')).resolve()
            makefile.write_text(
                f"TARGET_DIR = {target}\nSTAGING_DIR = {staging}\n"
                f"HOST_DIR = {compiler.parent.parent}\nRUSTC_TARGET_NAME = \n"
                "ORCA_RUSTFLAGS = -C opt-level=2 -C panic=abort -C relocation-model=pic\n"
                "TARGET_CONFIGURE_OPTS = CC=gcc CXX=g++ AR=ar\nTARGET_CFLAGS = -O2\nTARGET_CXXFLAGS = -O2\nINSTALL = install\n"
                f"include {recipe}\n{source}/package-stamp:\n"
                "\t$(ORCA_NATIVE_BUILD_CMDS)\n\t$(ORCA_NATIVE_INSTALL_TARGET_CMDS)\n"
                "\t$(ORCA_NATIVE_INSTALL_STAGING_CMDS)\n")
            try:
                subprocess.run(["make", "--no-print-directory", "-f", makefile],
                               check=True, capture_output=True, timeout=240)
            except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as failure:
                output = (failure.stdout or b'') + (failure.stderr or b'')
                self.fail(type(failure).__name__ + '\n' + output[-16384:].decode('utf-8', errors='replace'))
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
            for name, expected in native.NATIVE_SCRIPTS.items():
                # The post-build hook installs this script in a separate test.
                if name == 'usr/libexec/orca/native-ui-check':
                    continue
                self.assertEqual((target / name).read_bytes(), expected.read_bytes())
                self.assertEqual((target / name).stat().st_mode & 0o777, 0o755)
            for name, expected in native.NATIVE_RADIO_LINKS.items():
                self.assertTrue((target / name).is_symlink())
                self.assertEqual((target / name).readlink(), Path(expected))
            for name, expected in native.NATIVE_LIBRARIES.items():
                report = subprocess.check_output(["readelf", "-sW", staging / "usr" / name],
                                                 text=True, timeout=5)
                import re
                exported = set(re.findall(
                    r"^\s*\d+:\s+[0-9a-f]+\s+\d+\s+FUNC\s+GLOBAL\s+DEFAULT\s+\d+\s+(\S+)$",
                    report, re.M))
                self.assertEqual({symbol for symbol in exported if symbol.startswith('orca_')}, expected, name)
            metadata = "usr/lib/orca/applications/org.orca.calculator/application.conf"
            self.assertEqual((target / metadata).read_bytes(),
                             (ROOT / "applications/native/org.orca.calculator/application.conf").read_bytes())

    def test_native_rootfs_requires_compiled_programs_metadata_and_lab_contract(self):
        # Structural ELF fixtures are inspected by readelf and never executed.
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            records = base_tests.native_component_records()
            files = set(native.NATIVE_PROGRAMS) | set(native.NATIVE_SCRIPTS)
            files |= {"usr/lib/orca/applications/" + name + "/application.conf" for name in native.NATIVE_APPLICATIONS}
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
