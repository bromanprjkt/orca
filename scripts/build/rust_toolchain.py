"""Verify and install the pinned official Rust host compiler in a private prefix."""

import argparse
import hashlib
import http.client
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shutil
import subprocess
import tarfile
import tempfile
import time
import urllib.error
import urllib.request

from source_tools import require, retryable_download_error

ROOT = Path(__file__).resolve().parents[2]
LOCK = ROOT / 'build/toolchain/rust.json'
MAXIMUM_ARCHIVE = 1024 ** 3
MAXIMUM_CONTENT = 8 * 1024 ** 3


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def specification():
    spec = json.loads(LOCK.read_text())
    base = json.loads((ROOT / 'build/native/source-base.json').read_text())['buildroot']
    require(spec['schema'] == 1 and re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+', spec['version'])
            and spec['edition'] == '2021' and spec['external_crates'] is False
            and spec['host']['triple'] == 'x86_64-unknown-linux-gnu'
            and spec['target_std']['triple'] == 'aarch64-unknown-linux-musl'
            and (spec['buildroot_version'], spec['buildroot_sha256']) == (base['version'], base['sha256']),
            'different Rust bootstrap recipe')
    filenames = {
        'host': 'rust-' + spec['version'] + '-' + spec['host']['triple'] + '.tar.xz',
        'target_std': 'rust-std-' + spec['version'] + '-' + spec['target_std']['triple'] + '.tar.xz',
        'compiler_source': 'rustc-' + spec['version'] + '-src.tar.xz',
    }
    for component in filenames:
        item = spec[component]
        require(item['url'] == 'https://static.rust-lang.org/dist/' + filenames[component]
                and re.fullmatch('[0-9a-f]{64}', item['sha256']), 'invalid Rust archive pin')
    return spec


def check_buildroot(tree):
    """The locked Buildroot source independently binds target and host archives."""
    spec = specification()
    recipe = tree / 'package/rust-bin'
    require(re.search(r'^RUST_BIN_VERSION = ' + re.escape(spec['version']) + r'$',
                      (recipe / 'rust-bin.mk').read_text(), re.M), 'different Buildroot Rust version')
    hashes = (recipe / 'rust-bin.hash').read_text()
    for name in ('host', 'target_std'):
        item = spec[name]
        filename = item['url'].rsplit('/', 1)[-1]
        require(re.search(r'^sha256\s+' + item['sha256'] + r'\s+' + re.escape(filename) + r'$',
                          hashes, re.M), 'different Buildroot Rust archive')
    source = tree / 'package/rust'
    require(re.search(r'^RUST_VERSION = ' + re.escape(spec['version']) + r'$',
                      (source / 'rust.mk').read_text(), re.M), 'different Buildroot Rust source version')
    item = spec['compiler_source']
    require(re.search(r'^sha256\s+' + item['sha256'] + r'\s+' +
                      re.escape(item['url'].rsplit('/', 1)[-1]) + r'$',
                      (source / 'rust.hash').read_text(), re.M), 'different Buildroot Rust source archive')


def acquire(item, archive, offline=None):
    if offline is not None:
        require(offline.is_file() and not offline.is_symlink()
                and 0 < offline.stat().st_size <= MAXIMUM_ARCHIVE, 'unsafe offline Rust archive')
        require(digest(offline) == item['sha256'], 'Rust archive checksum mismatch')
        return offline
    temporary = archive.with_suffix('.part')
    for attempt in range(3):
        try:
            with urllib.request.urlopen(item['url'], timeout=90) as response, temporary.open('xb') as output:
                require(response.url.startswith('https://'), 'insecure Rust redirect')
                count = 0
                while data := response.read(1024 ** 2):
                    count += len(data)
                    require(count <= MAXIMUM_ARCHIVE, 'Rust download exceeds limit')
                    output.write(data)
            require(0 < temporary.stat().st_size and digest(temporary) == item['sha256'],
                    'Rust archive checksum mismatch')
            os.replace(temporary, archive)
            return archive
        except (urllib.error.URLError, ConnectionError, TimeoutError, http.client.IncompleteRead) as error:
            retry = retryable_download_error(error)
            if isinstance(error, urllib.error.HTTPError):
                error.close()
            if attempt == 2 or not retry:
                raise
            time.sleep(attempt + 1)
        finally:
            temporary.unlink(missing_ok=True)


def extract(archive, work, prefix, components=None):
    # The official bundle also contains documentation and optional tools. Keep
    # only the selected compiler components and top-level installer metadata.
    # Streaming avoids a second decompression pass and bounds member metadata.
    with tarfile.open(archive, 'r|xz') as source:
        count, total = 0, 0
        for item in source:
            count += 1
            total += item.size
            require(count <= 100000 and 0 <= item.size <= MAXIMUM_CONTENT
                    and total <= MAXIMUM_CONTENT, 'Rust extraction exceeds limit')
            name = PurePosixPath(item.name)
            require(name.parts and name.parts[0] == prefix and not name.is_absolute()
                    and '..' not in name.parts, 'different Rust archive prefix')
            if components is None or len(name.parts) == 1 or name.parts[1] in components or (
                    len(name.parts) == 2 and item.isfile()):
                source.extract(item, work, filter='data')
    return work / prefix


def inventory(prefix):
    require(prefix.is_dir() and not prefix.is_symlink(), 'missing Rust installation')
    base = prefix.resolve()
    records, total = {}, 0
    for path in sorted(prefix.rglob('*')):
        require(len(records) < 50000 and path.resolve().is_relative_to(base), 'Rust installation escapes prefix')
        name = str(path.relative_to(prefix))
        if path.is_symlink():
            records[name] = {'link': os.readlink(path)}
        elif path.is_file():
            mode = path.stat().st_mode
            total += path.stat().st_size
            require(total <= 3 * 1024 ** 3 and not mode & 0o6022, 'unsafe Rust installed file')
            records[name] = {'sha256': digest(path), 'mode': mode & 0o777}
        else:
            require(path.is_dir() and not path.stat().st_mode & 0o022, 'unsafe Rust installed entry')
    require(records, 'empty Rust installation')
    return records


def verify(output):
    spec = specification()
    require(output.is_dir() and not output.is_symlink() and output.stat().st_uid == os.getuid()
            and not output.stat().st_mode & 0o077, 'unsafe Rust toolchain directory')
    report = json.loads((output / 'manifest.json').read_text())
    require(report['recipe'] == spec and report['verification'] == 'PREBUILT_TOOLCHAIN_VERIFIED',
            'different Rust compiler provenance')
    require(report['files'] == inventory(output / 'install'), 'different Rust installed contents')
    program = output / 'install/bin/rustc'
    require(program.is_file() and not program.is_symlink() and os.access(program, os.X_OK)
            and digest(program) == report['rustc_sha256'], 'different Rust compiler executable')
    version = subprocess.check_output([program, '--version'], text=True, timeout=15).strip()
    require(version.startswith('rustc ' + spec['version'] + ' ') and version == report['version'],
            'different Rust compiler version')
    return program.absolute()


def prepare(output, offline=None):
    require(os.geteuid() != 0 and platform.system() == 'Linux' and platform.machine() == 'x86_64',
            'Rust host compiler requires a regular Linux x86_64 user')
    require(not output.exists() and not output.is_symlink(), 'use a new Rust toolchain directory')
    spec = specification()
    require(shutil.disk_usage(output.parent if output.parent.exists() else Path(tempfile.gettempdir())).free
            >= 4 * 1024 ** 3, 'insufficient Rust toolchain space')
    output = output.absolute()
    output.mkdir(parents=True, mode=0o700)
    # Match the workspace to the filesystem whose free space was inspected.
    # /tmp can be a small tmpfs even when the requested prefix has ample space.
    with tempfile.TemporaryDirectory(prefix='.orca-rust-', dir=output.parent) as temporary:
        work = Path(temporary)
        archive = acquire(spec['host'], work / 'rust.tar.xz', offline)
        components = ('rustc', 'cargo', 'rust-std-' + spec['host']['triple'])
        source = extract(archive, work, 'rust-' + spec['version'] + '-' + spec['host']['triple'], components)
        subprocess.run([source / 'install.sh', '--prefix=' + str(output / 'install'), '--disable-ldconfig',
                        '--components=rustc,cargo,rust-std-' + spec['host']['triple']],
                       check=True, timeout=180)
    program = output / 'install/bin/rustc'
    report = {'recipe': spec, 'verification': 'PREBUILT_TOOLCHAIN_VERIFIED',
              'files': inventory(output / 'install'),
              'rustc_sha256': digest(program),
              'version': subprocess.check_output([program, '--version'], text=True, timeout=15).strip()}
    (output / 'manifest.json').write_text(json.dumps(report, sort_keys=True, indent=2) + '\n')
    return verify(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--offline-archive', type=Path)
    parser.add_argument('--verify', action='store_true')
    arguments = parser.parse_args()
    print(verify(arguments.output) if arguments.verify else prepare(arguments.output, arguments.offline_archive))
