from pathlib import Path
import tarfile
import tempfile
import unittest

import test_native_base as base_tests

native = base_tests.native
BUNDLE = "usr/lib/orca/applications/org.orca.calculator"
DIRECTORIES = ("usr/lib/orca", "usr/lib/orca/applications",
               *("usr/lib/orca/applications/" + name for name in native.NATIVE_APPLICATIONS))
APPLICATION_FILES = tuple(path for name in native.NATIVE_APPLICATIONS for path in
                          ("usr/lib/orca/applications/" + name + "/application.conf",
                           "usr/lib/orca/applications/" + name + "/orca-" + name.rsplit(".", 1)[-1]))


def native_application_records():
    """Construct archive fixtures for inspection, without runnable ARM64 code."""
    return base_tests.native_component_records()


class NativePackageSecurityTests(unittest.TestCase):
    def check_archive(self, records):
        with tempfile.TemporaryDirectory(prefix="orca-native-package-security-") as temporary:
            archive = Path(temporary) / "rootfs.tar"
            base_tests.write_native_rootfs(archive, records)
            native.check_rootfs(archive, native_components=True)

    def test_regular_owned_native_bundle_is_accepted(self):
        self.check_archive(native_application_records())

    def test_application_directories_reject_group_or_other_write(self):
        for name in DIRECTORIES:
            for mode in (0o775, 0o757, 0o1777):
                records = native_application_records()
                records[name][0].mode = mode
                with self.subTest(directory=name, mode=oct(mode)), self.assertRaises(ValueError):
                    self.check_archive(records)

    def test_application_directory_aliases_are_rejected(self):
        for name in DIRECTORIES:
            records = native_application_records()
            relocated = "usr/share/orca/relocated"
            for key in tuple(records):
                if key == name or key.startswith(name + "/"):
                    entry, data = records.pop(key)
                    replacement = relocated + key[len(name):]
                    records[replacement] = entry.replace(name=replacement), data
            alias = tarfile.TarInfo(name)
            alias.type, alias.mode, alias.linkname = tarfile.SYMTYPE, 0o777, "/" + relocated
            records[name] = alias, None
            with self.subTest(directory=name), self.assertRaises(ValueError):
                self.check_archive(records)

    def test_application_metadata_and_executable_reject_symlinks(self):
        for name in APPLICATION_FILES:
            records = native_application_records()
            entry, data = records[name]
            records[name + ".real"] = entry.replace(name=name + ".real"), data
            alias = tarfile.TarInfo(name)
            alias.type, alias.mode = tarfile.SYMTYPE, 0o777
            alias.linkname = Path(name).name + ".real"
            records[name] = alias, None
            with self.subTest(file=name), self.assertRaises(ValueError):
                self.check_archive(records)

    def test_packaged_application_files_require_regular_archive_records(self):
        # The package installs separate regular records. This artifact contract
        # is stricter than runtime O_NOFOLLOW, which permits trusted hardlinks.
        for name in (*native.NATIVE_PROGRAMS, APPLICATION_FILES[0]):
            records = native_application_records()
            entry, data = records[name]
            records[name + ".real"] = entry.replace(name=name + ".real"), data
            alias = tarfile.TarInfo(name)
            alias.type, alias.mode, alias.linkname = tarfile.LNKTYPE, entry.mode, name + ".real"
            records[name] = alias, None
            with self.subTest(file=name), self.assertRaises(ValueError):
                self.check_archive(records)

    def test_application_metadata_and_executable_reject_unsafe_modes_and_owners(self):
        for name in APPLICATION_FILES:
            for field, value in (("mode", 0o777), ("mode", 0o775), ("uid", 1), ("gid", 1)):
                records = native_application_records()
                setattr(records[name][0], field, value)
                with self.subTest(file=name, field=field, value=value), self.assertRaises(ValueError):
                    self.check_archive(records)

    def test_application_metadata_bytes_are_bound_to_source(self):
        records = native_application_records()
        entry, data = records[APPLICATION_FILES[0]]
        replacement = data.replace(b"executable=orca-calculator", b"executable=untrusted")
        self.assertNotEqual(replacement, data)
        entry.size = len(replacement)
        records[APPLICATION_FILES[0]] = entry, replacement
        with self.assertRaises(ValueError):
            self.check_archive(records)
