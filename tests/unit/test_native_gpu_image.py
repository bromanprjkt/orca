"""GPU image and SQE checks use structural fixtures, without executing ARM64."""
import copy
import hashlib
import json
import os
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts/build'))
import native_base as native
import test_native_base as fixtures


class NativeGpuImageTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-gpu-image-')
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)
        self.spec = json.loads(native.GPU_FIRMWARE_LOCK.read_text())
        self.data = b'unit fixture SQE bytes, never executed'
        self.spec['firmware']['qcom/a630_sqe.fw'].update(
            bytes=len(self.data), sha256=hashlib.sha256(self.data).hexdigest())
        self.lock = self.directory / 'firmware.json'
        self.lock.write_text(json.dumps(self.spec))

    def test_cache_is_hash_checked_and_includes_notices_without_device_zap(self):
        cache = self.directory / 'cache'
        cache.mkdir()
        (cache / 'a630_sqe.fw').write_bytes(self.data)
        selected = self.directory / 'selected'
        with patch.object(native, 'GPU_FIRMWARE_LOCK', self.lock), \
                patch.dict(os.environ, ORCA_FIRMWARE_INPUTS=str(cache)), patch.object(native, 'fetch') as fetch:
            native.prepare_gpu_firmware(selected)
            fetch.assert_not_called()
            staged = selected / 'system/native/firmware'
            self.assertEqual((staged / 'qcom/a630_sqe.fw').read_bytes(), self.data)
            self.assertEqual({p.name for p in staged.rglob('*') if p.is_file()},
                             {'a630_sqe.fw', *self.spec['notices']})
            with self.assertRaisesRegex(ValueError, 'already exists'):
                native.prepare_gpu_firmware(selected)
            (cache / 'a630_sqe.fw').write_bytes(b'x' * len(self.data))
            with self.assertRaisesRegex(ValueError, 'checksum'):
                native.prepare_gpu_firmware(self.directory / 'bad')
            (cache / 'a630_sqe.fw').unlink()
            (cache / 'a630_sqe.fw').symlink_to(staged / 'qcom/a630_sqe.fw')
            with self.assertRaisesRegex(ValueError, 'unsafe'):
                native.prepare_gpu_firmware(self.directory / 'alias')

    def test_fetch_uses_pinned_origin_revision_path_and_rechecks_returned_bytes(self):
        environment = {k: v for k, v in os.environ.items() if k != 'ORCA_FIRMWARE_INPUTS'}
        with patch.object(native, 'GPU_FIRMWARE_LOCK', self.lock), patch.dict(os.environ, environment, clear=True), \
                patch.object(native, 'fetch', return_value=self.data) as fetch:
            native.prepare_gpu_firmware(self.directory / 'selected')
            request = fetch.call_args[0][0]
            self.assertEqual(request['url'], self.spec['repository'] + '/-/raw/' + self.spec['revision']
                             + '/qcom/a630_sqe.fw')
            self.assertEqual(request['sha256'], hashlib.sha256(self.data).hexdigest())

    def gpu_records(self):
        records = fixtures.native_component_records()
        def regular(name, data, mode=0o644):
            for parent in reversed(Path(name).parents):
                if str(parent) == '.':
                    continue
                if str(parent) not in records:
                    item = tarfile.TarInfo(str(parent))
                    item.type, item.mode = tarfile.DIRTYPE, 0o755
                    records[str(parent)] = item, None
            item = tarfile.TarInfo(name)
            item.size, item.mode = len(data), mode
            records[name] = item, data
        dso = fixtures.synthetic_core_elf(needed=('libc.so',), interpreter=None, entry=0)
        for library in sorted(native.NATIVE_GPU_LIBRARIES):
            regular('usr/lib/' + library, dso, 0o755)
        regular('usr/bin/orca-compositor', fixtures.synthetic_core_elf(
            needed=('libc.so', *sorted(native.NATIVE_GPU_LIBRARIES))), 0o755)
        regular('usr/lib/' + native.NATIVE_GPU_DRIVER, dso + b'\0' * (5 * 1024 * 1024), 0o755)
        for name in native.NATIVE_GPU_PROGRAMS:
            regular(name, fixtures.synthetic_core_elf(), 0o755)
        regular('usr/lib/firmware/qcom/a630_sqe.fw', self.data)
        for name in self.spec['notices']:
            regular('usr/share/licenses/orca-firmware/' + name, (ROOT / 'LICENSES' / name).read_bytes())
        return records

    def test_gallium_library_dependencies_firmware_and_notices_are_verified(self):
        records = self.gpu_records()
        archive = self.directory / 'rootfs.tar'
        with patch.object(native, 'GPU_FIRMWARE_LOCK', self.lock):
            fixtures.write_native_rootfs(archive, records)
            native.check_rootfs(archive, native_components=True, native_gpu=True)
            for removed in ('usr/lib/' + native.NATIVE_GPU_DRIVER, 'usr/lib/libgbm.so.1',
                            'usr/lib/firmware/qcom/a630_sqe.fw',
                            'usr/share/licenses/orca-firmware/qcom-firmware-license.txt'):
                with self.subTest(removed=removed):
                    fixtures.write_native_rootfs(archive, {k: v for k, v in records.items() if k != removed})
                    with self.assertRaises(ValueError):
                        native.check_rootfs(archive, native_components=True, native_gpu=True)
            changed = copy.deepcopy(records)
            item, _ = changed['usr/lib/' + native.NATIVE_GPU_DRIVER]
            foreign = fixtures.synthetic_core_elf(machine=62, interpreter=None, entry=0)
            item.size = len(foreign)
            changed['usr/lib/' + native.NATIVE_GPU_DRIVER] = item, foreign
            fixtures.write_native_rootfs(archive, changed)
            with self.assertRaisesRegex(ValueError, 'AArch64'):
                native.check_rootfs(archive, native_components=True, native_gpu=True)

    def test_gpu_profile_rejects_cpu_only_compositor_and_missing_tools(self):
        records = self.gpu_records()
        archive = self.directory / 'rootfs.tar'
        with patch.object(native, 'GPU_FIRMWARE_LOCK', self.lock):
            for name in native.NATIVE_GPU_PROGRAMS:
                with self.subTest(missing=name):
                    fixtures.write_native_rootfs(archive, {k: v for k, v in records.items() if k != name})
                    with self.assertRaisesRegex(ValueError, 'incomplete native rootfs'):
                        native.check_rootfs(archive, native_components=True, native_gpu=True)
            cpu = fixtures.synthetic_core_elf()
            item = copy.copy(records['usr/bin/orca-compositor'][0])
            item.size = len(cpu)
            records['usr/bin/orca-compositor'] = item, cpu
            fixtures.write_native_rootfs(archive, records)
            with self.assertRaisesRegex(ValueError, 'missing GPU dependencies'):
                native.check_rootfs(archive, native_components=True, native_gpu=True)
