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
import sys
import tempfile
import zlib

from alpine_sysroot import require
from arm64_probe import ROOT, digest_files
import kernel
import topaz_userland as session
import topaz_qt
from virt_boot import newc

BOOTFB_TEST = ROOT / "tests/kernel/topaz_bootfb_fdt_test.c"
INPUT_TEST = ROOT / "tests/kernel/topaz_input_fdt_test.c"
BOOT_POLICY = ROOT / "build/kernel/topaz-boot.json"
XZ_TEST = ROOT / "tests/kernel/xz"
SOURCES = {*kernel.SOURCES, *session.SOURCES, Path(__file__).resolve(), BOOTFB_TEST, INPUT_TEST,
           BOOT_POLICY, XZ_TEST / "xz_config.h", XZ_TEST / "decoder_test.c",
           ROOT / "scripts/build/virt_boot.py"}
PAGE = 4096
BOOT_LIMIT = 128 * 1024 ** 2
HEADER = struct.Struct("<8s9I1536sI")
# AOSP boot_img_hdr_v4, system/tools/mkbootimg at 808ecd09666ffe0ff5800f02af693abce56eb395.
# A small, empty generic ramdisk keeps the actual /init entirely inside Linux.


def load_window(image):
    with image.open("rb") as src:
        header = src.read(64)
    require(len(header) == 64, "truncated ARM64 header")
    offset, memory, flags = struct.unpack_from("<3Q", header, 8)
    require(header[56:60] == b"ARMd" and flags & 7 == 2 and memory >= image.stat().st_size,
            "expected a 4 KiB little-endian ARM64 Image with an effective size")
    policy = json.loads(BOOT_POLICY.read_text())
    layout = policy["fallback_layout"]
    # Even a zero-byte vendor ramdisk cannot enlarge this reference window.
    limit = layout["ramdisk_end"] - layout["kernel_offset"] - layout["dtb_reserve"] - layout["guard_pages"] * PAGE
    require(memory <= limit,
            f"kernel memory {memory} bytes exceeds conservative ABL load window {limit} bytes "
            f"by {memory - limit} bytes; reduce the embedded userland")
    return dict(text_offset=offset, kernel_memory_bytes=memory, reference_limit_bytes=limit,
                reference_commit=policy["reference"]["commit"], vendor_ramdisk_bytes="UNKNOWN",
                device_layout="UNKNOWN")


def boot_sections(image, *, os_version=0):
    ramdisk = gzip.compress(newc(0, "TRAILER!!!", 0), mtime=0)
    require(type(os_version) is int and 0 <= os_version < 2 ** 32, "invalid boot OS version field")
    header = HEADER.pack(b"ANDROID!", image.stat().st_size, len(ramdisk), os_version, HEADER.size,
                         0, 0, 0, 0, 4, b"", 0)
    size = image.stat().st_size
    pad = bytes(-size % PAGE)
    require(0 < size and PAGE * 2 + size + len(pad) <= BOOT_LIMIT, "boot v4 exceeds reference limit")
    return header.ljust(PAGE, b"\0"), pad + ramdisk.ljust(PAGE, b"\0")


def package(image, target, *, os_version=0):
    head, tail = boot_sections(image, os_version=os_version)
    with target.open("xb") as out, image.open("rb") as raw:
        out.write(head)
        shutil.copyfileobj(raw, out)
        out.write(tail)
    verify_boot(image, target, os_version=os_version)


def verify_boot(image, target, *, os_version=0):
    # Read the on-disk header independently. gzip output may differ across Python versions.
    size = image.stat().st_size
    padding = -size % PAGE
    require(0 < size and target.stat().st_size == PAGE * 2 + size + padding <= BOOT_LIMIT,
            "invalid boot image length")
    with target.open("rb") as boot, image.open("rb") as raw:
        header = boot.read(PAGE)
        require(header[:8] == b"ANDROID!" and struct.unpack_from("<I", header, 8)[0] == size
                and struct.unpack_from("<7I", header, 16) == (os_version, 1584, 0, 0, 0, 0, 4)
                and not any(header[44:]), "invalid boot v4 header, command line or signature")
        length = struct.unpack_from("<I", header, 12)[0]
        require(0 < length <= PAGE, "invalid generic ramdisk length")
        while chunk := raw.read(1024 * 1024):
            require(boot.read(len(chunk)) == chunk, "boot kernel mismatch")
        require(boot.read(padding) == bytes(padding), "invalid kernel padding")
        ramdisk = boot.read(length)
        require(boot.read() == bytes(PAGE - length), "invalid boot padding")
    trailer = newc(0, "TRAILER!!!", 0)
    inflater = zlib.decompressobj(31)
    try:
        content = inflater.decompress(ramdisk, len(trailer) + 1)
    except zlib.error as exc:
        raise ValueError("bad boot ramdisk") from exc
    require(content == trailer and inflater.eof and not inflater.unused_data, "unexpected generic ramdisk content")


def boot_report(image, target, info, userland):
    verify_boot(image, target)
    window = load_window(image)
    require(info["image"] == {"sha256": kernel.digest(image), "size": image.stat().st_size}
            and info["archive_sha256"] == userland["sha256"], "different build inputs")
    return dict(project="ORCA", profile="topaz-userland", release=info["release"], revision=info["revision"],
                build_id=info["build_id"], session="qt" if userland["shell"] else "console",
                archive_sha256=info["archive_sha256"], image=info["image"], header_version=4, page_size=PAGE,
                text_offset=window["text_offset"], kernel_memory_bytes=window["kernel_memory_bytes"],
                load_window=window, bytes=target.stat().st_size,
                sha256=kernel.digest(target), signed=False, dtb="EXTERNAL", boot="NOT_TESTED",
                device="NOT_TESTED", physical_test="BLOCKED", verification="INTEGRATION_TESTED")


def bundle(folder, userland, dest, *, check=False):
    image, target = folder / "Image", dest / "boot.img"
    load_window(image)
    if not check:
        dest.mkdir(parents=True)
        package(image, target)
    require(all(p.is_file() and not p.is_symlink() for p in dest.iterdir()), "unsafe boot bundle")
    result = boot_report(image, target, json.loads((folder / "manifest.json").read_text()),
                         json.loads((userland / "manifest.json").read_text()))
    if not check:
        (dest / "manifest.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
        (dest / "SHA256SUMS").write_text(kernel.checksums(dest))
    require({p.name for p in dest.iterdir()} == {"boot.img", "manifest.json", "SHA256SUMS"}
            and (dest / "SHA256SUMS").read_text() == kernel.checksums(dest)
            and json.loads((dest / "manifest.json").read_text()) == result, "invalid boot bundle")
    return result


def check_image(image, config, archive):
    session.check_config(config)
    details = kernel.image_info(image, config.read_bytes())
    load_window(image)
    require(image.read_bytes().count(archive.read_bytes()) == 1, "missing or duplicate embedded userland")
    boot_sections(image)
    return details


def check_bootfb(src, out, env, log):
    library = src / "scripts/dtc/libfdt"
    test = out / "topaz-bootfb-fdt-test"
    names = ("fdt", "fdt_ro", "fdt_rw", "fdt_wip", "fdt_sw", "fdt_empty_tree")
    command = ["gcc", "-std=c11", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror",
               "-I", library, "-I", kernel.BOOTFB[0].parent, BOOTFB_TEST,
               *(library / (name + ".c") for name in names), "-o", test]
    subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
    subprocess.run([test], env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=10)
    test = out / "topaz-input-fdt-test"
    command[command.index(BOOTFB_TEST)] = INPUT_TEST
    command[-1] = test
    subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
    subprocess.run([test], env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=10)


def check_xz(src, out, env, log, archive):
    library = src / "lib/xz"
    binary = out / "topaz-xz-test"
    command = ["gcc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
               "-I", XZ_TEST, "-I", src / "include", XZ_TEST / "decoder_test.c",
               *(library / (name + ".c") for name in ("xz_dec_stream", "xz_dec_lzma2",
                                                    "xz_dec_bcj", "xz_crc32")), "-o", binary]
    subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
    decoded = out / "decoded-userland.cpio"
    with archive.open("rb") as input, decoded.open("xb") as output:
        subprocess.run([binary], env=env, stdin=input, stdout=output, stderr=log, check=True, timeout=120)
    require(dict(bytes=decoded.stat().st_size, sha256=kernel.digest(decoded)) == session.archive_info(archive),
            "kernel XZ decoder output differs from the userland")
    print("Kernel XZ ARM64 decoder matched userland CPIO", decoded.stat().st_size, file=log, flush=True)


def build_revision():
    revision = os.environ.get("GITHUB_SHA", "")
    require(os.environ.get("GITHUB_ACTIONS") == "true" and re.fullmatch("[0-9a-f]{40}", revision),
            "run the full kernel build in GitHub Actions")
    if os.environ.get("GITHUB_EVENT_NAME") == "workflow_dispatch":
        return revision
    require(os.environ.get("GITHUB_EVENT_NAME") == "push"
            and os.environ.get("GITHUB_REF") == "refs/heads/userland", "unexpected build event")
    event = Path(os.environ.get("GITHUB_EVENT_PATH", ""))
    require(event.is_file() and event.stat().st_size <= 1024 ** 2, "missing build request")
    payload = json.loads(event.read_text())
    message = str((payload.get("head_commit") or {}).get("message", "")).lower()
    requested = [name for name in ("console", "qt") if f"[build-topaz-{name}]" in message]
    require(payload.get("ref") == "refs/heads/userland" and payload.get("after") == revision
            and len(requested) == 1, "push requires exactly one explicit Topaz build request")
    return revision


def run_make(command, src, env, log):
    try:
        subprocess.run(command, cwd=src, env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
    except subprocess.CalledProcessError:
        log.flush()
        with Path(log.name).open("rb") as saved:
            saved.seek(max(0, saved.seek(0, os.SEEK_END) - 16384))
            tail = saved.read().decode("utf-8", errors="replace").splitlines()[-80:]
        print("\nLast build log lines (full output in build.log)\n" + "\n".join(tail), file=sys.stderr)
        raise


def build(folder, archive):
    revision = build_revision()
    if os.environ.get("GITHUB_EVENT_NAME") == "push":
        profile = "qt" if json.loads((archive.parent / "manifest.json").read_text()).get("shell") else "console"
        event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_text())
        require(f"[build-topaz-{profile}]" in event["head_commit"]["message"].lower(),
                "userland does not match the requested Topaz session")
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
            check_xz(src, out, env, log, archive)
            for target in ([f"KCONFIG_ALLCONFIG={session.CONFIG}", "alldefconfig"], ["scripts_dtc"], ["Image"]):
                run_make([*make, *target], src, env, log)
                session.check_config(out / ".config")
                if target == ["scripts_dtc"]:
                    # Compile the reference wiring only. The lab container takes its DTB from ABL.
                    kernel.check_board(src, out, env, log, "topaz")
                    check_bootfb(src, out, env, log)
            for key in ("TOUCHSCREEN_TOPAZ_FTS", "I2C_QCOM_GENI", "DRM_SIMPLEDRM"):
                obj = kernel.objects_for("topaz")[key]
                print("Checked", obj, kernel.check_object(out / obj, env), file=log)
            obj = "drivers/firmware/qcom/topaz-bootfb.o"
            print("Checked", obj, kernel.check_object(out / obj, env), file=log)
            obj = "drivers/firmware/qcom/topaz-input.o"
            print("Checked", obj, kernel.check_object(out / obj, env), file=log)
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


def check_origin(rootfs, folder, qt):
    base = json.loads((rootfs / "manifest.json").read_text())
    info = json.loads((folder / "manifest.json").read_text())
    _, short, run, attempt = info["build_id"].split("-")
    require(base["revision"] == info["revision"] and base["build_id"] == run and base.get("attempt") == attempt
            and info["revision"].startswith(short), "different rootfs and kernel runs or attempts")
    if qt is not None:
        require(qt["run"] == dict(GITHUB_SHA=info["revision"], GITHUB_RUN_ID=run, GITHUB_RUN_ATTEMPT=attempt),
                "different Qt and kernel runs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("userland", type=Path)
    parser.add_argument("kernel", type=Path)
    parser.add_argument("--verify", action="store_true", help="inspect an existing build")
    package_args = parser.add_mutually_exclusive_group()
    package_args.add_argument("--lab-v4", type=Path, help="wrap a verified kernel for offline format testing")
    package_args.add_argument("--boot-bundle", type=Path, help="create an unsigned boot v4 lab bundle")
    package_args.add_argument("--check-bundle", type=Path, help="verify a lab bundle against this kernel")
    clients = parser.add_mutually_exclusive_group()
    clients.add_argument("--shell", type=Path, help="matching phone runtime for a graphical userland")
    clients.add_argument("--qt-evidence", type=Path, help="matching offscreen test results from topaz_qt.py")
    args = parser.parse_args()
    if args.check_bundle and not args.verify:
        parser.error("--check-bundle requires --verify")
    qt = None
    if args.qt_evidence:
        qt = topaz_qt.verify(args.rootfs, args.userland, args.qt_evidence)
    else:
        session.verify(args.userland, session.inputs(args.rootfs, args.shell))
    archive = args.userland / session.ARCHIVE
    if not args.verify:
        build(args.kernel, archive)
    build_id = verify(args.kernel, archive)
    check_origin(args.rootfs, args.kernel, qt)
    print(build_id, "checks passed")
    if args.lab_v4:
        package(args.kernel / "Image", args.lab_v4)
        print(kernel.digest(args.lab_v4), args.lab_v4, "unsigned lab image, device NOT_TESTED")
    if args.boot_bundle or args.check_bundle:
        report = bundle(args.kernel, args.userland, args.boot_bundle or args.check_bundle, check=bool(args.check_bundle))
        print(report["sha256"], report["session"], "unsigned lab image, device NOT_TESTED")
