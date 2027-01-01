"""Build private host tools from the same pinned source recipes as ORCA."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shutil
import subprocess
import tarfile
import tempfile

import native_base

ROOT = native_base.ROOT
LOCK = ROOT / "build/native/host-tools.json"
CONFIG = LOCK.with_name("host_defconfig")
PREFIX = Path("work/output/host")
MAXIMUM_BUNDLE_ENTRIES = 30000
MAXIMUM_BUNDLE_BYTES = 3 * 1024 ** 3
MAXIMUM_BUNDLE_METADATA_BYTES = 64 * 1024
OPENSSL_CONFIG = b"""openssl_conf = openssl_init
[openssl_init]
providers = providers
[providers]
default = default_provider
[default_provider]
activate = 1
"""
OPENSSL_WRAPPER = b'''#!/bin/sh
set -eu
bundle=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
prefix="$bundle/work/output/host"
exec /usr/bin/env -i PATH=/usr/bin:/bin LC_ALL=C \\
    LD_LIBRARY_PATH="$prefix/lib" OPENSSL_CONF="$bundle/openssl.cnf" \\
    OPENSSL_MODULES="$prefix/lib/ossl-modules" "$prefix/bin/openssl" "$@"
'''


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def specification():
    spec = json.loads(LOCK.read_text())
    base = json.loads(native_base.LOCK.read_text())["buildroot"]
    require(spec["schema"] == 1 and spec["architecture"] == "x86_64-linux-gnu"
            and spec["buildroot"] == {key: base[key] for key in ("version", "sha256")},
            "different host source recipe")
    for component in ("openssl", "qemu"):
        item = spec[component]
        require(re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", item["version"])
                and re.fullmatch(r"[0-9a-f]{64}", item["sha256"])
                and item["source"].startswith("https://") and item["license"]
                and item["target"] == ("host-libopenssl" if component == "openssl" else "host-qemu"),
                "invalid host component pin")
    return spec


def source_digest():
    paths = (Path(__file__), LOCK, CONFIG, Path(native_base.__file__), native_base.LOCK)
    record = {str(path.resolve().relative_to(ROOT)): digest(path) for path in paths}
    return hashlib.sha256(json.dumps(record, sort_keys=True).encode()).hexdigest()


def inventory(prefix):
    """Bind every installed regular file and internal symlink before executing tools."""
    require(prefix.is_dir() and not prefix.is_symlink() and not prefix.stat().st_mode & 0o022,
            "missing or unsafe host tool prefix")
    base = prefix.resolve()
    entries, total = {}, 0
    for path in sorted(prefix.rglob("*")):
        require(len(entries) < 20000, "too many host tool files")
        relative = str(path.relative_to(prefix))
        require(path.resolve().is_relative_to(base), "host tool link escapes prefix")
        if path.is_symlink():
            entries[relative] = {"link": os.readlink(path)}
        elif path.is_file():
            total += path.stat().st_size
            require(total <= 2 * 1024 ** 3 and not path.stat().st_mode & 0o6022,
                    "unsafe or oversized host tool file")
            entries[relative] = {"sha256": digest(path), "mode": path.stat().st_mode & 0o777}
        else:
            require(path.is_dir() and not path.stat().st_mode & 0o022, "unsafe host tool entry")
    require(entries, "empty host tool prefix")
    return entries


def command(output, component):
    prefix = output.resolve() / PREFIX
    executable = prefix / ("bin/openssl" if component == "openssl" else "bin/qemu-system-aarch64")
    environment = ["/usr/bin/env", "-i", "PATH=/usr/bin:/bin", "LC_ALL=C",
                   "LD_LIBRARY_PATH=" + str(prefix / "lib")]
    if component == "openssl":
        environment += ["OPENSSL_CONF=" + str(output.resolve() / "openssl.cnf"),
                        "OPENSSL_MODULES=" + str(prefix / "lib/ossl-modules")]
    else:
        environment += ["QEMU_MODULE_DIR=" + str(prefix / "lib/qemu")]
    return [*environment, str(executable)]


def check_program(output, component, spec):
    invocation = command(output, component)
    args = ["version"] if component == "openssl" else ["--version"]
    version = subprocess.check_output([*invocation, *args], text=True, timeout=20).splitlines()[0]
    expected = ("OpenSSL " if component == "openssl" else "QEMU emulator version ") + spec[component]["version"]
    require(version.startswith(expected + " ") or version == expected, "wrong host tool version")
    if component == "openssl":
        listing = subprocess.check_output([*invocation, "list", "-signature-algorithms", "-provider", "default"],
                                          text=True, timeout=20)
        require(any(re.search(r"\bML-DSA-87\b", line) and "@ default" in line
                    for line in listing.splitlines()), "ML-DSA-87 default provider is unavailable")
    return version


def verify(output, component):
    for path in (output, output / "bin", output / "work", output / "work/output"):
        require(path.is_dir() and not path.is_symlink() and not path.stat().st_mode & 0o022,
                "unsafe host tool directory")
    report = json.loads((output / "manifest.json").read_text())
    require(component in report["components"] and report["verification"] == "COMPILED"
            and report["recipe"] == specification() and report["source_sha256"] == source_digest(),
            "different host tool build")
    require(report["files"] == inventory(output / PREFIX), "host tool content changed")
    require((output / "openssl.cnf").read_bytes() == OPENSSL_CONFIG
            and (output / "bin/openssl").read_bytes() == OPENSSL_WRAPPER
            and (output / "bin/openssl").stat().st_mode & 0o777 == 0o700,
            "different host OpenSSL environment")
    for name in report["components"]:
        require(name in ("qemu", "openssl"), "unknown host component")
        require(check_program(output, name, report["recipe"]) == report["versions"][name],
                "different host execution evidence")
    return report


def prepare(output, component="qemu", offline=None, jobs=2):
    require(os.geteuid() != 0 and platform.system() == "Linux" and platform.machine() == "x86_64",
            "host tools require a regular user on Linux x86_64")
    require(component in ("qemu", "openssl") and 1 <= jobs <= 4, "invalid host build request")
    require(not output.exists() and not output.is_symlink(), "use a new host tool directory")
    require(shutil.disk_usage(output.parent if output.parent.exists() else Path(tempfile.gettempdir())).free
            >= 4 * 1024 ** 3, "insufficient host tool workspace")
    spec = specification()
    source = source_digest()
    output = output.absolute()
    output.mkdir(parents=True, mode=0o700)
    work = output / "work"
    work.mkdir(mode=0o700)
    with (output / "build.log").open("w") as log:
        tree = native_base.acquire(work, offline)
        # The selected archive also authenticates the dependency recipes and patches.
        for name, recipe in (("openssl", "libopenssl"), ("qemu", "qemu")):
            hashes = (tree / "package" / recipe / (recipe + ".hash")).read_text()
            require(spec[name]["sha256"] in hashes and spec[name]["version"] in hashes,
                    "host source differs from pinned Buildroot recipe")
        target = work / "output"
        env = {key: os.environ[key] for key in ("PATH", "HOME", "TMPDIR") if key in os.environ}
        env.update(LC_ALL="C", TZ="UTC", SOURCE_DATE_EPOCH="1798761600")
        make = ["make", "-C", str(tree), "O=" + str(target)]
        native_base.run_logged([*make, "BR2_DEFCONFIG=" + str(CONFIG), "defconfig"], env, log, 180)
        shutil.copyfile(target / ".config", output / "buildroot.config")
        native_base.run_logged([*make, "-j" + str(jobs), "BR2_JLEVEL=" + str(jobs),
                               *(["host-libopenssl", "host-qemu"] if component == "qemu" else ["host-libopenssl"])], env, log, 5400)
    require(not (target / "images/rootfs.tar").exists(), "host build unexpectedly assembled a target")
    prefix = output / PREFIX
    for link in sorted(prefix.rglob("*")):
        if link.is_symlink() and os.path.isabs(os.readlink(link)):
            resolved = link.resolve()
            require(resolved.is_relative_to(prefix), "absolute host link escapes prefix")
            link.unlink()
            link.symlink_to(os.path.relpath(resolved, link.parent))
    (output / "openssl.cnf").write_bytes(OPENSSL_CONFIG)
    (output / "bin").mkdir(mode=0o700)
    (output / "bin/openssl").write_bytes(OPENSSL_WRAPPER)
    (output / "bin/openssl").chmod(0o700)
    components = ["openssl"] + (["qemu"] if component == "qemu" else [])
    versions = {name: check_program(output, name, spec) for name in components}
    compiler = shutil.which("gcc")
    require(compiler and source_digest() == source, "host build sources or compiler changed")
    report = {"project": "ORCA", "verification": "COMPILED", "components": components,
              "recipe": spec, "source_sha256": source, "versions": versions,
              "compiler_sha256": digest(Path(compiler)), "files": inventory(output / PREFIX),
              "scope": "private CI host tools, dependent on the recorded Linux host C library"}
    (output / "manifest.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    verify(output, component)
    return output


def bundle(output, destination):
    report = json.loads((output / "manifest.json").read_text())
    verify(output, "qemu" if "qemu" in report["components"] else "openssl")
    require(not destination.exists(), "host bundle already exists")
    with tarfile.open(destination, "x:gz") as archive:
        def add(path, name, normalize=False):
            item = archive.gettarinfo(path, arcname=name)
            if item.islnk():
                # The verified inventory binds contents and modes, not inode
                # sharing. Keep regular files independent so unpack can retain
                # its rejection of tar hardlinks. Internal symlinks stay links.
                item.type = tarfile.REGTYPE
                item.linkname = ""
                item.size = path.stat().st_size
            if normalize:
                item = native_base.stable_tar_metadata(item, 1798761600)
            if item.isfile():
                with path.open("rb") as stream:
                    archive.addfile(item, stream)
            else:
                archive.addfile(item)

        selected = [output / name for name in ("manifest.json", "build.log", "buildroot.config",
                                               "openssl.cnf", "bin/openssl")]
        selected.extend(path for path in (output / PREFIX).rglob("*") if path.is_file() or path.is_symlink())
        for path in sorted(selected):
            add(path, str(path.relative_to(output)), normalize=True)
        # Preserve complete downloaded sources, recipes and configuration with host executables.
        for path in sorted((output / "work").rglob("*.tar.*")):
            if path.is_file() and not path.is_symlink() and "/output/build/" not in str(path):
                add(path, "sources/" + str(path.relative_to(output / "work")))
    return digest(destination)


def unpack(archive, output):
    require(not output.exists() and not output.is_symlink(), "use a new host unpack directory")
    entries, total, headers = set(), 0, 0

    class BoundedTarInfo(tarfile.TarInfo):
        @classmethod
        def fromtarfile(cls, source):
            # Decode and bound the physical header before tarfile processes
            # PAX or GNU extension payloads. Python's accelerated decoder can
            # bypass a subclass's frombuf override.
            buffer = source.fileobj.read(tarfile.BLOCKSIZE)
            entry = cls.frombuf(buffer, source.encoding, source.errors)
            entry.offset = source.fileobj.tell() - tarfile.BLOCKSIZE
            return entry._proc_member(source)

        @classmethod
        def frombuf(cls, buffer, encoding, errors):
            nonlocal total, headers
            entry = super().frombuf(buffer, encoding, errors)
            headers += 1
            require(headers <= MAXIMUM_BUNDLE_ENTRIES
                    and 0 <= entry.size <= MAXIMUM_BUNDLE_BYTES - total, "host bundle exceeds limits")
            if entry.type in (tarfile.XHDTYPE, tarfile.XGLTYPE,
                              tarfile.GNUTYPE_LONGNAME, tarfile.GNUTYPE_LONGLINK):
                require(entry.size <= MAXIMUM_BUNDLE_METADATA_BYTES, "host bundle metadata exceeds limits")
                total += entry.size
            return entry

    def preserve_inventory_metadata(entry, destination):
        filtered = tarfile.data_filter(entry, destination)
        # The authenticated inventory binds read-only modes and exact link
        # text. data_filter adds owner write permission and normalizes links.
        if entry.isfile():
            filtered = filtered.replace(mode=entry.mode & 0o777, deep=False)
        elif entry.issym():
            target = Path(destination) / PurePosixPath(entry.name).parent / entry.linkname
            require(target.resolve().is_relative_to(Path(destination).resolve()),
                    "host bundle link escapes destination")
            filtered = filtered.replace(linkname=entry.linkname, deep=False)
        return filtered

    with tarfile.open(archive, "r|gz", tarinfo=BoundedTarInfo) as source:
        for entry in source:
            name = PurePosixPath(entry.name)
            require(len(entries) < MAXIMUM_BUNDLE_ENTRIES and str(name) not in entries
                    and 0 <= entry.size <= MAXIMUM_BUNDLE_BYTES - total, "host bundle exceeds limits")
            require(name.parts and not name.is_absolute() and ".." not in name.parts
                    and (entry.isfile() or entry.issym() or entry.isdir())
                    and (entry.issym() or not entry.mode & 0o6022), "unsafe host bundle entry")
            entries.add(str(name))
            total += entry.size
            # Enforce declared limits before extracting the member body.
            source.extract(entry, output, filter=preserve_inventory_metadata)
    verify(output, "qemu")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--component", choices=("openssl", "qemu"), default="qemu")
    parser.add_argument("--offline-buildroot", type=Path)
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--verify", action="store_true")
    parser.add_argument("--bundle", type=Path)
    parser.add_argument("--unpack", type=Path)
    args = parser.parse_args()
    if args.unpack:
        unpack(args.unpack, args.output)
    elif args.verify:
        verify(args.output, args.component)
    else:
        prepare(args.output, args.component, args.offline_buildroot, args.jobs)
    if args.bundle:
        print(bundle(args.output, args.bundle))
    print("Verified source-built host tools", args.output)
