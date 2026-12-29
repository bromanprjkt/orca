"""Compile a Topaz lab kernel with a built-in Alpine userland on a manual CI runner."""

import argparse
import gzip
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

from alpine_sysroot import require
from arm64_probe import ROOT, digest_files
import kernel
import topaz_userland as session
from virt_boot import newc

SOURCES = {*kernel.SOURCES, *session.SOURCES, Path(__file__).resolve(),
           ROOT / "scripts/build/virt_boot.py"}
PAGE = 4096
BOOT_LIMIT = 128 * 1024 ** 2
HEADER = struct.Struct("<8s9I1536sI")
# AOSP boot_img_hdr_v4, system/tools/mkbootimg at 808ecd09666ffe0ff5800f02af693abce56eb395.
# A small, empty generic ramdisk keeps the actual /init entirely inside Linux.


def boot_sections(image):
    ramdisk = gzip.compress(newc(0, "TRAILER!!!", 0), mtime=0)
    header = HEADER.pack(b"ANDROID!", image.stat().st_size, len(ramdisk), 0, HEADER.size,
                         0, 0, 0, 0, 4, b"", 0)
    size = image.stat().st_size
    pad = bytes(-size % PAGE)
    require(0 < size and PAGE * 2 + size + len(pad) <= BOOT_LIMIT, "boot v4 exceeds reference limit")
    return header.ljust(PAGE, b"\0"), pad + ramdisk.ljust(PAGE, b"\0")


def package(image, target):
    head, tail = boot_sections(image)
    with target.open("xb") as out, image.open("rb") as raw:
        out.write(head)
        shutil.copyfileobj(raw, out)
        out.write(tail)
    with target.open("rb") as boot, image.open("rb") as raw:
        require(boot.read(PAGE) == head, "invalid boot header")
        while chunk := raw.read(1024 * 1024):
            require(boot.read(len(chunk)) == chunk, "boot kernel mismatch")
        require(boot.read(len(tail) + 1) == tail, "invalid boot ramdisk or padding")


def check_image(image, config, archive):
    session.check_config(config)
    details = kernel.image_info(image, config.read_bytes())
    require(image.read_bytes().count(archive.read_bytes()) == 1, "missing or duplicate embedded userland")
    boot_sections(image)
    return details


def build(folder, archive):
    revision = os.environ.get("GITHUB_SHA", "")
    require(os.environ.get("GITHUB_EVENT_NAME") == "workflow_dispatch" and re.fullmatch("[0-9a-f]{40}", revision),
            "run the full kernel build manually in GitHub Actions")
    folder.mkdir(parents=True)
    source = digest_files(ROOT, SOURCES)
    with tempfile.TemporaryDirectory(prefix="orca-topaz-kernel-") as tmp:
        work = Path(tmp)
        require(shutil.disk_usage(work).free >= 8 * 1024 ** 3, "insufficient build space")
        env, versions = kernel.toolchain(work)
        src = kernel.prepare(work, "topaz")
        out = work / "build"
        out.mkdir()
        shutil.copyfile(archive, out / session.ARCHIVE)
        make = ["make", "-j2", f"O={out}", "ARCH=arm64", "LLVM=1", "LLVM_IAS=1", "HOSTCC=gcc"]
        with (folder / "build.log").open("x") as log:
            for target in ([f"KCONFIG_ALLCONFIG={session.CONFIG}", "alldefconfig"], ["Image"]):
                subprocess.run([*make, *target], cwd=src, env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
                session.check_config(out / ".config")
        image = kernel.check_image(out)
        shutil.copyfile(out / ".config", folder / "kernel.config")
        shutil.copyfile(out / "arch/arm64/boot/Image", folder / "Image")
    info = dict(project="ORCA", profile="topaz-userland", revision=revision, source_sha256=source,
                build_id=f"topaz-{revision[:12]}-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}",
                target="aarch64", release=session.RELEASE, kernel=kernel.SPEC["linux"], tools=versions,
                archive_sha256=kernel.digest(archive), image=image, implementation="IN_PROGRESS",
                verification="COMPILED", device="NOT_TESTED", boot="NOT_TESTED")
    (folder / "manifest.json").write_text(json.dumps(info, indent=2, sort_keys=True) + "\n")
    (folder / "SHA256SUMS").write_text(kernel.checksums(folder))


def verify(folder, archive):
    files = {"manifest.json", "kernel.config", "Image", "build.log", "SHA256SUMS"}
    require({p.name for p in folder.iterdir()} == files and all(
        p.is_file() and not p.is_symlink() and 0 < p.stat().st_size <= BOOT_LIMIT for p in folder.iterdir()),
        "unexpected kernel artifact")
    require(kernel.checksums(folder) == (folder / "SHA256SUMS").read_text(), "kernel checksums failed")
    info = json.loads((folder / "manifest.json").read_text())
    revision = info["revision"]
    require(re.fullmatch("[0-9a-f]{40}", revision) and
            re.fullmatch(f"topaz-{revision[:12]}-[0-9]+-[0-9]+", info["build_id"]), "wrong build ID")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        require(revision == os.environ["GITHUB_SHA"] and info["build_id"] ==
                f"topaz-{revision[:12]}-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}",
                "different CI run")
    pins = json.loads(kernel.LOCK.read_text())["profiles"]["ubuntu-24.04"]
    require(all(info["tools"][k]["sha256"] == pins[k + "_sha256"] for k in ("clang", "lld")),
            "unexpected toolchain")
    require(info["project"] == "ORCA" and info["profile"] == "topaz-userland" and info["target"] == "aarch64"
            and info["kernel"] == kernel.SPEC["linux"] and info["release"] == session.RELEASE
            and info["source_sha256"] == digest_files(ROOT, SOURCES) and info["archive_sha256"] == kernel.digest(archive)
            and info["implementation"] == "IN_PROGRESS" and info["verification"] == "COMPILED"
            and info["device"] == info["boot"] == "NOT_TESTED", "wrong kernel inputs or status")
    require(info["image"] == check_image(folder / "Image", folder / "kernel.config", archive), "wrong Image")
    return info["build_id"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("userland", type=Path)
    parser.add_argument("kernel", type=Path)
    parser.add_argument("--verify", action="store_true", help="inspect an existing build")
    parser.add_argument("--lab-v4", type=Path, help="wrap a verified kernel for offline format testing")
    parser.add_argument("--shell", type=Path, help="matching phone runtime for a graphical userland")
    args = parser.parse_args()
    session.verify(args.userland, session.inputs(args.rootfs, args.shell))
    archive = args.userland / session.ARCHIVE
    if not args.verify:
        build(args.kernel, archive)
    print(verify(args.kernel, archive), "checks passed")
    if args.lab_v4:
        package(args.kernel / "Image", args.lab_v4)
        print(kernel.digest(args.lab_v4), args.lab_v4, "unsigned lab image, device NOT_TESTED")
