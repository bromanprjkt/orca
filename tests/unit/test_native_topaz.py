"""Offline native Topaz assembly tests. No phone or mounted image is used."""
import io
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts/build'))
import native_topaz as topaz
import native_topaz_kernel as kernel


class NativeTopazTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-native-topaz-unit-')
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)

    def archive(self, records):
        path = self.directory / 'rootfs.tar'
        with tarfile.open(path, 'w:') as archive:
            for name, content, mode, kind in records:
                item = tarfile.TarInfo(name)
                item.mode, item.type = mode, kind
                if kind == tarfile.SYMTYPE:
                    item.linkname = content
                elif kind == tarfile.REGTYPE:
                    item.size = len(content)
                archive.addfile(item, io.BytesIO(content) if kind == tarfile.REGTYPE else None)
        return path

    def base(self):
        records = [('.', None, 0o755, tarfile.DIRTYPE)]
        records += [(name, None, 0o755, tarfile.DIRTYPE) for name in
                    ('etc', 'etc/init.d', 'etc/runlevels', 'etc/runlevels/default', 'usr', 'usr/sbin')]
        records += [
            ('etc/passwd', b'root:x:0:0::/root:/bin/sh\n', 0o644, tarfile.REGTYPE),
            ('etc/group', b'root:x:0:\n', 0o644, tarfile.REGTYPE),
            ('etc/shadow', b'root:!:0:0:99999:7:::\n', 0o600, tarfile.REGTYPE),
            ('etc/fstab', b'old\n', 0o644, tarfile.REGTYPE),
            ('etc/init.d/orca-topaz', b'fixture service, never executed\n', 0o755, tarfile.REGTYPE),
            ('sbin', 'usr/sbin', 0o777, tarfile.SYMTYPE),
        ]
        tree = self.directory / 'tree'
        records = topaz.unpack_base(self.archive(records), tree)
        return tree, records

    def test_native_kernel_keeps_root_and_driver_contracts_and_enables_ipc_pty(self):
        requested = kernel.requested()
        self.assertEqual(requested['MEMFD_CREATE'], 'y')
        self.assertEqual(requested['UNIX98_PTYS'], 'y')
        self.assertEqual(requested['BLK_DEV_INITRD'], 'n')
        self.assertEqual(requested['CMDLINE_FORCE'], 'y')
        self.assertIn('root=PARTLABEL=userdata', requested['CMDLINE'])
        self.assertIn('orca.native_topaz_lab=1', requested['CMDLINE'])
        self.assertNotIn('orca.native_ui_lab=', requested['CMDLINE'])
        self.assertGreater(len(kernel.object_targets()), 60)
        effective = self.directory / 'config'
        effective.write_text(kernel.fragment() + 'CONFIG_ARM64=y\n')
        kernel.check_config(effective)
        for option in ('MEMFD_CREATE', 'UNIX98_PTYS', 'SECCOMP', 'EXT4_FS'):
            effective.write_text(kernel.fragment().replace('CONFIG_' + option + '=y',
                                                          '# CONFIG_' + option + ' is not set') + 'CONFIG_ARM64=y\n')
            with self.subTest(option=option), self.assertRaises(ValueError):
                kernel.check_config(effective)

    def test_full_kernel_requires_explicit_main_native_ci_request(self):
        with patch.dict(os.environ, {}, clear=True), self.assertRaises(ValueError):
            kernel.authorized_revision()

    def test_overlay_installs_locked_nonroot_identity_and_opt_in_service(self):
        tree, records = self.base()
        topaz.overlay(tree, records)
        self.assertIn('orca:x:1000:1000:', (tree / 'etc/passwd').read_text())
        self.assertIn('orca:!:', (tree / 'etc/shadow').read_text())
        self.assertEqual(records['home/orca']['uid'], 1000)
        self.assertEqual(records['home/orca']['mode'], stat.S_IFDIR | 0o700)
        self.assertEqual(records['etc/shadow']['mode'], stat.S_IFREG | 0o600)
        self.assertEqual((tree / 'usr/sbin/orca-init').read_bytes(), (ROOT / 'system/native/topaz-init.sh').read_bytes())
        self.assertEqual(os.readlink(tree / 'etc/runlevels/default/orca-topaz'), '../../init.d/orca-topaz')
        self.assertEqual((tree / 'etc/orca-profile').read_bytes(), b'topaz-native\n')
        with self.assertRaises(ValueError):
            topaz.overlay(tree, records)

    def test_existing_uid_and_link_destination_cannot_be_overwritten(self):
        tree, records = self.base()
        (tree / 'etc/passwd').write_text('root:x:0:0::/root:/bin/sh\nother:x:1000:1::/:/bin/false\n')
        with self.assertRaisesRegex(ValueError, 'identity'):
            topaz.overlay(tree, records)
        with self.assertRaisesRegex(ValueError, 'not regular'):
            topaz.write_record(tree, records, 'sbin', b'replacement')
        with self.assertRaisesRegex(ValueError, 'parent'):
            topaz.write_record(tree, records, 'sbin/escape', b'bad')

    def test_overlay_enables_radio_worker_independently_of_graphics(self):
        tree, records = self.base()
        service = (ROOT / 'system/native/radio-service').read_bytes()
        topaz.write_record(tree, records, 'etc/init.d/orca-radio', service, 0o755)
        topaz.overlay(tree, records)
        self.assertEqual(os.readlink(tree / 'etc/runlevels/default/orca-radio'),
                         '../../init.d/orca-radio')
        self.assertEqual((tree / 'etc/init.d/orca-radio').read_bytes(), service)
        self.assertNotIn('orca-radio', (ROOT / 'system/native/topaz-service').read_text())
        self.assertNotIn('orca-topaz', service.decode())

    def test_unpack_rejects_path_traversal_and_symlink_parent_before_extracting(self):
        for name in ('../escape', '/escape', 'unsafe path', 'a;quit', 'a\nquit'):
            path = self.archive([(name, b'bad', 0o644, tarfile.REGTYPE)])
            destination = self.directory / 'unsafe'
            with self.subTest(name=name), self.assertRaises(ValueError):
                topaz.unpack_base(path, destination)
            self.assertFalse(destination.exists())
        path = self.archive([('usr', '/tmp', 0o777, tarfile.SYMTYPE),
                             ('usr/escape', b'bad', 0o644, tarfile.REGTYPE)])
        with self.assertRaisesRegex(ValueError, 'parent'):
            topaz.unpack_base(path, self.directory / 'unsafe')

    @unittest.skipUnless(all(shutil.which(name) for name in ('mke2fs', 'debugfs', 'e2fsck')),
                         'e2fsprogs are required for offline image tests')
    def test_real_ext4_image_keeps_content_accounts_modes_and_long_symlink(self):
        tree, records = self.base()
        topaz.overlay(tree, records)
        long_target = 'usr/' + 'sbin/' * 13 + 'long-target'
        (tree / 'long-link').symlink_to(long_target)
        records['long-link'] = topaz.native_boot.filesystem_record(stat.S_IFLNK | 0o777, link=long_target)
        image = self.directory / 'fixture.ext4'
        size = 16 * 1024 * 1024
        topaz.make_filesystem(tree, records, image, size)
        self.assertEqual(image.stat().st_size, size)
        topaz.check_filesystem(image, records, size)
        replacement = self.directory / 'replacement'
        replacement.write_bytes(b'altered')
        topaz.debugfs(image, commands=('write ' + str(replacement) + ' /extra-file\n').encode(), write=True)
        with self.assertRaisesRegex(ValueError, 'directory contents'):
            topaz.check_filesystem(image, records, size)
        topaz.debugfs(image, commands=b'rm /extra-file\n', write=True)
        topaz.debugfs(image, commands=b'sif /home/orca uid 0\n', write=True)
        with self.assertRaisesRegex(ValueError, 'metadata'):
            topaz.check_filesystem(image, records, size)
        image.unlink()
        topaz.make_filesystem(tree, records, image, size)
        topaz.debugfs(image, commands=('rm /etc/orca-profile\nwrite ' + str(replacement) + ' /etc/orca-profile\n').encode(), write=True)
        with self.assertRaisesRegex(ValueError, 'file at'):
            topaz.check_filesystem(image, records, size)

    def test_debugfs_never_accepts_a_device_or_symlink_as_image(self):
        with self.assertRaises(ValueError):
            topaz.debugfs(Path('/dev/null'), 'stats')
        image = self.directory / 'image'
        image.write_bytes(b'fixture')
        link = self.directory / 'link'
        link.symlink_to(image)
        with self.assertRaises(ValueError):
            topaz.debugfs(link, 'stats')


if __name__ == '__main__':
    unittest.main()
