"""Assemble the rootfs, guest entry point and optional ordered modules in a RAM-only virt archive."""

import gzip
from pathlib import Path
import re
import stat
import tarfile

from alpine_sysroot import require
import rootfs
from virt_boot import newc


def module_paths(text, names):
    dependencies = {}
    for line in text.splitlines():
        name, rest = line.split(":", 1)
        require(name not in dependencies, "duplicate kernel module")
        dependencies[name] = rest.split()
    ordered = []

    def visit(path, parents):
        if path in ordered:
            return
        require(path in dependencies and path not in parents and path.endswith(".ko.gz")
                and path.startswith("kernel/") and ".." not in Path(path).parts, "invalid module dependency")
        for dep in dependencies[path]:
            visit(dep, parents | {path})
        ordered.append(path)

    for name in names:
        matches = [p for p in dependencies if Path(p).name == name + ".ko.gz"]
        require(len(matches) == 1, f"missing or ambiguous module {name}")
        visit(matches[0], set())
    return ordered


def read_drivers(kernel, names):
    with tarfile.open(kernel, "r:gz", ignore_zeros=True) as package:
        dep, = [n for n in package.getnames() if re.fullmatch(r"lib/modules/[^/]+/modules.dep", n)]
        modules = module_paths(package.extractfile(dep).read().decode(), names)
        drivers = [gzip.decompress(package.extractfile(str(Path(dep).parent / path)).read()) for path in modules]
    return modules, drivers


def initramfs(base, target, drivers, start, files):
    with target.open("xb") as archive:
        names = set()

        def add(name, mode, data=b"", gid=0):
            require(name not in names and not name.startswith("/") and ".." not in Path(name).parts, "bad initramfs path")
            if "/" in name and name.rsplit("/", 1)[0] not in names:
                add(name.rsplit("/", 1)[0], stat.S_IFDIR | 0o755)
            names.add(name)
            archive.write(newc(len(names), name, mode, data, gid))

        with tarfile.open(base / rootfs.TAR, "r:") as tar:
            for entry in tar:
                if entry.isfile():
                    mode, data = stat.S_IFREG, tar.extractfile(entry).read()
                elif entry.issym():
                    mode, data = stat.S_IFLNK, entry.linkname.encode()
                else:
                    require(entry.isdir(), "unexpected rootfs entry")
                    mode, data = stat.S_IFDIR, b""
                if entry.name == "etc/inittab":
                    data += b"\n::once:/bin/sh /preview/start\n"
                add(entry.name, mode | entry.mode, data, entry.gid)
        add("init", stat.S_IFLNK | 0o777, b"sbin/init")
        for i, data in enumerate(drivers):
            add(f"preview/modules/{i:03d}.ko", stat.S_IFREG | 0o600, data)
        add("preview/start", stat.S_IFREG | 0o600, start)
        for name, (mode, content) in files.items():
            add(name, stat.S_IFREG | mode, content)
        archive.write(newc(0, "TRAILER!!!", 0))
