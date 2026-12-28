"""Exercise ARM64 apk only in a freshly assembled private copy of the test rootfs."""

import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve()
EXTRAS = HERE.with_name("packages.json")
sys.path.insert(0, str(HERE.parents[2] / "scripts/build"))
from alpine_sysroot import require, sha256
from arm64_probe import ROOT, digest_files
from rootfs import LOCK, TAR, acquire, archive, assemble, member, run, verify


def exercise(directory, offline):
    require(os.geteuid() != 0 and platform.machine() == "x86_64", "use an ordinary x86_64 account")
    verify(directory)
    base = json.loads((directory / "manifest.json").read_text())
    lock = json.loads(LOCK.read_text())
    extras = json.loads(EXTRAS.read_text())
    require(set(extras) == {"jq", "oniguruma"} and not lock["packages"].keys() & extras.keys(),
            "the test packages must be absent from the base")
    print("ARM64 package test", base["build_id"], digest_files(ROOT, [HERE, EXTRAS]))
    with tempfile.TemporaryDirectory(prefix="orca-packages-") as tmp:
        work = Path(tmp)
        root = work / "alpine"
        inputs = dict(lock, packages=lock["packages"] | extras)
        host, qemu, packages = acquire(work, inputs, offline)
        optional = []
        for name in ("jq", "oniguruma"):
            spec = extras[name]
            path = work / f"{name}-{spec['version']}.apk"
            metadata = member(path.read_bytes(), ".PKGINFO").decode().splitlines()
            fields = dict(pkgname=name, pkgver=spec["version"], license=spec["license"],
                          arch="aarch64", commit=spec["aports_commit"])
            require(all(f"{key} = {value}" in metadata for key, value in fields.items()),
                    f"unexpected package metadata for {name}")
            optional.append(path)
        assemble(work, root, lock, host, qemu, [p for p in packages if p not in optional])
        archive(root, work / TAR)
        require(sha256((work / TAR).read_bytes()) == base["rootfs_sha256"], "different test rootfs")
        emulator = [qemu, "-L", root, "-E", "LD_LIBRARY_PATH=/usr/lib:/lib"]
        apk = [*emulator, root / "sbin/apk", "--root", root, "--arch", "aarch64", "--no-network"]
        transaction = [*apk, "--no-scripts", "--no-logfile", "--repositories-file", "/dev/null",
                       "--cache-dir", work / "alpine.cache", "--keys-dir", work / "aarch64"]
        install = [*transaction, "add", "--usermode"]
        inventory = [*apk, "--no-cache", "info"]
        database = root / "lib/apk/db/installed"
        world = root / "etc/apk/world"
        program = root / "usr/bin/jq"
        before = (database.read_bytes(), world.read_bytes())
        require(not os.path.lexists(program), "jq path already exists")
        missing = subprocess.run([*install, "--simulate", optional[0]],
                                 env={"PATH": os.environ["PATH"], "LC_ALL": "C"}, timeout=60,
                                 text=True, capture_output=True)
        require(missing.returncode != 0 and "so:libonig.so.5 (no such package)" in missing.stderr,
                "solver did not report the missing library")
        print("Rejected jq without libonig.so.5")
        run(*install, "--simulate", *optional)
        require(before == (database.read_bytes(), world.read_bytes()) and not os.path.lexists(program),
                "simulation changed the package database or program")
        print(run(*install, *optional))
        require(sorted(run(*inventory).splitlines()) == sorted(inputs["packages"]), "wrong installed set")
        require(program.is_file() and not program.is_symlink(), "missing jq program")
        require(run(*emulator, program, "-r", ".rootfs_sha256", (directory / "manifest.json").resolve())
                == base["rootfs_sha256"], "ARM64 jq produced the wrong result")
        print("ARM64 jq read the rootfs digest", base["rootfs_sha256"])
        # Only the two newly added packages in this private test directory can be removed.
        print(run(*transaction, "del", "jq", "oniguruma"))
        require(not os.path.lexists(program) and not os.path.lexists(root / "usr/lib/libonig.so.5"),
                "package files remain")
        require(sorted(run(*inventory).splitlines()) == sorted(lock["packages"]), "base packages changed")
        require(sorted(world.read_text().splitlines()) == sorted(lock["world"]), "base world changed")
        print("Base inventory restored inside the temporary directory")
    verify(directory)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="read-only reference rootfs build")
    parser.add_argument("--offline", type=Path, help="pinned rootfs inputs plus both test packages")
    os.umask(0o022)
    args = parser.parse_args()
    exercise(args.directory, args.offline)
