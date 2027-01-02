"""Read-only native Topaz bootstrap fixtures. They do not authorize device execution."""
import hashlib
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'system/native/topaz-session.c'
INIT = SOURCE.with_name('topaz-init.sh')
SERVICE = SOURCE.with_name('topaz-service')


class NativeTopazSessionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.compiled = tempfile.TemporaryDirectory(prefix='orca-topaz-session-build-')
        cls.helper = Path(cls.compiled.name) / 'topaz-session'
        subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-pedantic', '-O2', SOURCE,
                        '-o', cls.helper], check=True, capture_output=True, timeout=30)

    @classmethod
    def tearDownClass(cls):
        cls.compiled.cleanup()

    def write(self, name, content):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content.encode() if isinstance(content, str) else content)
        return path

    def cells(self, name, *values):
        return self.write(name, struct.pack('>' + 'I' * len(values), *values))

    def link(self, name, target):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.symlink_to(self.root / target)
        return path

    def driver(self, device, driver):
        (self.root / driver).mkdir(parents=True, exist_ok=True)
        self.link(device + '/driver', driver)

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-topaz-session-fixture-')
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.dt = 'sys/firmware/devicetree/base'
        self.cells(self.dt + '/qcom,board-id', 0x30022, 0)
        self.cells(self.dt + '/qcom,msm-id', 518, 0x10000)
        self.write(self.dt + '/compatible', b'qcom,khaje\0')
        self.nfc = self.dt + '/soc/qup@4ac0000/i2c@4a90000/nfc@8'
        self.write(self.nfc + '/compatible', b'st,st21nfc\0')
        self.cells(self.nfc + '/reg', 8)
        self.write('etc/orca-profile', 'topaz-native\n')
        self.write('etc/passwd', 'root:x:0:0::/root:/bin/sh\ndaemon:x:1:1::/:/bin/false\n'
                                'orca:x:1000:1000::/home/orca:/bin/false\n')
        self.write('etc/group', 'root:x:0:\ndaemon:x:1:\norca:x:1000:\n')
        self.write('proc/cmdline', 'root=PARTLABEL=userdata ro orca.native_topaz_lab=1\n')
        self.root_number = '259:0'
        self.write('proc/self/mountinfo', '24 1 259:0 / / ro,relatime - ext4 /dev/root ro\n')
        self.ufs = 'sys/devices/platform/soc/4804000.ufshc'
        self.block = self.ufs + '/host0/target0:0:0/0:0:0:0/block/sda/sda21'
        self.write(self.block + '/partition', '21\n')
        self.write(self.block + '/dev', self.root_number + '\n')
        self.write(self.block + '/uevent', 'DEVTYPE=partition\nDEVNAME=sda21\nPARTN=21\nPARTNAME=userdata\n')
        self.driver(self.ufs, 'sys/bus/platform/drivers/ufshcd-qcom')
        self.link('sys/dev/block/' + self.root_number, self.block)
        for name, value in (('name', 'simpledrmdrmfb'), ('virtual_size', '1080,2400'),
                             ('bits_per_pixel', '32'), ('dev', '29:0')):
            self.write('sys/class/graphics/fb0/' + name, value + '\n')
        fb = 'sys/devices/platform/simple-framebuffer.0.auto'
        self.write('proc/iomem', '5c000000-5cefffff : simpledrm\n')
        self.driver(fb, 'sys/bus/platform/drivers/simple-framebuffer')
        self.link('sys/class/graphics/fb0/device', fb)
        touch_node = self.dt + '/soc/qup@4ac0000/i2c@4a88000/touchscreen@38'
        self.write(touch_node + '/compatible', b'xiaomi,topaz-fts\0')
        self.cells(touch_node + '/reg', 0x38)
        touch = 'sys/devices/platform/soc/4ac0000.geni/4a88000.i2c/i2c-2/2-0038'
        self.input_device(5, 'Topaz FTS', touch, touch_node, 'sys/bus/i2c/drivers/topaz-fts')
        self.pon = self.dt + '/soc/spmi@1c40000/pm6125@0/qcom,power-on@800'
        self.cells(self.pon + '/reg', 0x800)
        self.power_node = self.pon + '/qcom,pon_1'
        self.write(self.power_node + '/compatible', b'qcom,pm8941-pwrkey\0')
        self.cells(self.power_node + '/linux,code', 116)
        self.power = 'sys/devices/platform/soc/1c40000.spmi/spmi-0/0-00/pon/pm8941-pwrkey'
        self.input_device(1, 'pm8941_pwrkey', self.power, self.power_node,
                          'sys/bus/platform/drivers/pm8941-pwrkey')

    def input_device(self, event, name, device, node, driver):
        input_directory = device + f'/input/input{event}'
        self.write(input_directory + '/name', name + '\n')
        self.driver(device, driver)
        self.link(device + '/of_node', node)
        self.write(f'sys/class/input/event{event}/dev', f'13:{event + 64}\n')
        self.link(f'sys/class/input/event{event}/device', input_directory)

    def inspect(self, action='--check-session', expected=0):
        result = subprocess.run([self.helper, action, '--fixture', self.root], capture_output=True,
                                text=True, timeout=3)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def fingerprint(self):
        return [(str(path.relative_to(self.root)), path.lstat().st_mode,
                 os.readlink(path) if path.is_symlink() else
                 hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else '')
                for path in sorted(self.root.rglob('*'))]

    def set_root_device_number(self, number):
        mountinfo = self.root / 'proc/self/mountinfo'
        mountinfo.write_text(mountinfo.read_text().replace(self.root_number, number))
        self.write(self.block + '/dev', number + '\n')
        (self.root / ('sys/dev/block/' + self.root_number)).unlink()
        self.link('sys/dev/block/' + number, self.block)
        self.root_number = number

    def test_valid_fixture_is_read_only_and_uses_platform_framebuffer_without_of_node(self):
        before = self.fingerprint()
        self.assertIn('ORCA_TOPAZ_FIXTURE_ROOT_CHECKED', self.inspect('--check-root').stdout)
        self.assertIn('ORCA_TOPAZ_FIXTURE_SESSION_CHECKED framebuffer=fb0 inputs=2', self.inspect().stdout)
        self.assertEqual(before, self.fingerprint())

    def test_accounts_support_empty_fields_and_reject_aliases_or_login_shells(self):
        path = self.root / 'etc/passwd'
        original = path.read_text()
        self.inspect()
        for text in (original + 'alias:x:1000:1000::/home/alias:/bin/false\n',
                     original.replace('orca:x:1000:1000', 'orca:x:1001:1000'),
                     original.replace('orca:x:1000:1000', 'orca:x:1000:1001'),
                     original.replace('/home/orca:/bin/false', '/home/orca:/bin/sh')):
            path.write_text(text)
            self.inspect(expected=1)
        path.write_text(original)
        with (self.root / 'etc/group').open('a') as stream:
            stream.write('alias:x:1000:\n')
        self.inspect(expected=1)

    def test_opt_in_is_exact_and_conflicting_vm_flag_is_rejected(self):
        for text, status in (('root=PARTLABEL=userdata ro', 3), ('orca.native_topaz_lab=1', 0),
                              ('prefix-orca.native_topaz_lab=1', 3), ('orca.native_topaz_lab=10', 1),
                              ('orca.native_topaz_lab=1 orca.native_topaz_lab=1', 1),
                              ('orca.native_topaz_lab=1 orca.native_ui_lab=1', 1)):
            self.write('proc/cmdline', text + '\n')
            self.inspect('--requested', status)

    def test_initial_root_must_be_read_only_ext4_partition(self):
        original = (self.root / 'proc/self/mountinfo').read_text()
        for text in (original.replace('ro,relatime', 'rw,relatime'), original.replace(' - ext4 ', ' - f2fs '),
                     original.replace(' / / ', ' /subdirectory / '), original + original,
                     original.replace('259:0', '259:1')):
            self.write('proc/self/mountinfo', text)
            self.inspect('--check-root', 1)

    def test_userdata_and_ufs_binding_must_match(self):
        original = (self.root / self.block / 'uevent').read_text()
        for text in (original.replace('userdata', 'system_a'), original.replace('PARTN=21', 'PARTN=20'),
                     original.replace('DEVTYPE=partition', 'DEVTYPE=disk')):
            self.write(self.block + '/uevent', text)
            self.inspect('--check-root', 1)
        self.write(self.block + '/uevent', original)
        (self.root / self.ufs / 'driver').unlink()
        self.inspect('--check-root', 1)

    def test_extended_ufs_partition_device_numbers_are_accepted(self):
        # SCSI partitions beyond the disk's minor range use dynamic dev_t values.
        self.set_root_device_number('259:17')
        before = self.fingerprint()
        self.inspect('--check-root')
        self.inspect()
        self.assertEqual(before, self.fingerprint())

    def test_extended_root_still_requires_matching_partition_and_ufs_supplier(self):
        self.inspect('--check-root')
        for attribute, changed in (('dev', '259:1\n'), ('partition', '20\n'),
                                   ('uevent', 'DEVTYPE=partition\nPARTNAME=system_a\nPARTN=21\n')):
            path = self.root / self.block / attribute
            original = path.read_bytes()
            path.write_text(changed)
            self.inspect('--check-root', 1)
            path.write_bytes(original)
        (self.root / self.ufs / 'driver').unlink()
        self.inspect('--check-root', 1)

    def test_legacy_scsi_partition_device_number_is_still_accepted(self):
        block = self.block.rsplit('/', 1)[0] + '/sda5'
        (self.root / self.block).rename(self.root / block)
        self.block = block
        self.write(self.block + '/partition', '5\n')
        self.write(self.block + '/uevent',
                   'DEVTYPE=partition\nDEVNAME=sda5\nPARTN=5\nPARTNAME=userdata\n')
        self.set_root_device_number('8:5')
        self.inspect('--check-root')
        self.inspect()

    def test_root_rejection_identifies_the_failed_check_without_paths_or_content(self):
        for name, changed, reason in (
                ('etc/orca-profile', 'private-profile\n', 'profile'),
                (self.dt + '/compatible', b'private-board\0', 'board'),
                ('proc/self/mountinfo', 'private-mount-info\n', 'root-mountinfo'),
                (self.block + '/uevent', 'private-partition\n', 'root-partition')):
            path = self.root / name
            original = path.read_bytes()
            self.write(name, changed)
            result = self.inspect('--check-root', 1)
            self.assertEqual(result.stderr, 'ORCA_NATIVE_TOPAZ_REJECT reason=' + reason + '\n')
            path.write_bytes(original)

    def test_board_and_nfc_wiring_must_match(self):
        for name, bad, original in (('qcom,board-id', (0x20022, 0), (0x30022, 0)),
                                     ('qcom,msm-id', (586, 0x10000), (518, 0x10000)),
                                     ('qcom,msm-id', (518, 0x20000), (518, 0x10000))):
            self.cells(self.dt + '/' + name, *bad)
            self.inspect('--check-root', 1)
            self.cells(self.dt + '/' + name, *original)
        self.cells(self.nfc + '/reg', 9)
        self.inspect('--check-root', 1)

    def test_full_downstream_soc_inventory_does_not_reject_valid_board(self):
        # The locked Khaje reference already has 266 direct /soc nodes.
        # Sysfs also contains its properties. Scan to the end to detect duplicates.
        for index in range(300):
            (self.root / self.dt / 'soc' / f'peripheral@{index:x}').mkdir()
        self.inspect('--check-root')
        self.inspect()

    def test_board_scan_stays_bounded_and_rejects_duplicate_nfc(self):
        other = self.dt + '/soc/other-wrapper/i2c@4a90000/nfc@8'
        self.write(other + '/compatible', b'st,st21nfc\0')
        self.cells(other + '/reg', 8)
        self.inspect('--check-root', 1)
        (self.root / other / 'compatible').unlink()
        for index in range(1025):
            (self.root / self.dt / 'soc' / f'peripheral@{index:x}').mkdir()
        self.inspect('--check-root', 1)

    def test_display_geometry_resource_and_supplier_must_match(self):
        self.write('proc/iomem', '5c000000-5cefffff : simple-framebuffer.0.auto\n'
                                '  5c000000-5cefffff : simpledrm\n')
        self.inspect()
        for name, changed in (('name', 'otherdrmfb'), ('virtual_size', '1080,2401'),
                               ('bits_per_pixel', '16'), ('dev', '29:1')):
            path = self.root / 'sys/class/graphics/fb0' / name
            original = path.read_bytes()
            path.write_text(changed + '\n')
            self.inspect(expected=1)
            path.write_bytes(original)
        for resource in ('5c000000-5d000000 : simpledrm\n',
                         '5c000000-5cefffff : private-memory-owner\n',
                         '00000000-00000000 : simpledrm\n',
                         '5c000000-5cefffff : simpledrm\n' * 2):
            self.write('proc/iomem', resource)
            self.inspect(expected=1)

    def gpu_fixture(self, card=3, render=140):
        display = 'sys/devices/platform/simple-framebuffer.0.auto'
        gpu = 'sys/devices/platform/soc/5900000.qcom,kgsl-3d0'
        node = self.dt + '/soc/qcom,kgsl-3d0@5900000'
        self.write(node + '/compatible', b'qcom,adreno-610.1\0qcom,adreno\0')
        self.driver(gpu, 'sys/bus/platform/drivers/adreno')
        self.link(gpu + '/of_node', node)
        for name, device, number in ((f'card{card}', display, card), (f'renderD{render}', gpu, render)):
            self.write(f'sys/class/drm/{name}/dev', f'226:{number}\n')
            self.link(f'sys/class/drm/{name}/device', device)
        return gpu, node

    def test_gpu_selection_is_optional_and_matches_suppliers_not_node_order(self):
        self.assertIn('gpu_nodes=unavailable', self.inspect().stdout)
        self.gpu_fixture()
        before = self.fingerprint()
        self.assertIn('gpu_nodes=available', self.inspect().stdout)
        self.assertEqual(before, self.fingerprint())

    def test_gpu_selection_rejects_wrong_device_identity_without_blocking_cpu(self):
        gpu, node = self.gpu_fixture()
        self.write(node + '/compatible', b'qcom,adreno-660.0\0')
        self.assertIn('gpu_nodes=unavailable', self.inspect().stdout)
        self.write(node + '/compatible', b'qcom,adreno-610.1\0')
        self.write('sys/class/drm/renderD140/dev', '226:141\n')
        self.assertIn('gpu_nodes=unavailable', self.inspect().stdout)
        self.write('sys/class/drm/renderD140/dev', '226:140\n')
        (self.root / gpu / 'driver').unlink()
        self.assertIn('gpu_nodes=unavailable', self.inspect().stdout)

    def test_gpu_selection_rejects_duplicate_or_escaping_nodes_without_blocking_cpu(self):
        gpu, _ = self.gpu_fixture()
        self.write('sys/class/drm/renderD141/dev', '226:141\n')
        self.link('sys/class/drm/renderD141/device', gpu)
        self.assertIn('gpu_nodes=unavailable', self.inspect().stdout)
        (self.root / 'sys/class/drm/renderD141/device').unlink()
        (self.root / 'sys/class/drm/renderD141/dev').unlink()
        (self.root / 'sys/class/drm/renderD141').rmdir()
        (self.root / 'sys/class/drm/renderD140/device').unlink()
        self.link('sys/class/drm/renderD140/device', 'outside')
        (self.root / 'outside').mkdir()
        self.assertIn('gpu_nodes=unavailable', self.inspect().stdout)

    def test_missing_duplicate_and_wrong_input_must_be_rejected(self):
        event = self.root / 'sys/class/input/event1/device'
        target = os.readlink(event)
        event.unlink()
        self.inspect(expected=1)
        event.symlink_to(target)
        self.cells(self.power_node + '/linux,code', 30)
        self.inspect(expected=1)
        self.cells(self.power_node + '/linux,code', 116)
        self.write('sys/class/input/event6/dev', '13:70\n')
        self.link('sys/class/input/event6/device',
                  'sys/devices/platform/soc/4ac0000.geni/4a88000.i2c/i2c-2/2-0038/input/input5')
        self.inspect(expected=1)

    def test_attribute_symlink_nul_and_fifo_cannot_be_read_as_sysfs_records(self):
        path = self.root / 'sys/class/graphics/fb0/name'
        original = path.read_bytes()
        outside = self.write('outside', original)
        path.unlink()
        path.symlink_to(outside)
        self.inspect(expected=1)
        path.unlink()
        path.write_bytes(b'simpledrmdrmfb\0hidden\n')
        self.inspect(expected=1)
        path.unlink()
        os.mkfifo(path)
        self.inspect(expected=1)

    def test_fixture_cannot_start_or_change_permissions_and_host_run_rejects_context(self):
        before = self.fingerprint()
        result = subprocess.run([self.helper, '--run', '--fixture', self.root], capture_output=True, timeout=3)
        self.assertEqual(result.returncode, 2)
        self.assertEqual(before, self.fingerprint())
        result = subprocess.run([self.helper, '--run'], capture_output=True, text=True, timeout=3)
        self.assertEqual(result.returncode, 1)
        self.assertIn('reason=execution-context', result.stderr)

    def boot_fixture(self, root_ok=1, mount_ok=1):
        definitions = INIT.read_text().split('trap topaz_init_failed EXIT\n', 1)[0]
        script = definitions + '\n' + r'''
topaz_pid_one() { return 0; }
topaz_mountpoint() { return 1; }
topaz_mount() {
 printf 'MOUNT %s\n' "$*"
 case "$*" in '-o remount,rw,nosuid,nodev /') [ "$MOUNT_OK" = 1 ] || return 1 ;; esac
}
topaz_check_root() { printf 'CHECK_ROOT\n'; [ "$ROOT_OK" = 1 ] || return 1; "$HELPER" --check-root --fixture "$FIXTURE"; }
topaz_log() { printf 'LOG %s\n' "$1"; }
topaz_exec_init() { printf 'EXEC_INIT\n'; }
topaz_boot
'''
        return subprocess.run(['sh', '-c', script], capture_output=True, text=True, timeout=3,
                              env={**os.environ, 'ROOT_OK': str(root_ok), 'MOUNT_OK': str(mount_ok),
                                   'HELPER': str(self.helper), 'FIXTURE': str(self.root)})

    def test_boot_checks_identity_before_remount_and_init(self):
        result = self.boot_fixture()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertLess(result.stdout.index('CHECK_ROOT'), result.stdout.index('MOUNT -o remount,rw'))
        self.assertLess(result.stdout.index('MOUNT -o remount,rw'), result.stdout.index('EXEC_INIT'))
        result = self.boot_fixture(root_ok=0)
        self.assertEqual(result.returncode, 1)
        self.assertNotIn('remount,rw', result.stdout)
        self.assertNotIn('EXEC_INIT', result.stdout)
        result = self.boot_fixture(mount_ok=0)
        self.assertEqual(result.returncode, 1)
        self.assertNotIn('EXEC_INIT', result.stdout)

    def test_init_preserves_fixed_root_rejection_reason_and_filters_other_output(self):
        definitions = INIT.read_text().split('trap topaz_init_failed EXIT\n', 1)[0]
        script = definitions + '\n' + r'''
topaz_root_check_command() { printf '%s\n' "$REPORT"; return "$CHECK_STATUS"; }
topaz_log() { printf 'LOG %s\n' "$1"; }
if topaz_check_root; then printf 'ACCEPT\n'; else printf 'REJECT %s\n' "$topaz_init_reason"; fi
'''
        for report, status, expected in (
                ('ORCA_NATIVE_TOPAZ_ROOT_CHECKED', 0, 'ACCEPT'),
                ('ORCA_NATIVE_TOPAZ_REJECT reason=root-device', 1, 'REJECT root-device'),
                ('ORCA_NATIVE_TOPAZ_REJECT reason=root-ufs-driver', 1, 'REJECT root-ufs-driver'),
                ('ORCA_NATIVE_TOPAZ_REJECT reason=private-value', 1, 'REJECT root-helper'),
                ('ORCA_NATIVE_TOPAZ_REJECT reason=board\nprivate-data', 1, 'REJECT root-helper'),
                ('private-loader-error', 127, 'REJECT root-helper'),
                ('private-success-output', 0, 'REJECT root-helper')):
            with self.subTest(status=status, expected=expected):
                result = subprocess.run(['sh', '-eu', '-c', script], capture_output=True, text=True,
                                        timeout=3, env={**os.environ, 'REPORT': report,
                                                        'CHECK_STATUS': str(status)})
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn(expected + '\n', result.stdout)
                self.assertNotIn('private', result.stdout)

    def test_failed_boot_keeps_root_read_only_and_starts_ram_diagnostics(self):
        definitions = INIT.read_text().split('trap topaz_init_failed EXIT\n', 1)[0]
        script = definitions + '\n' + r'''
topaz_pid_one() { return 0; }
topaz_mountpoint() { [ "$1" != /run ]; }
topaz_mount() { printf 'MOUNT %s\n' "$*"; }
topaz_check_root() { return 1; }
topaz_log() { printf 'LOG %s\n' "$1"; }
topaz_exec_init() { printf 'EXEC_INIT\n'; }
topaz_launch_failure_debug() { printf 'DEBUG %s\n' "$topaz_init_stage"; }
topaz_failure_pause() { exit 0; }
trap topaz_init_failed EXIT
topaz_boot
'''
        result = subprocess.run(['sh', '-eu', '-c', script], capture_output=True, text=True, timeout=3)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('ORCA_NATIVE_TOPAZ_INIT_FAILED stage=identity', result.stdout)
        self.assertIn('MOUNT -t tmpfs -o mode=0755,nosuid,nodev,noexec,size=16m tmpfs /run', result.stdout)
        self.assertIn('DEBUG identity', result.stdout)
        self.assertNotIn('remount,rw', result.stdout)
        self.assertNotIn('EXEC_INIT', result.stdout)

    def test_failure_diagnostics_never_mounts_anything_outside_pid_one(self):
        definitions = INIT.read_text().split('trap topaz_init_failed EXIT\n', 1)[0]
        script = definitions + '\n' + r'''
topaz_pid_one() { return 1; }
topaz_mount() { printf 'MOUNT\n'; }
topaz_launch_failure_debug() { printf 'DEBUG\n'; }
topaz_start_failure_debug
'''
        result = subprocess.run(['sh', '-eu', '-c', script], capture_output=True, text=True, timeout=3)
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertEqual(result.stdout, '')

    def test_shell_syntax_and_disabled_service_under_errexit(self):
        subprocess.run(['sh', '-n', INIT, SERVICE, SOURCE.with_name('topaz-debug.sh')],
                       check=True, capture_output=True, timeout=3)
        script = '. ' + shlex.quote(str(SERVICE)) + '\n' + r'''
topaz_requested() { return 3; }
einfo() { printf '%s\n' "$*"; }
eerror() { return 1; }
start
'''
        result = subprocess.run(['sh', '-eu', '-c', script], capture_output=True, text=True, timeout=3)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('disabled', result.stdout)

    def test_service_records_preflight_failures_before_launching_a_daemon(self):
        log = self.root / 'session.log'
        definitions = SERVICE.read_text().replace('/run/orca-native-ui.log', str(log))
        program = definitions + r'''
topaz_requested() { return 0; }
topaz_session_check() { printf 'ORCA_NATIVE_TOPAZ_REJECT reason=display\n'; return "$CHECK_STATUS"; }
topaz_session_start() { printf 'DAEMON_START\n'; }
ebegin() { :; }
eerror() { :; }
eend() { return "$1"; }
start
'''
        for status in (0, 1):
            with self.subTest(status=status):
                result = subprocess.run(['sh', '-eu', '-c', program], capture_output=True, text=True,
                                        env={**os.environ, 'CHECK_STATUS': str(status)}, timeout=3)
                self.assertEqual(result.returncode, status, result.stderr)
                self.assertEqual('DAEMON_START' in result.stdout, status == 0)
                self.assertIn('reason=display', log.read_text())
                self.assertEqual('SERVICE_FAILED stage=preflight' in log.read_text(), status != 0)

    def test_stop_does_not_pass_start_only_daemon_redirection_flags(self):
        stop = SERVICE.read_text().split('stop() {', 1)[1]
        self.assertNotIn('--stdout', stop)
        self.assertNotIn('--stderr', stop)

    def test_failure_debug_mode_only_accepts_fixed_init_stages(self):
        prefix = SOURCE.with_name('topaz-debug.sh').read_text().split('\n[ "$(id -u)"', 1)[0]
        program = prefix + '\nprintf "stage=%s\n" "$boot_failure"\n'
        for arguments, expected in (([], 0), (['--boot-failed', 'identity'], 0),
                                     (['--boot-failed', 'root'], 0), (['--boot-failed'], 2),
                                     (['--boot-failed', 'private-value'], 2),
                                     (['--other', 'identity'], 2)):
            with self.subTest(arguments=arguments):
                result = subprocess.run(['sh', '-c', program, 'fixture', *arguments],
                                        capture_output=True, text=True, timeout=3)
                self.assertEqual(result.returncode, expected, result.stderr)
                if expected == 0:
                    self.assertEqual(result.stdout, 'stage=' + (arguments[-1] if arguments else '') + '\n')
