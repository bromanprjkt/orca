"""Run the host package UI against a disposable ARM64 tree and two signed local packages."""

import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "scripts/build"), str(ROOT / "scripts/validation")]
from alpine_sysroot import require, sha256
import check_build
import rootfs

INDEX = "1929289d35876080211d46da104843cbbf095e8bd9af84b9764e3f9e190b1da5"


def prepare(work, base, inputs, index):
    require(index.stat().st_size < 2_000_000, "unexpected Alpine index size")
    contents = index.read_bytes()
    require(sha256(contents) == INDEX, "unexpected Alpine v3.25 main aarch64 index")
    lock = json.loads(rootfs.LOCK.read_text())
    optional = json.loads((ROOT / "tests/rootfs/packages.json").read_text())
    require(set(optional) == {"jq", "oniguruma"} and not lock["packages"].keys() & optional.keys(),
            "unexpected package selection")
    expected = dict(lock, packages=lock["packages"] | optional)
    apk, qemu, packages = rootfs.acquire(work, expected, inputs)
    tree, repo = work / "alpine", work / "repository/aarch64"
    repo.mkdir(parents=True)
    (repo / "APKINDEX.tar.gz").write_bytes(contents)
    for name, item in optional.items():
        package = work / f"{name}-{item['version']}.apk"
        packages.remove(package)
        shutil.copyfile(package, repo / package.name)
    rootfs.assemble(work, tree, lock, apk, qemu, packages)
    rootfs.archive(tree, work / rootfs.TAR)
    require((work / rootfs.TAR).read_bytes() == (base / rootfs.TAR).read_bytes(), "different base rootfs")
    (tree / "etc/apk/repositories").write_text(str(repo.parent) + "\n")
    (work / "apk").symlink_to(apk)
    return tree


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("shell", type=Path)
    parser.add_argument("--index", required=True, type=Path, help="pinned signed main/aarch64 APKINDEX.tar.gz")
    parser.add_argument("--offline", type=Path, help="local cache of verified base and optional packages")
    parser.add_argument("--check", action="store_true", help="exercise apk on the copy without opening a window")
    args = parser.parse_args()
    require(os.geteuid() != 0 and platform.machine() == "x86_64", "requires an ordinary x86_64 account")
    rootfs.verify(args.rootfs)
    check_build.check_shell(args.rootfs, args.shell, json.loads((args.rootfs / "manifest.json").read_text()))
    with tempfile.TemporaryDirectory(prefix="orca-apk-ui-") as tmp:
        work = Path(tmp).resolve()
        tree = prepare(work, args.rootfs, args.offline, args.index)
        if args.check:
            apk = [work / "apk", "--root", tree, "--arch", "aarch64", "--no-network", "--no-scripts",
                   "--no-commit-hooks", "--no-logfile"]
            db = tree / "lib/apk/db/installed"
            initial = sorted(rootfs.run(*apk[:5], "--no-cache", "--no-network", "info").splitlines())
            rootfs.run(*apk, "add", "--usermode", "jq")
            require((tree / "usr/bin/jq").is_file() and "P:oniguruma" in db.read_text().splitlines(),
                    "package or dependency not installed")
            rootfs.run(*apk, "del", "jq")
            final = sorted(rootfs.run(*apk[:5], "--no-cache", "--no-network", "info").splitlines())
            require(initial == final and not (tree / "usr/bin/jq").exists(), "different final inventory")
            print("Verified offline add and del on a disposable ARM64 rootfs")
        else:
            env = dict(os.environ, PATH=str(work) + os.pathsep + os.environ["PATH"],
                       XDG_CONFIG_HOME=str(work / "settings"))
            subprocess.run([args.shell / "orca-shell", "--package-root", tree, "--files", tree / "etc"],
                           env=env, check=True)
    rootfs.verify(args.rootfs)


if __name__ == "__main__":
    main()
