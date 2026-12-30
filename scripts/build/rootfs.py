"""Assemble the pinned Alpine ARM64 userspace as an ordinary, unprivileged user."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import io
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tarfile
import tempfile

from alpine_sysroot import fetch, require, sha256
from arm64_probe import ROOT, digest_files
from rootfs_check import check_archive

LOCK = ROOT / "build/rootfs/alpine.json"
INITTAB = ROOT / "system/init/inittab"
HERE = Path(__file__).resolve()
SOURCES = [LOCK, INITTAB, HERE, HERE.with_name("rootfs_check.py"),
           HERE.with_name("alpine_sysroot.py"), HERE.with_name("arm64_probe.py")]
TAR = "orca-aarch64.tar"
FILES = [TAR, "alpine.json", "manifest.json", "build.log"]


def run(*command):
    return subprocess.check_output(command, text=True, timeout=60,
                                   env={"PATH": os.environ["PATH"], "LC_ALL": "C"}).strip()


def member(data, name):
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz", ignore_zeros=True) as tar:
        info = tar.getmember(name)
        require(info.isfile(), f"missing regular file {name}")
        return tar.extractfile(info).read()


def acquire(work, spec, offline):
    def obtain(item):
        if offline is None:
            return fetch(item)
        file = offline / Path(item["url"]).name
        require(file.is_file() and not file.is_symlink(), f"missing input {file}")
        data = file.read_bytes()
        require(sha256(data) == item["sha256"], f"unrecognized input {file.name}")
        return data

    for arch, item in spec["keys"].items():
        (work / arch).mkdir()
        (work / arch / Path(item["url"]).name).write_bytes(obtain(item))
    host_key = work / "x86_64" / Path(spec["keys"]["x86_64"]["url"]).name
    package = obtain(spec["host"]["apk"])
    apk = work / "apk.static"
    apk.write_bytes(member(package, "sbin/apk.static"))
    signature = work / "apk.sig"
    signature.write_bytes(member(package, "sbin/apk.static.SIGN.RSA.sha256." + host_key.name))
    run("openssl", "dgst", "-sha256", "-verify", host_key, "-signature", signature, apk)
    apk.chmod(0o700)
    emulator = work / "qemu.apk"
    emulator.write_bytes(obtain(spec["host"]["qemu"]))
    run(apk, "--no-network", "--keys-dir", host_key.parent, "verify", emulator)
    qemu = work / "qemu-aarch64"
    qemu.write_bytes(member(emulator.read_bytes(), "usr/bin/qemu-aarch64"))
    qemu.chmod(0o700)

    def download(name):
        item = spec["packages"][name]
        filename = f"{name}-{item['version']}.apk"
        require(Path(filename).name == filename, "invalid package filename")
        path = work / filename
        path.write_bytes(obtain(dict(item, url=spec["repository"] + filename)))
        return path

    with ThreadPoolExecutor(max_workers=3) as pool:
        packages = list(pool.map(download, sorted(spec["packages"])))
    run(apk, "--no-network", "--keys-dir", work / "aarch64", "verify", *packages)
    return apk, qemu, packages


def assemble(work, root, spec, apk, qemu, packages):
    root.mkdir()
    cache = root.with_suffix(".cache")
    cache.mkdir()
    args = [apk, "--root", root, "--no-network", "--repositories-file", "/dev/null",
            "--arch", "aarch64", "--no-scripts", "--no-logfile", "--keys-dir", work / "aarch64"]
    report = run(*args, "--cache-dir", cache, "--initdb", "--usermode", "add", *packages)
    # Installing local archives pins every indirect dependency in world. Keep only
    # the declared top-level requirements, then ask apk to solve them offline.
    (root / "etc/apk/world").write_text("".join(name + "\n" for name in spec["world"]))
    run(*args, "--no-cache", "add", "--simulate", *spec["world"])
    (root / "etc/apk/repositories").write_text("")

    def emulate(program, *options):
        # QEMU user mode falls back to host paths. Resolve target libraries first.
        return run(qemu, "-L", root, "-E", "LD_LIBRARY_PATH=/usr/lib:/lib", root / program, *options)

    applets = emulate("bin/busybox", "--list-full").splitlines()
    for applet in applets:
        require(re.fullmatch(r"(?:usr/)?s?bin/[^/]+", applet) and Path(applet).name not in (".", ".."),
                f"invalid applet {applet}")
        path = root / applet
        if not path.is_symlink() and not path.exists():
            path.symlink_to(os.path.relpath(root / "bin/busybox", path.parent))
    installed = emulate("sbin/apk", "--root", root, "--no-network", "--no-cache", "info")
    require(sorted(installed.splitlines()) == sorted(spec["packages"]), "ARM64 apk inventory mismatch")
    version = emulate("sbin/openrc", "--version")
    require(version.endswith(spec["packages"]["openrc"]["version"].split("-r")[0]), "OpenRC version")
    (root / "etc/inittab").write_bytes(INITTAB.read_bytes())
    (root / "etc/hostname").write_text("orca\n")
    shadow = root / "etc/shadow"
    require(shadow.read_text().startswith("root::"), "unexpected base root account")
    shadow.write_text(shadow.read_text().replace("root::", "root:!:", 1))
    for level, services in spec["services"].items():
        for name in services:
            (root / "etc/runlevels" / level / name).symlink_to("../../init.d/" + name)
    return f"{report}\n{version}\n{len(applets)} BusyBox applets\nARM64 apk inventory matches lock\n"


def archive(root, output):
    # apk --usermode cannot set target owners or restore the read-only empty directory.
    with tarfile.open(output, "x:", format=tarfile.GNU_FORMAT) as tar:
        for path in sorted(root.rglob("*")):
            name = path.relative_to(root).as_posix()
            entry = tar.gettarinfo(str(path), arcname=name)
            entry.uid = entry.mtime = 0
            entry.gid = 42 if name == "etc/shadow" else 0
            entry.uname = entry.gname = ""
            if name == "var/empty":
                entry.mode = 0o555
            if entry.isfile():
                with path.open("rb") as file:
                    tar.addfile(entry, file)
            else:
                tar.addfile(entry)


def checksums(directory):
    return "".join(f"{sha256((directory / name).read_bytes())}  {name}\n" for name in FILES)


def verify(directory):
    require({p.name for p in directory.iterdir()} == {*FILES, "SHA256SUMS"}, "wrong artifact set")
    require(all(p.is_file() and not p.is_symlink() and p.stat().st_size <= 20_000_000
                for p in directory.iterdir()), "unsafe artifact")
    require(checksums(directory) == (directory / "SHA256SUMS").read_text(), "checksum mismatch")
    require((directory / "alpine.json").read_bytes() == LOCK.read_bytes(), "different lock")
    report = json.loads((directory / "manifest.json").read_text())
    require(report["source_sha256"] == digest_files(ROOT, SOURCES), "different sources")
    require(report["rootfs_sha256"] == sha256((directory / TAR).read_bytes()), "wrong archive")
    require(report["target"] == "aarch64-linux-musl" and report["project"] == "ORCA"
            and report["verification"] == "INTEGRATION_TESTED" and report["device"] == "NOT_TESTED",
            "invalid rootfs status")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        require(report["revision"] == os.environ["GITHUB_SHA"] and report["build_id"] == os.environ["GITHUB_RUN_ID"]
                and report.get("attempt") == os.environ["GITHUB_RUN_ATTEMPT"], "wrong run or attempt")
    check_archive(directory / TAR, json.loads(LOCK.read_text()), INITTAB.read_bytes())


def build(directory, offline):
    require(platform.machine() == "x86_64" and os.geteuid() != 0, "use an unprivileged Linux x86_64 host")
    require(not directory.exists(), "use a new output directory")
    source = digest_files(ROOT, SOURCES)
    spec = json.loads(LOCK.read_text())
    with tempfile.TemporaryDirectory(prefix="orca-rootfs-") as tmp:
        work = Path(tmp)
        apk, qemu, packages = acquire(work, spec, offline)
        stage = work / "artifact"
        stage.mkdir()
        log = run(apk, "--version") + "\n" + run(qemu, "--version").splitlines()[0] + "\n"
        for name, target in [("first", stage / TAR), ("second", work / TAR)]:
            root = work / name
            log += assemble(work, root, spec, apk, qemu, packages)
            archive(root, target)
            log += f"{name} SHA256 {sha256(target.read_bytes())}\n"
        digest = sha256((stage / TAR).read_bytes())
        require(digest == sha256((work / TAR).read_bytes()), "inconsistent assemblies")
        manifest = {
            "project": "ORCA", "target": "aarch64-linux-musl", "source_sha256": source,
            "revision": run("git", "-C", ROOT, "rev-parse", "HEAD") if (ROOT / ".git").exists() else None,
            "build_id": os.environ.get("GITHUB_RUN_ID", f"local-{source[:12]}"),
            "attempt": os.environ.get("GITHUB_RUN_ATTEMPT"),
            "python": platform.python_version(), "tools": spec["host"], "rootfs_sha256": digest,
            "verification": "INTEGRATION_TESTED", "device": "NOT_TESTED",
        }
        (stage / "manifest.json").write_text(json.dumps(manifest, sort_keys=True, indent=2) + "\n")
        (stage / "build.log").write_text(log)
        shutil.copyfile(LOCK, stage / "alpine.json")
        (stage / "SHA256SUMS").write_text(checksums(stage))
        verify(stage)
        shutil.copytree(stage, directory)
        print(f"Two identical root filesystems, SHA256 {digest}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=("build", "verify"))
    parser.add_argument("directory", type=Path)
    parser.add_argument("--offline", type=Path, help="read pinned public keys and APKs from this directory")
    args = parser.parse_args()
    os.umask(0o022)
    if args.operation == "build":
        build(args.directory, args.offline)
    verify(args.directory)
    print("Alpine rootfs verified. No device test.")
