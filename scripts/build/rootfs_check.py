"""Validate an ORCA root filesystem in memory. Never extract or run archive contents."""

import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import tarfile
import tempfile

from alpine_sysroot import require, sha256

LOADER = "lib/ld-musl-aarch64.so.1"


def resolve(entries, name):
    seen = set()
    while name != "proc/mounts":
        require(name in entries and name not in seen, f"missing or looping link {name}")
        entry = entries[name]
        if not entry.issym():
            break
        seen.add(name)
        target = PurePosixPath(name).parent / entry.linkname
        parts = []
        for part in target.parts:
            if part == "..":
                require(parts, f"link escapes root: {name}")
                parts.pop()
            elif part != "/":
                parts.append(part)
        name = "/".join(parts)
    return name


def check_database(data, spec):
    packages = {}
    for record in data.decode().strip().split("\n\n"):
        fields = {line[0]: line[2:] for line in record.splitlines()}
        name = fields["P"]
        require(name not in packages and name in spec["packages"], f"unexpected package {name}")
        package = spec["packages"][name]
        require(fields["A"] in ("noarch", "aarch64") and all(fields[key] == package[field] for key, field in
                [("V", "version"), ("A", "arch"), ("c", "aports_commit"), ("L", "license")]),
                f"package mismatch: {name}")
        packages[name] = fields
    require(packages.keys() == spec["packages"].keys(), "incomplete database")
    require(sha256(data) == spec["installed_sha256"], "apk database changed")


def check_elf(path, name, entries):
    report = subprocess.check_output(["readelf", "-W", "-h", "-l", "-d", path], text=True,
                                     env={"LC_ALL": "C", "PATH": os.environ["PATH"]})
    for pattern in (r"Class:\s+ELF64", r"Data:.*little endian", r"Machine:\s+AArch64"):
        require(re.search(pattern, report), f"foreign ELF {name}")
    interpreters = re.findall(r"Requesting program interpreter: ([^\]]+)", report)
    require(interpreters in ([], ["/" + LOADER]), f"foreign loader {name}")
    require("(RPATH)" not in report and "(RUNPATH)" not in report, f"unexpected search path {name}")
    for lib in re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", report):
        require(any(prefix + lib in entries for prefix in ("lib/", "usr/lib/")), f"{name} needs {lib}")


def check_archive(path, spec, inittab):
    with tarfile.open(path, "r:") as tar, tempfile.TemporaryDirectory() as temp:
        entries = {}
        for entry in tar:
            name = entry.name
            p = PurePosixPath(name)
            require(name not in entries and not p.is_absolute() and ".." not in p.parts
                    and name == str(p) and p.parts, f"unsafe archive path: {name}")
            require(len(p.parts) == 1 or (str(p.parent) in entries and entries[str(p.parent)].isdir()),
                    f"invalid parent for {name}")
            require(entry.isfile() or entry.issym() or entry.isdir(), f"special file: {name}")
            require(entry.uid == 0 and entry.gid == (42 if name == "etc/shadow" else 0)
                    and entry.mtime == 0 and not entry.mode & 0o6000, f"unsafe metadata: {name}")
            require(entry.issym() or name in ("tmp", "var/tmp") or not entry.mode & 2, f"writable: {name}")
            entries[name] = entry

        def read(name):
            require(name in entries and entries[name].isfile(), f"missing regular file: {name}")
            return tar.extractfile(entries[name]).read()

        for name, entry in entries.items():
            if entry.issym():
                resolve(entries, name)
            elif entry.isfile():
                data = read(name)
                if data.startswith(b"\x7fELF"):
                    elf = Path(temp) / "elf"
                    elf.write_bytes(data)
                    check_elf(elf, name, entries)
        for name in ("bin/busybox", "sbin/apk", "sbin/openrc", "sbin/openrc-run", LOADER):
            require(read(name).startswith(b"\x7fELF") and entries[name].mode & 0o111, f"bad executable {name}")
        for name in ("bin/sh", "sbin/init"):
            require(resolve(entries, name) == "bin/busybox", f"wrong applet {name}")
        require(resolve(entries, "lib/libc.musl-aarch64.so.1") == LOADER, "wrong libc")
        require(entries["tmp"].mode == entries["var/tmp"].mode == 0o1777 and entries["root"].mode == 0o700
                and entries["etc/shadow"].mode == 0o640, "unsafe permissions")
        require(read("etc/shadow").startswith(b"root:!:") and b"shadow:x:42:" in read("etc/group"),
                "root account is not locked")
        require(read("etc/apk/arch").strip() == b"aarch64", "wrong apk target")
        require(read("etc/apk/world").decode().splitlines() == spec["world"], "wrong apk world")
        check_database(read("lib/apk/db/installed"), spec)
        require(read("etc/inittab") == inittab, "unexpected init configuration")
        enabled = set()
        for level, services in spec["services"].items():
            base = f"etc/runlevels/{level}"
            require(entries[base].isdir(), f"missing runlevel {level}")
            for service in services:
                link = f"{base}/{service}"
                enabled.add(link)
                script = f"etc/init.d/{service}"
                require(resolve(entries, link) == script and entries[script].mode & 0o111
                        and read(script).startswith(b"#!/sbin/openrc-run\n"), f"bad service {service}")
        require(enabled == {n for n in entries if n.startswith("etc/runlevels/") and not entries[n].isdir()},
                "unexpected services")
        require(sha256(path.read_bytes()) == spec["archive_sha256"], "unexpected archive content")
