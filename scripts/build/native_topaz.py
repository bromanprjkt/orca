"""Assemble and inspect a native Topaz ext4 and boot-v4 lab bundle without mounting it."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import tarfile
import tempfile

import native_base
import native_boot
import native_topaz_kernel
import topaz_kernel
from source_tools import require
from toolchain import ROOT, digest_files

IMAGE_BYTES = 256 * 1024 * 1024
LABEL = 'ORCA_NATIVE'
EPOCH = json.loads(native_base.LOCK.read_text())['source_date_epoch']
SOURCES = {Path(__file__).resolve(), ROOT / '.github/workflows/native-platform.yml',
           ROOT / 'scripts/build/native_base.py', ROOT / 'scripts/build/native_boot.py',
           ROOT / 'scripts/build/native_topaz_kernel.py', ROOT / 'scripts/build/topaz_kernel.py',
           ROOT / 'system/native/topaz-init.sh', ROOT / 'system/native/topaz-session.c',
           ROOT / 'system/native/topaz-service', ROOT / 'system/native/topaz-debug-service',
           ROOT / 'system/native/topaz-debug.sh', ROOT / 'system/native/usb-log.sh',
           ROOT / 'system/native/gpu-firmware.sh', ROOT / 'system/native/gpu-firmware-service',
           ROOT / 'system/native/radio-firmware.sh', ROOT / 'system/native/radio-service'}
PATH_PATTERN = re.compile(r'[a-zA-Z0-9_./:+@\[\]-]+')


def safe_name(name):
    normalized = native_boot.archive_name(name)
    require(normalized == '.' or PATH_PATTERN.fullmatch(normalized), 'unsupported filesystem path')
    return normalized


def unpack_base(archive_path, destination):
    """Write directories/files first and symlinks last, never traverse an archive link."""
    require(not destination.exists(), 'use a new rootfs tree')
    inventory = native_boot.tar_inventory(archive_path)
    require(all(safe_name(name) == name for name in inventory), 'noncanonical filesystem name')
    require(all(stat.S_IFMT(item['mode']) in (stat.S_IFREG, stat.S_IFDIR, stat.S_IFLNK)
                for item in inventory.values()), 'unexpected special node in native base')
    for name in inventory:
        for parent in PurePosixPath(name).parents:
            parent = str(parent)
            require(parent == '.' or parent in inventory and stat.S_ISDIR(inventory[parent]['mode']),
                    'archive path crosses a link or missing parent')
    destination.mkdir(mode=0o700)
    with tarfile.open(archive_path, 'r:') as archive:
        members = {str(PurePosixPath(member.name)): member for member in archive}
        require(set(members) == set(inventory), 'different normalized tar member set')
        for name in sorted(inventory, key=lambda item: (len(PurePosixPath(item).parts), item)):
            record = inventory[name]
            if name == '.':
                continue
            path = destination / name
            if stat.S_ISDIR(record['mode']):
                path.mkdir(mode=0o700)
            elif stat.S_ISREG(record['mode']):
                # A validated hardlink may be materialized as a regular file.
                with archive.extractfile(members[name]) as source, path.open('xb') as output:
                    shutil.copyfileobj(source, output)
                require(native_base.digest(path) == record['sha256'], 'rootfs extraction mismatch')
                path.chmod(record['mode'] & 0o777)
        for name, record in inventory.items():
            if stat.S_ISLNK(record['mode']):
                (destination / name).symlink_to(record['link'])
        for name, record in inventory.items():
            if name != '.' and stat.S_ISDIR(record['mode']):
                (destination / name).chmod(record['mode'] & 0o7777)
    return inventory


def write_record(tree, records, name, content, mode=0o644, uid=0, gid=0):
    safe_name(name)
    for parent in reversed(PurePosixPath(name).parents):
        parent = str(parent)
        if parent == '.':
            continue
        if parent not in records:
            (tree / parent).mkdir(mode=0o755)
            records[parent] = native_boot.filesystem_record(stat.S_IFDIR | 0o755)
        require(stat.S_ISDIR(records[parent]['mode']), 'overlay parent is not a directory')
    require(name not in records or stat.S_ISREG(records[name]['mode']), 'overlay destination is not regular')
    path = tree / name
    with path.open('wb') as output:
        output.write(content)
    path.chmod(mode)
    records[name] = native_boot.filesystem_record(stat.S_IFREG | mode, uid, gid,
                                                  data_sha256=hashlib.sha256(content).hexdigest())


def overlay(tree, records):
    require('lost+found' not in records, 'unexpected recovery directory in source base')
    (tree / 'lost+found').mkdir(mode=0o700)
    records['lost+found'] = native_boot.filesystem_record(stat.S_IFDIR | 0o700)
    for name, fields, entry in (
        ('etc/passwd', 7, 'orca:x:1000:1000:ORCA session:/home/orca:/bin/false'),
        ('etc/group', 4, 'orca:x:1000:'),
        ('etc/shadow', 9, 'orca:!:0:0:99999:7:::'),
    ):
        content = (tree / name).read_text()
        existing = [line.split(':') for line in content.splitlines()]
        require(all(len(item) == fields and item[0] != 'orca' for item in existing), 'conflicting ORCA account')
        if name != 'etc/shadow':
            require(all(item[2] != '1000' for item in existing), 'conflicting ORCA numeric identity')
        write_record(tree, records, name, (content.rstrip('\n') + '\n' + entry + '\n').encode(),
                     0o600 if name == 'etc/shadow' else 0o644)
    write_record(tree, records, 'etc/orca-profile', b'topaz-native\n')
    for name in ('etc/os-release', 'usr/lib/os-release'):
        if name in records:
            content = (tree / name).read_bytes().replace(b'VARIANT="Source-built console"',
                                                       b'VARIANT="Native Topaz laboratory"')
            content = content.replace(b'VARIANT_ID=native-console', b'VARIANT_ID=native-topaz')
            write_record(tree, records, name, content)
    write_record(tree, records, 'usr/sbin/orca-init',
                 (ROOT / 'system/native/topaz-init.sh').read_bytes(), 0o755)
    write_record(tree, records, 'etc/fstab',
                 b'# Root is checked by orca-init before remounting.\n/dev/root / ext4 defaults,nosuid,nodev 0 0\n')
    services = ['orca-topaz', 'orca-native-debug']
    if 'etc/init.d/orca-gpu-firmware' in records:
        services.append('orca-gpu-firmware')
    if 'etc/init.d/orca-radio' in records:
        services.append('orca-radio')
    for service in services:
        name = 'etc/runlevels/default/' + service
        require(name not in records, 'native Topaz service already enabled')
        (tree / name).symlink_to('../../init.d/' + service)
        records[name] = native_boot.filesystem_record(stat.S_IFLNK | 0o777, link='../../init.d/' + service)
    if 'home' not in records:
        (tree / 'home').mkdir(mode=0o755)
        records['home'] = native_boot.filesystem_record(stat.S_IFDIR | 0o755)
    require(stat.S_ISDIR(records['home']['mode']) and 'home/orca' not in records, 'unsafe ORCA home parent')
    (tree / 'home/orca').mkdir(mode=0o700)
    records['home/orca'] = native_boot.filesystem_record(stat.S_IFDIR | 0o700, 1000, 1000)
    return records


def debugfs(image, request=None, *, commands=None, write=False):
    require(image.is_file() and not image.is_symlink() and stat.S_ISREG(image.stat().st_mode),
            'expected a regular filesystem image')
    invocation = ['debugfs', *( ['-w'] if write else [] )]
    invocation += ['-f', '-'] if commands is not None else ['-R', request]
    process = subprocess.run([*invocation, str(image)], input=commands, capture_output=True, timeout=120,
                             env={**os.environ, 'LC_ALL': 'C'})
    require(process.returncode == 0 and re.fullmatch(rb'debugfs [^\n]+\n', process.stderr),
            'ext4 inspection or update failed')
    return process.stdout


def make_filesystem(tree, records, image, size=IMAGE_BYTES):
    require(not image.exists() and not image.is_symlink() and size >= 16 * 1024 * 1024
            and size % 4096 == 0, 'invalid new ext4 image')
    with image.open('xb') as output:
        output.truncate(size)
    subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext4', '-b', '4096', '-m', '1', '-L', LABEL,
                    '-E', 'root_owner=0:0,lazy_itable_init=0,lazy_journal_init=0', '-d', str(tree), str(image)],
                   env={**os.environ, 'LC_ALL': 'C', 'E2FSPROGS_FAKE_TIME': str(EPOCH)},
                   capture_output=True, check=True, timeout=120)
    commands = []
    for name, item in sorted(records.items()):
        path = '/' if name == '.' else '/' + safe_name(name)
        for key, value in (('uid', item['uid']), ('gid', item['gid']), ('mode', item['mode']),
                           ('mtime', EPOCH), ('atime', EPOCH), ('ctime', EPOCH)):
            encoded = ('0' + format(value, 'o')) if key == 'mode' else str(value)
            commands.append(f'sif {path} {key} {encoded}\n')
    debugfs(image, commands=''.join(commands).encode(), write=True)
    check_filesystem(image, records, size)


def check_filesystem(image, records, size=IMAGE_BYTES):
    require(image.is_file() and not image.is_symlink() and image.stat().st_size == size, 'wrong native ext4 size')
    with image.open('rb') as stream:
        stream.seek(1024)
        superblock = stream.read(1024)
    require(superblock[56:58] == b'\x53\xef' and int.from_bytes(superblock[24:28], 'little') == 2
            and int.from_bytes(superblock[4:8], 'little') * 4096 == size
            and superblock[120:136].rstrip(b'\0') == LABEL.encode(), 'wrong native ext4 superblock')
    process = subprocess.run(['e2fsck', '-f', '-n', str(image)], capture_output=True, timeout=120,
                             env={**os.environ, 'LC_ALL': 'C'})
    require(process.returncode == 0, 'native ext4 consistency failed')
    directories = sorted(name for name, item in records.items() if stat.S_ISDIR(item['mode']))
    commands = ''.join('ls -p ' + ('/' if name == '.' else '/' + safe_name(name)) + '\n' for name in directories)
    listed = debugfs(image, commands=commands.encode()).decode('utf-8', errors='strict')
    listings = re.split(r'^debugfs:\s+ls -p [^\n]+\n', listed, flags=re.M)[1:]
    require(len(listings) == len(directories), 'missing ext4 directory inspection')
    actual = set()
    for directory, listing in zip(directories, listings):
        local = set()
        for line in listing.splitlines():
            if not line:
                continue
            entry = re.fullmatch(r'/([0-9]+)/([0-7]+)/([0-9]+)/([0-9]+)/([^/]*)/([^/]*)/', line)
            require(entry is not None, 'invalid ext4 directory listing')
            if int(entry[1]) == 0:
                require(int(entry[2], 8) == int(entry[3]) == int(entry[4]) == 0
                        and entry[5] == '' and entry[6] == '0', 'invalid empty ext4 directory slot')
                continue
            name = entry[5]
            require(name != '', 'empty ext4 name')
            require(name not in local, 'duplicate ext4 directory entry')
            local.add(name)
            if name not in ('.', '..'):
                actual.add(name if directory == '.' else directory + '/' + name)
    require(actual == set(records) - {'.'}, 'different ext4 directory contents')
    names = sorted(records)
    commands = ''.join('stat ' + ('/' if name == '.' else '/' + safe_name(name)) + '\n' for name in names)
    output = debugfs(image, commands=commands.encode()).decode('utf-8', errors='strict')
    blocks = re.split(r'^debugfs: stat [^\n]+\n', output, flags=re.M)[1:]
    require(len(blocks) == len(names), 'missing ext4 inode inspection')
    for name, block in zip(names, blocks):
        item = records[name]
        identity = re.search(r'Inode:\s+\d+\s+Type:\s+(\S+)\s+Mode:\s+([0-7]+)', block)
        owner = re.search(r'User:\s+(\d+)\s+Group:\s+(\d+)', block)
        kind = {stat.S_IFREG: 'regular', stat.S_IFDIR: 'directory', stat.S_IFLNK: 'symlink'}[stat.S_IFMT(item['mode'])]
        require(identity and identity[1] == kind and int(identity[2], 8) == stat.S_IMODE(item['mode'])
                and owner and (int(owner[1]), int(owner[2])) == (item['uid'], item['gid']),
                'different ext4 inode metadata at ' + name)
        if stat.S_ISREG(item['mode']):
            payload = debugfs(image, 'cat /' + safe_name(name))
            require(hashlib.sha256(payload).hexdigest() == item['sha256'], 'different ext4 file at ' + name)
        if stat.S_ISLNK(item['mode']):
            target = re.search(r'Fast link dest: "([^\n]*)"', block)
            if target:
                require(target[1] == item['link'], 'different ext4 link at ' + name)
            else:
                payload = debugfs(image, 'cat /' + safe_name(name))
                require(payload == item['link'].encode(), 'different ext4 long link at ' + name)


def inputs(base, kernel_folder):
    rootfs = native_base.verify(base)
    kernel = native_topaz_kernel.verify(kernel_folder)
    require(rootfs['verification'] == 'COMPILED' and rootfs['native_components']
            and rootfs['revision'] == kernel['revision'], 'different native base and kernel revisions')
    return {'base_manifest_sha256': native_base.digest(base / 'manifest.json'),
            'kernel_manifest_sha256': native_base.digest(kernel_folder / 'manifest.json'),
            'base_rootfs_sha256': native_base.digest(base / 'rootfs.tar'),
            'revision': kernel['revision'], 'kernel_build_id': kernel['build_id'],
            'base_build_id': rootfs['build_id']}


def verify(base, kernel_folder, output):
    origin = inputs(base, kernel_folder)
    require({path.name for path in output.iterdir()} ==
            {'userdata.ext4', 'boot.img', 'filesystem.json', 'manifest.json', 'SHA256SUMS'}, 'different native Topaz bundle')
    require(all(path.is_file() and not path.is_symlink() and 0 < path.stat().st_size <= IMAGE_BYTES
                for path in output.iterdir()), 'unsafe native Topaz artifact')
    sums = ''.join(f'{native_base.digest(path)}  {path.name}\n' for path in sorted(output.iterdir())
                   if path.name != 'SHA256SUMS')
    require((output / 'SHA256SUMS').read_text() == sums, 'native Topaz checksum mismatch')
    report = json.loads((output / 'manifest.json').read_text())
    require(report['project'] == 'ORCA' and report['profile'] == 'topaz-native' and report['origin'] == origin
            and report['source_sha256'] == digest_files(ROOT, SOURCES)
            and report['device'] == report['boot'] == 'NOT_TESTED' and report['signed'] is False
            and report['session_uid'] == report['session_gid'] == 1000
            and report['renderer'] == 'auto' and report['renderer_fallback'] == 'CPU'
            and report['prebuilt_distribution_packages'] is False,
            'different native Topaz profile or status')
    with tempfile.TemporaryDirectory(prefix='orca-topaz-recheck-') as temporary:
        tree = Path(temporary) / 'root'
        records = overlay(tree, unpack_base(base / 'rootfs.tar', tree))
    require(json.loads((output / 'filesystem.json').read_text()) == records, 'different native Topaz filesystem inventory')
    topaz_kernel.verify_boot(kernel_folder / 'Image', output / 'boot.img')
    check_filesystem(output / 'userdata.ext4', records)
    return report


def build(base, kernel_folder, output):
    require(os.geteuid() != 0 and not output.exists(), 'use a new output directory as a regular user')
    origin = inputs(base, kernel_folder)
    require(shutil.disk_usage(output.parent if output.parent.exists() else Path(tempfile.gettempdir())).free
            >= 768 * 1024 * 1024, 'insufficient native Topaz assembly space')
    output.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix='orca-native-topaz-') as temporary:
        tree = Path(temporary) / 'root'
        records = overlay(tree, unpack_base(base / 'rootfs.tar', tree))
        make_filesystem(tree, records, output / 'userdata.ext4')
    topaz_kernel.package(kernel_folder / 'Image', output / 'boot.img')
    (output / 'filesystem.json').write_text(json.dumps(records, sort_keys=True, indent=2) + '\n')
    report = dict(project='ORCA', profile='topaz-native', origin=origin, source_sha256=digest_files(ROOT, SOURCES),
                  session_uid=1000, session_gid=1000, renderer='auto', renderer_fallback='CPU', signed=False, boot='NOT_TESTED',
                  device='NOT_TESTED', prebuilt_distribution_packages=False, verification='INTEGRATION_TESTED',
                  limitations=['Physical boot and recovery untested', 'Adreno composition with CPU application raster and fbdev fallback',
                               'No authenticated lock or per-app isolation', 'Radio, audio, camera and compatibility not activated'])
    (output / 'manifest.json').write_text(json.dumps(report, sort_keys=True, indent=2) + '\n')
    (output / 'SHA256SUMS').write_text(''.join(f'{native_base.digest(path)}  {path.name}\n'
                                            for path in sorted(output.iterdir())))
    verify(base, kernel_folder, output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('kernel', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--verify', action='store_true')
    args = parser.parse_args()
    if not args.verify:
        build(args.base, args.kernel, args.output)
    print(verify(args.base, args.kernel, args.output)['origin']['kernel_build_id'],
          'offline native Topaz bundle verified, physical boot NOT_TESTED')
