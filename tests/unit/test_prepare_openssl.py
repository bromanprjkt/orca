"""Check the pinned native OpenSSL bootstrap and private loader boundary."""

import errno
import hashlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest
import urllib.error
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/validation"))
import prepare_openssl as tools


def archive(entries):
    output = io.BytesIO()
    with tarfile.open(fileobj=output, mode="w:gz") as target:
        for name, data, kind in entries:
            item = tarfile.TarInfo(name)
            item.type = kind
            item.size = len(data) if kind == tarfile.REGTYPE else 0
            item.linkname = "/usr/bin/openssl" if kind == tarfile.SYMTYPE else ""
            target.addfile(item, io.BytesIO(data) if item.isfile() else None)
    return output.getvalue()


class NativeOpenSSLTests(unittest.TestCase):
    def test_profile_uses_native_official_libraries_and_locked_package_sources(self):
        spec = tools.specification()
        self.assertEqual(spec["packages"]["libcrypto3"]["license"], "Apache-2.0")
        self.assertEqual(spec["packages"]["musl"]["license"], "MIT")
        self.assertTrue(all(item["aports_commit"] == spec["packages"]["openssl"]["aports_commit"]
                            for name, item in spec["packages"].items() if name != "musl"))
        self.assertLess(sum(item["bytes"] for item in spec["packages"].values()), 4 * 1024 ** 2)

    def test_cached_input_is_checked_before_use(self):
        data = b"pinned archive"
        item = {"url": "https://example.invalid/openssl.apk", "sha256": hashlib.sha256(data).hexdigest()}
        with tempfile.TemporaryDirectory() as folder:
            cache = Path(folder)
            path = cache / "openssl.apk"
            path.write_bytes(data)
            self.assertEqual(tools.fetch(item, cache), data)
            path.write_bytes(data + b"changed")
            with self.assertRaisesRegex(ValueError, "checksum"):
                tools.fetch(item, cache)
            path.unlink()
            target = cache / "target"
            target.write_bytes(data)
            path.symlink_to(target)
            with self.assertRaisesRegex(ValueError, "cached"):
                tools.fetch(item, cache)

    def test_selected_archive_members_require_one_regular_file_and_exact_size(self):
        entry = ("usr/bin/openssl", b"fixture", tarfile.REGTYPE)
        self.assertEqual(tools.member(archive([entry]), entry[0], 7), b"fixture")
        for entries, size in (([entry, entry], 7), ([(entry[0], b"", tarfile.SYMTYPE)], None), ([entry], 8)):
            with self.subTest(entries=entries, size=size), self.assertRaisesRegex(ValueError, "archive member"):
                tools.member(archive(entries), entry[0], size)

    def test_only_temporary_download_failures_are_retried(self):
        data = b"pinned archive"
        item = {"url": "https://example.invalid/openssl.apk", "sha256": tools.digest(data)}
        def response(value=data, url=item["url"]):
            result = io.BytesIO(value)
            result.url = url
            return result
        temporary_errors = [urllib.error.URLError(ConnectionResetError(104, "connection reset")),
                            urllib.error.URLError(OSError(errno.ENETUNREACH, "network unreachable"))]
        for temporary in temporary_errors:
            with patch.object(tools.urllib.request, "urlopen", side_effect=[temporary, response()]) as download, patch.object(tools.time, "sleep") as wait:
                self.assertEqual(tools.fetch(item), data)
                self.assertEqual(download.call_count, 2)
                wait.assert_called_once_with(1)
        unavailable = urllib.error.HTTPError(item["url"], 503, "unavailable", None, None)
        with patch.object(tools.urllib.request, "urlopen", side_effect=unavailable) as download, patch.object(tools.time, "sleep") as wait:
            with self.assertRaises(urllib.error.HTTPError):
                tools.fetch(item)
            self.assertEqual(download.call_count, 3)
            self.assertEqual([call.args[0] for call in wait.call_args_list], [1, 2])
        missing = urllib.error.HTTPError(item["url"], 404, "missing", None, None)
        for failure in (missing, urllib.error.URLError("certificate verify failed")):
            with patch.object(tools.urllib.request, "urlopen", side_effect=failure) as download, patch.object(tools.time, "sleep") as wait:
                with self.assertRaises(urllib.error.URLError):
                    tools.fetch(item)
                self.assertEqual(download.call_count, 1)
                wait.assert_not_called()
        for reply in (response(b"changed"), response(url="http://example.invalid/openssl.apk")):
            with patch.object(tools.urllib.request, "urlopen", return_value=reply) as download, patch.object(tools.time, "sleep") as wait:
                with self.assertRaises(ValueError):
                    tools.fetch(item)
                self.assertEqual(download.call_count, 1)
                wait.assert_not_called()

    def test_package_metadata_rejects_wrong_architecture_or_duplicate_identity(self):
        item = tools.specification()["packages"]["openssl"]
        fields = {"pkgname": "openssl", "pkgver": item["version"], "arch": "x86_64",
                  "commit": item["aports_commit"], "license": item["license"], "origin": item["origin"]}
        text = "\n".join(name + " = " + value for name, value in fields.items()) + "\n"
        def package(value):
            return archive([(".PKGINFO", value.encode(), tarfile.REGTYPE)])
        tools.package_info(package(text), "openssl", item)
        for invalid in (text.replace("arch = x86_64", "arch = aarch64"), text + "pkgname = openssl\n"):
            with self.assertRaisesRegex(ValueError, "metadata"):
                tools.package_info(package(invalid), "openssl", item)

    def test_selected_elf_requires_locked_content_and_native_machine(self):
        data = bytearray(80)
        data[:6] = b"\x7fELF\x02\x01"
        data[18:20] = (62).to_bytes(2, "little")
        item = {"source": "usr/bin/openssl", "bytes": len(data), "sha256": tools.digest(data)}
        self.assertEqual(tools.selected(archive([(item["source"], data, tarfile.REGTYPE)]), item), data)
        data[18:20] = (183).to_bytes(2, "little")
        for expected_digest in (item["sha256"], tools.digest(data)):
            with self.assertRaisesRegex(ValueError, "native OpenSSL ELF"):
                tools.selected(archive([(item["source"], data, tarfile.REGTYPE)]),
                               dict(item, sha256=expected_digest))

    def test_unexpected_dynamic_dependencies_and_search_paths_are_rejected(self):
        item = {"needed": ["libcrypto.so.3", "libc.musl-x86_64.so.1"]}
        valid = "(NEEDED) Shared library: [libcrypto.so.3]\n(NEEDED) Shared library: [libc.musl-x86_64.so.1]\n"
        with patch.object(tools.subprocess, "check_output", return_value=valid):
            tools.verify_elf(Path("openssl"), item)
        for invalid in (valid + "(RUNPATH) Library runpath: [/usr/lib]\n", valid.replace("libcrypto.so.3", "libunknown.so")):
            with patch.object(tools.subprocess, "check_output", return_value=invalid), self.assertRaises(ValueError):
                tools.verify_elf(Path("openssl"), item)

    def test_missing_ml_dsa_or_wrong_provider_cannot_pass_backend_check(self):
        spec = tools.specification()
        version = "OpenSSL " + spec["openssl"] + " fixture"
        with patch.object(tools.subprocess, "check_output", side_effect=[version, "ML-DSA-87 @ default\n"]):
            self.assertEqual(tools.check_backend(Path("openssl"), spec), version)
        for listing in ("ED25519 @ default\n", "ML-DSA-87 @ other\n"):
            with patch.object(tools.subprocess, "check_output", side_effect=[version, listing]), self.assertRaisesRegex(ValueError, "unavailable"):
                tools.check_backend(Path("openssl"), spec)
        with patch.object(tools.subprocess, "check_output", return_value="OpenSSL 3.0.13 fixture"), self.assertRaisesRegex(ValueError, "version"):
            tools.check_backend(Path("openssl"), spec)

    def test_wrapper_preserves_arguments_and_selects_private_libraries(self):
        with tempfile.TemporaryDirectory(prefix="orca openssl wrapper ") as folder:
            bundle = Path(folder)
            for name in ("bin", "lib", "libexec", "providers"):
                (bundle / name).mkdir()
            wrapper = bundle / "bin/openssl"
            wrapper.write_bytes(tools.WRAPPER)
            wrapper.chmod(0o700)
            loader = bundle / "lib/ld-musl-x86_64.so.1"
            loader.write_text("#!/bin/sh\nset -eu\nprintf '%s\\n' \"$@\" \"$OPENSSL_CONF\" \"$OPENSSL_MODULES\"\n"
                              '[ -z "${LD_LIBRARY_PATH+x}${LD_PRELOAD+x}${OPENSSL_CONF_INCLUDE+x}" ]\n')
            loader.chmod(0o700)
            env = dict(os.environ, LD_LIBRARY_PATH="/unexpected", OPENSSL_CONF="/unexpected",
                       OPENSSL_MODULES="/unexpected", OPENSSL_CONF_INCLUDE="/unexpected")
            result = subprocess.run([wrapper, "one argument", "*"], env=env, capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.splitlines(), ["--library-path", str(bundle / "lib"),
                             str(bundle / "libexec/openssl"), "one argument", "*",
                             str(bundle / "openssl.cnf"), str(bundle / "providers")])


if __name__ == "__main__":
    unittest.main()
