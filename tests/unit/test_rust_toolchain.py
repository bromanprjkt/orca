"""Pinned compiler tests use small local archives and never download or execute Rust."""

import hashlib
import io
import json
import copy
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts/build'))
import rust_toolchain as rust


class RustToolchainTests(unittest.TestCase):
    def test_recipe_binds_host_target_and_authenticated_buildroot(self):
        spec = rust.specification()
        self.assertEqual(spec['host']['triple'], 'x86_64-unknown-linux-gnu')
        self.assertEqual(spec['target_std']['triple'], 'aarch64-unknown-linux-musl')
        self.assertFalse(spec['external_crates'])
        self.assertIn('prebuilt', spec['bootstrap'])

    def test_buildroot_recipe_must_match_both_pinned_archives(self):
        spec = rust.specification()
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary)
            folder = tree / 'package/rust-bin'
            folder.mkdir(parents=True)
            (folder / 'rust-bin.mk').write_text('RUST_BIN_VERSION = ' + spec['version'] + '\n')
            hashes = ''.join('sha256  ' + spec[name]['sha256'] + '  ' +
                             spec[name]['url'].rsplit('/', 1)[1] + '\n' for name in ('host', 'target_std'))
            (folder / 'rust-bin.hash').write_text(hashes)
            compiler = tree / 'package/rust'
            compiler.mkdir()
            (compiler / 'rust.mk').write_text('RUST_VERSION = ' + spec['version'] + '\n')
            source_hash = ('sha256  ' + spec['compiler_source']['sha256'] + '  ' +
                           spec['compiler_source']['url'].rsplit('/', 1)[1] + '\n')
            (compiler / 'rust.hash').write_text(source_hash)
            rust.check_buildroot(tree)
            (folder / 'rust-bin.hash').write_text(hashes.replace(spec['target_std']['sha256'], '0' * 64))
            with self.assertRaisesRegex(ValueError, 'Rust archive'):
                rust.check_buildroot(tree)
            (folder / 'rust-bin.hash').write_text(hashes)
            (folder / 'rust-bin.mk').write_text('RUST_BIN_VERSION = 0.0.0\n')
            with self.assertRaisesRegex(ValueError, 'Rust version'):
                rust.check_buildroot(tree)
            (folder / 'rust-bin.mk').write_text('RUST_BIN_VERSION = ' + spec['version'] + '\n')
            (compiler / 'rust.hash').write_text(source_hash.replace(spec['compiler_source']['sha256'], '0' * 64))
            with self.assertRaisesRegex(ValueError, 'source archive'):
                rust.check_buildroot(tree)

    def test_recipe_rejects_different_version_triple_or_url_origin(self):
        original = json.loads(rust.LOCK.read_text())
        for component in ('host', 'target_std', 'compiler_source'):
            for url in ('https://static.rust-lang.org/dist/rust-0.0.1-wrong-target.tar.xz',
                        original[component]['url'] + '?different=1',
                        original[component]['url'].replace('https://', 'http://')):
                changed = copy.deepcopy(original)
                changed[component]['url'] = url
                with self.subTest(component=component, url=url), patch.object(
                        rust.json, 'loads', side_effect=[changed, json.loads((ROOT / 'build/native/source-base.json').read_text())]):
                    with self.assertRaisesRegex(ValueError, 'archive pin'):
                        rust.specification()

    def test_offline_archive_requires_exact_digest_regular_file_and_size(self):
        data = b'pinned compiler fixture, not an executable'
        item = {'sha256': hashlib.sha256(data).hexdigest()}
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            archive = folder / 'input'
            archive.write_bytes(data)
            self.assertEqual(rust.acquire(item, folder / 'unused', archive), archive)
            alias = folder / 'alias'
            alias.symlink_to(archive)
            for bad in (alias, folder):
                with self.assertRaisesRegex(ValueError, 'offline Rust archive'):
                    rust.acquire(item, folder / 'unused', bad)
            archive.write_bytes(data + b'changed')
            with self.assertRaisesRegex(ValueError, 'checksum'):
                rust.acquire(item, folder / 'unused', archive)
            with patch.object(rust, 'MAXIMUM_ARCHIVE', 1), self.assertRaises(ValueError):
                rust.acquire(item, folder / 'unused', archive)

    def test_download_never_publishes_partial_or_wrong_digest(self):
        class Response(io.BytesIO):
            url = 'https://static.rust-lang.org/dist/test.tar.xz'
        data = b'complete archive fixture'
        item = {'url': Response.url, 'sha256': hashlib.sha256(data).hexdigest()}
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / 'output.tar.xz'
            with patch.object(rust.urllib.request, 'urlopen', return_value=Response(data)):
                rust.acquire(item, archive)
            self.assertEqual(archive.read_bytes(), data)
            archive.unlink()
            with patch.object(rust.urllib.request, 'urlopen', return_value=Response(data + b'changed')):
                with self.assertRaisesRegex(ValueError, 'checksum'):
                    rust.acquire(item, archive)
            self.assertFalse(archive.exists())
            self.assertFalse(archive.with_suffix('.part').exists())
            with patch.object(rust, 'MAXIMUM_ARCHIVE', 1), patch.object(
                    rust.urllib.request, 'urlopen', return_value=Response(data)):
                with self.assertRaisesRegex(ValueError, 'limit'):
                    rust.acquire(item, archive)
            self.assertFalse(archive.exists())
            self.assertFalse(archive.with_suffix('.part').exists())

    def archive(self, path, name, *, link=None):
        with tarfile.open(path, 'w:xz') as output:
            item = tarfile.TarInfo(name)
            if link is not None:
                item.type, item.linkname = tarfile.SYMTYPE, link
                output.addfile(item)
            else:
                item.size = 3
                output.addfile(item, io.BytesIO(b'abc'))

    def test_extraction_prefix_paths_links_and_size_are_bounded(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            archive = folder / 'input.tar.xz'
            target = folder / 'out'
            self.archive(archive, 'rust-test/file')
            self.assertEqual(rust.extract(archive, target, 'rust-test'), target / 'rust-test')
            self.assertEqual((target / 'rust-test/file').read_bytes(), b'abc')
            for name in ('other/file', '../outside', '/rust-test/file', 'rust-test/../escape'):
                self.archive(archive, name)
                with self.subTest(name=name), self.assertRaises(ValueError):
                    rust.extract(archive, target, 'rust-test')
            self.archive(archive, 'rust-test/link', link='../../escape')
            with self.assertRaises(tarfile.FilterError):
                rust.extract(archive, target, 'rust-test')
            self.archive(archive, 'rust-test/big')
            with patch.object(rust, 'MAXIMUM_CONTENT', 2), self.assertRaisesRegex(ValueError, 'limit'):
                rust.extract(archive, target, 'rust-test')

    def test_installed_compiler_digest_is_checked_before_execution(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            output.chmod(0o700)
            program = output / 'install/bin/rustc'
            program.parent.mkdir(parents=True)
            program.write_bytes(b'compiler fixture, never executed')
            program.chmod(0o700)
            spec = rust.specification()
            version = 'rustc ' + spec['version'] + ' (test fixture)'
            report = {'recipe': spec, 'verification': 'PREBUILT_TOOLCHAIN_VERIFIED',
                      'version': version, 'rustc_sha256': rust.digest(program),
                      'files': rust.inventory(output / 'install')}
            (output / 'manifest.json').write_text(json.dumps(report))
            with patch.object(rust.subprocess, 'check_output', return_value=version + '\n'):
                self.assertEqual(rust.verify(output), program)
            program.write_bytes(b'changed')
            with patch.object(rust.subprocess, 'check_output') as execute, self.assertRaisesRegex(ValueError, 'contents'):
                rust.verify(output)
            execute.assert_not_called()

    def test_streaming_extraction_keeps_selected_components_and_installer_only(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            archive = folder / 'input.tar.xz'
            with tarfile.open(archive, 'w:xz') as output:
                for name in ('rust-test/install.sh', 'rust-test/rustc/bin/rustc',
                             'rust-test/rust-std/lib/example', 'rust-test/rust-docs/many/files'):
                    item = tarfile.TarInfo(name)
                    item.size = 3
                    output.addfile(item, io.BytesIO(b'abc'))
            root = rust.extract(archive, folder / 'out', 'rust-test', ('rustc', 'rust-std'))
            self.assertEqual((root / 'install.sh').read_bytes(), b'abc')
            self.assertTrue((root / 'rustc/bin/rustc').is_file())
            self.assertTrue((root / 'rust-std/lib/example').is_file())
            self.assertFalse((root / 'rust-docs').exists())


if __name__ == '__main__':
    unittest.main()
