"""Exercise host bundle packaging and relocation without building QEMU."""

import io
import gzip
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / name) for name in ("scripts/build", "tests/boot")]
import host_tools as tools
import qemu_host


def write_bundle_fixture(output):
    """Write packaging records. Executable version checks must be mocked."""
    prefix = output / tools.PREFIX
    (prefix / "bin").mkdir(parents=True)
    (output / "bin").mkdir()
    for name in ("openssl", "qemu-system-aarch64"):
        program = prefix / "bin" / name
        program.write_bytes(b"Packaging fixture, never executed.")
        program.chmod(0o700)
    (output / "bin/openssl").write_bytes(tools.OPENSSL_WRAPPER)
    (output / "bin/openssl").chmod(0o700)
    (output / "openssl.cnf").write_bytes(tools.OPENSSL_CONFIG)
    (output / "buildroot.config").write_text("Packaging fixture only.\n")
    (output / "build.log").write_text("No source tool build or boot was performed.\n")
    report = {"project": "ORCA", "verification": "COMPILED",
              "components": ["openssl", "qemu"], "recipe": tools.specification(),
              "source_sha256": tools.source_digest(),
              "versions": {"openssl": "fixture", "qemu": "fixture"},
              "files": tools.inventory(prefix)}
    (output / "manifest.json").write_text(json.dumps(report))
    return prefix, report


class NativeHostToolTests(unittest.TestCase):
    def test_bundle_roundtrip_preserves_read_only_modes_and_lexical_symlink_targets(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-readonly-roundtrip-") as temporary:
            root = Path(temporary)
            output = root / "built"
            prefix, report = write_bundle_fixture(output)
            for mode in (0o400, 0o440, 0o444, 0o500, 0o550, 0o555):
                path = prefix / "bin" / ("read-only-" + oct(mode))
                path.write_bytes(b"Authenticated read-only contents.\n")
                path.chmod(mode)
            (prefix / "bin/lexical-alias").symlink_to("./qemu-system-aarch64")
            report["files"] = tools.inventory(prefix)
            (output / "manifest.json").write_text(json.dumps(report))
            archive = root / "host.tar.gz"
            unpacked = root / "relocated"
            with patch.object(tools, "check_program", return_value="fixture"):
                tools.bundle(output, archive)
                tools.unpack(archive, unpacked)
                self.assertEqual(tools.verify(unpacked, "qemu")["files"], report["files"])
            self.assertEqual(os.readlink(unpacked / tools.PREFIX / "bin/lexical-alias"),
                             "./qemu-system-aarch64")

    def test_bundle_roundtrip_preserves_links_without_tar_hardlinks(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-roundtrip-") as temporary:
            root = Path(temporary)
            output = root / "built"
            prefix, report = write_bundle_fixture(output)
            original = prefix / "bin/qemu-system-aarch64"
            os.link(original, prefix / "bin/hardlink-copy")
            (prefix / "bin/relative-alias").symlink_to(original.name)
            (prefix / "lib").mkdir()
            (prefix / "lib64").symlink_to("lib")
            (prefix / "usr").symlink_to(".")
            report["files"] = tools.inventory(prefix)
            (output / "manifest.json").write_text(json.dumps(report))
            archive = root / "host.tar.gz"
            with patch.object(tools, "check_program", return_value="fixture"):
                tools.bundle(output, archive)
                with tarfile.open(archive, "r:gz") as contents:
                    self.assertFalse(any(entry.islnk() for entry in contents))
                    entry = contents.getmember(str(tools.PREFIX / "bin/relative-alias"))
                    self.assertTrue(entry.issym())
                    self.assertEqual(entry.linkname, original.name)
                unpacked = root / "relocated"
                tools.unpack(archive, unpacked)
                self.assertEqual(tools.verify(unpacked, "qemu")["files"], report["files"])
            self.assertEqual((unpacked / tools.PREFIX / "bin/hardlink-copy").read_bytes(), original.read_bytes())

    def test_inventory_rejects_writable_prefix_root(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-prefix-") as temporary:
            prefix, _ = write_bundle_fixture(Path(temporary) / "bundle")
            for mode in (0o775, 0o757, 0o1777):
                prefix.chmod(mode)
                with self.subTest(mode=oct(mode)), self.assertRaises(ValueError):
                    tools.inventory(prefix)

    def test_verify_rejects_writable_bundle_directories_before_execution(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-permissions-") as temporary:
            root = Path(temporary)
            for name in (".", "bin", "work", "work/output", str(tools.PREFIX)):
                output = root / name.replace("/", "-").replace(".", "root")
                write_bundle_fixture(output)
                (output / name).chmod(0o777)
                with self.subTest(directory=name), patch.object(tools, "check_program", return_value="fixture") as execute:
                    with self.assertRaises(ValueError):
                        tools.verify(output, "qemu")
                    execute.assert_not_called()

    def test_verify_rejects_symlinked_bundle_directories_before_execution(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-directory-links-") as temporary:
            root = Path(temporary)
            for index, name in enumerate(("bin", "work", "work/output", str(tools.PREFIX))):
                output = root / ("bundle-" + str(index))
                write_bundle_fixture(output)
                directory, relocated = output / name, root / ("relocated-" + str(index))
                directory.rename(relocated)
                directory.symlink_to(relocated, target_is_directory=True)
                with self.subTest(directory=name), patch.object(tools, "check_program", return_value="fixture") as execute:
                    with self.assertRaises(ValueError):
                        tools.verify(output, "qemu")
                    execute.assert_not_called()

    def test_unpack_still_rejects_links_escaping_destination_and_tar_hardlinks(self):
        for kind in ("parent-symlink", "absolute-symlink", "hardlink"):
            with tempfile.TemporaryDirectory(prefix="orca-host-malformed-") as temporary:
                root = Path(temporary)
                archive = root / "host.tar.gz"
                with tarfile.open(archive, "w:gz") as destination:
                    entry = tarfile.TarInfo("host/regular")
                    entry.mode, entry.size = 0o700, 1
                    destination.addfile(entry, io.BytesIO(b"x"))
                    link = tarfile.TarInfo("host/alias")
                    link.mode = 0o777
                    link.type = tarfile.LNKTYPE if kind == "hardlink" else tarfile.SYMTYPE
                    link.linkname = {"parent-symlink": "../../escape",
                                     "absolute-symlink": "/outside",
                                     "hardlink": "host/regular"}[kind]
                    destination.addfile(link)
                with self.subTest(kind=kind), patch.object(tools, "verify") as verify:
                    with self.assertRaises((ValueError, tarfile.FilterError)):
                        tools.unpack(archive, root / "output")
                    verify.assert_not_called()
                self.assertFalse((root / "escape").exists())

    def test_unpack_rejects_original_link_target_that_escapes_through_internal_link(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-lexical-link-") as temporary:
            root = Path(temporary)
            archive = root / "host.tar.gz"
            with tarfile.open(archive, "w:gz") as destination:
                for name, target in (("bridge", "."), ("alias", "bridge/../escape")):
                    entry = tarfile.TarInfo(name)
                    entry.type, entry.mode, entry.linkname = tarfile.SYMTYPE, 0o777, target
                    destination.addfile(entry)
            with patch.object(tools, "verify") as verify:
                with self.assertRaises((ValueError, tarfile.FilterError)):
                    tools.unpack(archive, root / "output")
                verify.assert_not_called()
            self.assertFalse((root / "output/alias").is_symlink())

    def test_unpack_rejects_writable_and_set_id_regular_files(self):
        for mode in (0o620, 0o602, 0o4700, 0o2700):
            with tempfile.TemporaryDirectory(prefix="orca-host-file-mode-") as temporary:
                root = Path(temporary)
                archive = root / "host.tar.gz"
                with tarfile.open(archive, "w:gz") as destination:
                    entry = tarfile.TarInfo("program")
                    entry.mode, entry.size = mode, 1
                    destination.addfile(entry, io.BytesIO(b"x"))
                with self.subTest(mode=oct(mode)), patch.object(tools, "verify") as verify:
                    with self.assertRaisesRegex(ValueError, "unsafe host bundle entry"):
                        tools.unpack(archive, root / "output")
                    verify.assert_not_called()

    def test_unpack_rejects_oversized_member_header_before_reading_its_body(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-size-bound-") as temporary:
            root = Path(temporary)
            archive = root / "host.tar.gz"
            entry = tarfile.TarInfo("oversized")
            entry.mode, entry.size = 0o600, 9
            with gzip.open(archive, "wb") as stream:
                stream.write(entry.tobuf(format=tarfile.USTAR_FORMAT))
                # There is no member body or EOF. Rejection must inspect the
                # header limit before attempting to read nonexistent content.
            with patch.object(tools, "MAXIMUM_BUNDLE_BYTES", 8, create=True), \
                    patch.object(tools, "verify") as verify:
                with self.assertRaisesRegex(ValueError, "exceeds limits"):
                    tools.unpack(archive, root / "output")
                verify.assert_not_called()

    def test_unpack_rejects_excessive_header_count_before_eof(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-count-bound-") as temporary:
            root = Path(temporary)
            archive = root / "host.tar.gz"
            with gzip.open(archive, "wb") as stream:
                for index in range(3):
                    entry = tarfile.TarInfo("member-" + str(index))
                    entry.mode, entry.size = 0o600, 1 if index == 2 else 0
                    stream.write(entry.tobuf(format=tarfile.USTAR_FORMAT))
                # The third entry has no body or EOF, as in the size test.
            with patch.object(tools, "MAXIMUM_BUNDLE_ENTRIES", 2, create=True), \
                    patch.object(tools, "verify") as verify:
                with self.assertRaisesRegex(ValueError, "exceeds limits"):
                    tools.unpack(archive, root / "output")
                verify.assert_not_called()

    def test_unpack_bounds_extended_header_payloads_before_processing(self):
        for kind in (tarfile.XHDTYPE, tarfile.XGLTYPE, tarfile.GNUTYPE_LONGNAME, tarfile.GNUTYPE_LONGLINK):
            with tempfile.TemporaryDirectory(prefix="orca-host-metadata-bound-") as temporary:
                root = Path(temporary)
                archive = root / "host.tar.gz"
                entry = tarfile.TarInfo("metadata")
                entry.mode, entry.size, entry.type = 0o600, 9, kind
                with gzip.open(archive, "wb") as stream:
                    stream.write(entry.tobuf(format=tarfile.USTAR_FORMAT))
                with self.subTest(kind=kind), \
                        patch.object(tools, "MAXIMUM_BUNDLE_METADATA_BYTES", 8), \
                        patch.object(tools, "verify") as verify:
                    with self.assertRaisesRegex(ValueError, "metadata exceeds limits"):
                        tools.unpack(archive, root / "output")
                    verify.assert_not_called()

    def test_unpack_counts_extended_headers_towards_payload_budget(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-metadata-total-") as temporary:
            root = Path(temporary)
            archive = root / "host.tar.gz"
            with tarfile.open(archive, "w:gz", format=tarfile.PAX_FORMAT) as target:
                entry = tarfile.TarInfo("member")
                entry.mode, entry.size, entry.pax_headers = 0o600, 1, {"comment": "metadata"}
                target.addfile(entry, io.BytesIO(b"x"))
            with gzip.open(archive, "rb") as stream:
                metadata = tarfile.TarInfo.frombuf(stream.read(512), "utf-8", "strict")
            with patch.object(tools, "MAXIMUM_BUNDLE_BYTES", metadata.size), \
                    patch.object(tools, "verify") as verify:
                with self.assertRaisesRegex(ValueError, "exceeds limits"):
                    tools.unpack(archive, root / "output")
                verify.assert_not_called()

    def test_unpack_rejects_equivalent_duplicate_paths(self):
        for alias in ("./program", "directory//program", "directory/./program"):
            with tempfile.TemporaryDirectory(prefix="orca-host-duplicate-") as temporary:
                root = Path(temporary)
                archive = root / "host.tar.gz"
                with tarfile.open(archive, "w:gz") as destination:
                    for name in (str(Path(alias)), alias):
                        entry = tarfile.TarInfo(name)
                        entry.mode = 0o600
                        destination.addfile(entry)
                with self.subTest(alias=alias), patch.object(tools, "verify") as verify:
                    with self.assertRaises(ValueError):
                        tools.unpack(archive, root / "output")
                    verify.assert_not_called()

    def test_relocated_commands_resolve_real_private_elf_dependencies(self):
        # These small ELF programs exercise the host loader and command
        # environment. They provide no QEMU, OpenSSL or boot verification.
        with tempfile.TemporaryDirectory(prefix="orca host relocation ") as temporary:
            root = Path(temporary)
            original = root / "original"
            prefix = original / tools.PREFIX
            (prefix / "bin").mkdir(parents=True)
            (prefix / "lib").mkdir()
            (original / "bin").mkdir()
            inner = root / "inner.c"
            inner.write_text("int orca_fixture_inner(void) { return 37; }\n")
            outer = root / "outer.c"
            outer.write_text("extern int orca_fixture_inner(void);\n"
                             "int orca_fixture_outer(void) { return orca_fixture_inner(); }\n")
            program = root / "consumer.c"
            program.write_text("#include <stdio.h>\n#include <stdlib.h>\n"
                               "extern int orca_fixture_outer(void);\n"
                               "int main(int argc, char **argv) { int i;\n"
                               "if (getenv(\"ORCA_PARENT_SECRET\")) return 2;\n"
                               "printf(\"private=%d\\n\", orca_fixture_outer());\n"
                               "for (i = 1; i < argc; ++i) puts(argv[i]); return 0; }\n")
            commands = [
                ["gcc", "-shared", "-fPIC", inner, "-Wl,-soname,liborca-fixture-inner.so",
                 "-o", prefix / "lib/liborca-fixture-inner.so"],
                ["gcc", "-shared", "-fPIC", outer, "-L" + str(prefix / "lib"),
                 "-lorca-fixture-inner", "-Wl,-soname,liborca-fixture-outer.so",
                 "-Wl,-rpath," + str(prefix / "lib"), "-o", prefix / "lib/liborca-fixture-outer.so"],
                ["gcc", program, "-L" + str(prefix / "lib"), "-lorca-fixture-outer",
                 "-Wl,-rpath," + str(prefix / "lib"), "-o", prefix / "bin/qemu-system-aarch64"],
            ]
            for command in commands:
                subprocess.run(command, check=True, capture_output=True, timeout=20)
            shutil.copyfile(prefix / "bin/qemu-system-aarch64", prefix / "bin/openssl")
            (prefix / "bin/openssl").chmod(0o700)
            (original / "bin/openssl").write_bytes(tools.OPENSSL_WRAPPER)
            (original / "bin/openssl").chmod(0o700)
            relocated = root / "new location"
            shutil.copytree(original, relocated)
            shutil.rmtree(original)
            env = dict(os.environ, ORCA_PARENT_SECRET="must not be inherited")
            for command in (tools.command(relocated, "qemu"), tools.command(relocated, "openssl"),
                            [relocated / "bin/openssl"]):
                result = subprocess.run([*command, "literal argument", "$(no-shell)"], env=env,
                                        text=True, capture_output=True, timeout=5)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stdout.splitlines(), ["private=37", "literal argument", "$(no-shell)"])

    def test_qemu_evidence_uses_bundle_root_and_checks_recorded_version(self):
        with tempfile.TemporaryDirectory(prefix="orca-host-evidence-") as temporary:
            output = Path(temporary) / "bundle"
            _, report = write_bundle_fixture(output)
            with patch.object(tools, "verify", return_value=report) as verify:
                record = qemu_host.evidence(tools.command(output, "qemu"), "fixture")
                verify.assert_called_once_with(output.resolve(), "qemu")
                self.assertEqual(record["host_manifest_sha256"], tools.digest(output / "manifest.json"))
            with patch.object(tools, "verify", return_value=report), self.assertRaises(ValueError):
                qemu_host.evidence(tools.command(output, "qemu"), "different")
