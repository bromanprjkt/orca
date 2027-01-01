"""Check source-built host tools without compiling them in unit tests."""
import copy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / x) for x in ('scripts/build', 'scripts/validation', 'tests/boot')]
import host_tools as tools
import prepare_openssl
import qemu_host


class SourceHostToolsTests(unittest.TestCase):
    def test_recipe_matches_bootstrap_and_upstream_sources(self):
        spec = tools.specification()
        self.assertEqual(spec['openssl']['license'], 'Apache-2.0')
        self.assertEqual(spec['openssl']['target'], 'host-libopenssl')
        self.assertTrue(spec['qemu']['source'].startswith('https://download.qemu.org/'))
        self.assertEqual(spec['buildroot']['sha256'],
                         json.loads(tools.native_base.LOCK.read_text())['buildroot']['sha256'])
        for path in (tools.LOCK, Path(tools.__file__)):
            self.assertNotIn('.apk', path.read_text())
        config = tools.CONFIG.read_text().splitlines()
        for option in ('BR2_aarch64=y', 'BR2_DOWNLOAD_FORCE_CHECK_HASHES=y',
                       'BR2_PACKAGE_HOST_QEMU=y', 'BR2_PACKAGE_HOST_QEMU_SYSTEM_MODE=y'):
            self.assertIn(option, config)

    def test_inventory_binds_regular_files_modes_and_internal_links(self):
        with tempfile.TemporaryDirectory() as temporary:
            prefix = Path(temporary)
            file = prefix / 'program'
            file.write_bytes(b'fixture')
            file.chmod(0o700)
            (prefix / 'alias').symlink_to(file.name)
            record = tools.inventory(prefix)
            self.assertEqual(record['program'], {'sha256': tools.digest(file), 'mode': 0o700})
            self.assertEqual(record['alias'], {'link': 'program'})
            file.write_bytes(b'changed')
            self.assertNotEqual(tools.inventory(prefix), record)

    def test_inventory_rejects_escape_fifo_and_writable_program(self):
        with tempfile.TemporaryDirectory() as temporary:
            prefix = Path(temporary) / 'host'
            prefix.mkdir()
            file = prefix / 'program'
            file.write_bytes(b'fixture')
            for mode in (0o777, 0o775, 0o4755):
                file.chmod(mode)
                with self.subTest(mode=mode), self.assertRaises(ValueError):
                    tools.inventory(prefix)
            file.chmod(0o700)
            link = prefix / 'escape'
            link.symlink_to('../outside')
            with self.assertRaisesRegex(ValueError, 'escapes'):
                tools.inventory(prefix)
            link.unlink()
            os.mkfifo(link)
            with self.assertRaisesRegex(ValueError, 'entry'):
                tools.inventory(prefix)

    def test_wrong_buildroot_pin_and_component_source_are_rejected(self):
        original = tools.specification()
        for field, key, value in (('buildroot', 'sha256', '0' * 64),
                                  ('openssl', 'target', 'all'),
                                  ('qemu', 'source', 'http://example.invalid/source')):
            changed = copy.deepcopy(original)
            changed[field][key] = value
            with tempfile.TemporaryDirectory() as temporary:
                lock = Path(temporary) / 'lock.json'
                lock.write_text(json.dumps(changed))
                with patch.object(tools, 'LOCK', lock), self.assertRaises(ValueError):
                    tools.specification()

    def test_source_digest_changes_with_recipe(self):
        with tempfile.TemporaryDirectory() as temporary:
            lock = Path(temporary) / 'lock.json'
            lock.write_bytes(tools.LOCK.read_bytes())
            with patch.object(tools, 'ROOT', Path('/')), patch.object(tools, 'LOCK', lock):
                first = tools.source_digest()
                lock.write_bytes(lock.read_bytes() + b'\n')
                self.assertNotEqual(tools.source_digest(), first)

    def test_preparation_refuses_root_and_existing_destination(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            with patch.object(tools.os, 'geteuid', return_value=0), self.assertRaisesRegex(ValueError, 'regular user'):
                tools.prepare(root / 'new', 'openssl')
            with patch.object(tools.os, 'geteuid', return_value=1000), \
                    patch.object(tools.platform, 'machine', return_value='x86_64'), \
                    self.assertRaisesRegex(ValueError, 'new host tool'):
                tools.prepare(root, 'openssl')

    def test_wrapper_keeps_literal_arguments_and_uses_private_libraries(self):
        with tempfile.TemporaryDirectory(prefix='orca host wrapper ') as temporary:
            root = Path(temporary)
            (root / 'bin').mkdir()
            prefix = root / tools.PREFIX
            (prefix / 'bin').mkdir(parents=True)
            program = prefix / 'bin/openssl'
            program.write_text('#!/bin/sh\nprintf "%s\\n" "$@" "$OPENSSL_CONF" "$OPENSSL_MODULES" "$LD_LIBRARY_PATH"\n')
            program.chmod(0o700)
            wrapper = root / 'bin/openssl'
            wrapper.write_bytes(tools.OPENSSL_WRAPPER)
            wrapper.chmod(0o700)
            env = dict(os.environ, OPENSSL_CONF='/unexpected', OPENSSL_MODULES='/unexpected')
            result = subprocess.run([wrapper, 'one argument', '*'], env=env, text=True, capture_output=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.splitlines(), ['one argument', '*', str(root / 'openssl.cnf'),
                             str(prefix / 'lib/ossl-modules'), str(prefix / 'lib')])

    def test_backend_requires_default_ml_dsa_provider_and_correct_version(self):
        spec = tools.specification()
        version = 'OpenSSL ' + spec['openssl']['version'] + ' fixture'
        with patch.object(tools.subprocess, 'check_output', side_effect=[version, 'ML-DSA-87 @ default\n']):
            self.assertEqual(tools.check_program(Path('/fixture'), 'openssl', spec), version)
        for listing in ('ED25519 @ default\n', 'ML-DSA-87 @ other\n'):
            with patch.object(tools.subprocess, 'check_output', side_effect=[version, listing]), self.assertRaises(ValueError):
                tools.check_program(Path('/fixture'), 'openssl', spec)
        with patch.object(tools.subprocess, 'check_output', return_value='OpenSSL 3.0.13 fixture'), self.assertRaises(ValueError):
            tools.check_program(Path('/fixture'), 'openssl', spec)

    def test_entry_point_uses_source_builder(self):
        with patch.object(tools, 'prepare') as build:
            self.assertEqual(prepare_openssl.prepare(Path('/new'), Path('/cache'), 2), Path('/new/bin/openssl'))
        build.assert_called_once_with(Path('/new'), 'openssl', Path('/cache'), 2)

    def test_qemu_requires_verified_source_bundle(self):
        with patch.dict(os.environ, {}, clear=True), self.assertRaisesRegex(ValueError, 'source-built'):
            qemu_host.prepare(Path('/work'))
        with patch.object(tools, 'verify', side_effect=ValueError('changed host binary')), self.assertRaises(ValueError):
            qemu_host.prepare(Path('/work'), Path('/bundle'))
        spec = tools.specification()
        record = {'origin': 'ORCA source-built private host tools', 'recipe': spec,
                  'host_source_sha256': tools.source_digest(), 'binary_sha256': 'a' * 64,
                  'host_manifest_sha256': 'b' * 64,
                  'version': 'QEMU emulator version ' + spec['qemu']['version'] + ' fixture'}
        qemu_host.check_evidence(record)
        for field, value in (('recipe', {}), ('host_source_sha256', '0' * 64),
                             ('binary_sha256', 'unknown'), ('host_manifest_sha256', '0' * 64)):
            with self.subTest(field=field), self.assertRaises(ValueError):
                qemu_host.check_evidence(record | {field: value})

    def test_unpack_rejects_traversal_duplicates_special_files_and_privilege_bits(self):
        import io
        import tarfile
        for kind in ('traversal', 'duplicate', 'device', 'setid'):
            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                archive = root / 'host.tar.gz'
                with tarfile.open(archive, 'w:gz') as target:
                    entry = tarfile.TarInfo('../escape' if kind == 'traversal' else 'program')
                    entry.mode = 0o4755 if kind == 'setid' else 0o700
                    entry.size = 0
                    if kind == 'device':entry.type = tarfile.CHRTYPE
                    target.addfile(entry)
                    if kind == 'duplicate':target.addfile(entry)
                with patch.object(tools, 'verify') as verify, self.assertRaises(ValueError):
                    tools.unpack(archive, root / 'output')
                verify.assert_not_called()
                self.assertFalse((root / 'escape').exists())

    def test_source_bundle_preserves_internal_symlinks_and_verifies_after_extraction(self):
        import tarfile
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive = root / 'host.tar.gz'
            with tarfile.open(archive, 'w:gz') as target:
                entry = tarfile.TarInfo('host/program')
                entry.mode = 0o700
                target.addfile(entry)
                link = tarfile.TarInfo('host/alias')
                link.mode, link.type, link.linkname = 0o777, tarfile.SYMTYPE, 'program'
                target.addfile(link)
            output = root / 'output'
            with patch.object(tools, 'verify') as verify:
                tools.unpack(archive, output)
                verify.assert_called_once_with(output, 'qemu')
            self.assertEqual(os.readlink(output / 'host/alias'), 'program')
