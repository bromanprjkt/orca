"""Compile a Topaz userdebug kernel for an independent UFS root filesystem."""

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

from source_tools import require
from toolchain import ROOT, digest_files
import kernel

BOOTFB_TEST = ROOT / "tests/kernel/topaz_bootfb_fdt_test.c"
INPUT_TEST = ROOT / "tests/kernel/topaz_input_fdt_test.c"
STORAGE_TEST = ROOT / "tests/kernel/topaz_storage_overlay_test.c"
GPU_TEST = ROOT / "tests/kernel/topaz_gpu_fdt_test.c"
GPU_FIXTURE = ROOT / "tests/kernel/topaz_gpu.dts"
RADIO_TEST = ROOT / "tests/kernel/topaz_radio_fdt_test.c"
RADIO_FIXTURE = ROOT / "tests/kernel/topaz_radio.dts"
AUDIO_TEST = ROOT / "tests/unit/topaz_audio_fdt_test.c"
UART_TEST = ROOT / "tests/unit/test_topaz_uart.py"
UART_FIXTURE = ROOT / "tests/unit/topaz_uart_test.c"
BOOT_POLICY = ROOT / "build/kernel/topaz-boot.json"
SOURCES = {*kernel.SOURCES, Path(__file__).resolve(), BOOTFB_TEST, INPUT_TEST, STORAGE_TEST,
           GPU_TEST, GPU_FIXTURE, RADIO_TEST, RADIO_FIXTURE, AUDIO_TEST, UART_TEST, UART_FIXTURE,
           BOOT_POLICY,
           ROOT / "scripts/build/topaz_kernel.py"}
PAGE = 4096
BOOT_LIMIT = 128 * 1024 ** 2
HEADER = struct.Struct("<8s9I1536sI")
# AOSP boot_img_hdr_v4, system/tools/mkbootimg at 808ecd09666ffe0ff5800f02af693abce56eb395.
# A small, empty generic ramdisk preserves the v4 container layout. Linux ignores it.


def newc(inode, name, mode):
    encoded = name.encode() + b"\0"
    fields = (inode, mode, 0, 0, 1, 0, 0, 0, 0, 0, 0, len(encoded), 0)
    header = b"070701" + b"".join(b"%08x" % value for value in fields) + encoded
    return header + bytes(-len(header) % 4)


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
            f"by {memory - limit} bytes; reduce the kernel footprint")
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

def boot_report(image, target, info, userdebug):
    verify_boot(image, target)
    window = load_window(image)
    require(info["image"] == {"sha256": kernel.digest(image), "size": image.stat().st_size}
            and info["userdata_sha256"] == userdebug["sha256"], "different build inputs")
    return dict(project="ORCA", profile="topaz-userdebug", release=info["release"], revision=info["revision"],
                build_id=info["build_id"], session="qt" if userdebug["shell"] else "console",
                userdata_sha256=info["userdata_sha256"], image=info["image"], header_version=4, page_size=PAGE,
                text_offset=window["text_offset"], kernel_memory_bytes=window["kernel_memory_bytes"],
                load_window=window, bytes=target.stat().st_size,
                sha256=kernel.digest(target), signed=False, dtb="EXTERNAL", boot="NOT_TESTED",
                device="NOT_TESTED", physical_test="BLOCKED", verification="INTEGRATION_TESTED")

def bundle(folder, userdebug, dest, *, check=False):
    image, target = folder / "Image", dest / "boot.img"
    load_window(image)
    if not check:
        dest.mkdir(parents=True)
        package(image, target)
    require(all(p.is_file() and not p.is_symlink() for p in dest.iterdir()), "unsafe boot bundle")
    result = boot_report(image, target, json.loads((folder / "manifest.json").read_text()),
                         json.loads((userdebug / "manifest.json").read_text()))
    if not check:
        (dest / "manifest.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
        (dest / "SHA256SUMS").write_text(kernel.checksums(dest))
    require({p.name for p in dest.iterdir()} == {"boot.img", "manifest.json", "SHA256SUMS"}
            and (dest / "SHA256SUMS").read_text() == kernel.checksums(dest)
            and json.loads((dest / "manifest.json").read_text()) == result, "invalid boot bundle")
    return result

def check_bootfb(src, out, env, log):
    subprocess.run([sys.executable, '-B', '-m', 'unittest', 'discover', '-s',
                    str(UART_TEST.parent), '-p', UART_TEST.name, '-v'],
                   env={**env, 'ORCA_GENI_UART_TREE': str(src)}, stdout=log,
                   stderr=subprocess.STDOUT, check=True, timeout=60)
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
    command[1:1] = ["-I", kernel.TOPAZ_SMMU[0].parent]
    command[-1] = test
    subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
    subprocess.run([test], env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=10)
    overlay = out / "topaz-storage-test.dtbo"
    subprocess.run([out / "scripts/dtc/dtc", "-I", "dts", "-O", "dtb", "-o", overlay,
                    kernel.DEVICE / "drivers/firmware/qcom/topaz-ufs.dtso"],
                   env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=30)
    test = out / "topaz-storage-overlay-test"
    names = (*names, "fdt_overlay", "fdt_strerror", "fdt_addresses")
    command = ["gcc", "-std=c11", "-O2", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror",
               "-I", library, "-I", kernel.BOOTFB[0].parent, STORAGE_TEST,
               *(library / (name + ".c") for name in names), "-o", test]
    subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
    subprocess.run([test, overlay], env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=10)
    fixture = out / "topaz-gpu-test.dtb"
    # Preserve the downstream kgsl-smmu@0x59a0000 path in the test fixture.
    subprocess.run([out / "scripts/dtc/dtc", "-@", "-Wno-unit_address_format", "-I", "dts", "-O", "dtb", "-o", fixture, GPU_FIXTURE],
                   env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=30)
    test = out / "topaz-gpu-fdt-test"
    command[command.index(STORAGE_TEST)] = GPU_TEST
    command[-1] = test
    subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
    subprocess.run([test, fixture, out / "drivers/firmware/qcom/topaz-adreno.dtbo"],
                   env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=10)
    fixture = out / "topaz-radio-test.dtb"
    preprocessed = out / "topaz-radio-test.dts"
    subprocess.run(["clang", "-E", "-P", "-nostdinc", "-undef", "-D__DTS__",
                    "-x", "assembler-with-cpp", "-I", src / "include",
                    RADIO_FIXTURE, "-o", preprocessed],
                   env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=30)
    subprocess.run([out / "scripts/dtc/dtc", "-@", "-Wno-unit_address_format",
                    "-I", "dts", "-O", "dtb", "-o", fixture, preprocessed],
                   env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=30)
    source_index = command.index(GPU_TEST)
    for source, name, arguments in (
            (RADIO_TEST, "radio", [fixture, out / "drivers/firmware/qcom/topaz-radio.dtbo"]),
            (AUDIO_TEST, "audio", [out / "drivers/firmware/qcom/topaz-audio.dtbo"])):
        command[source_index] = source
        command[-1] = out / ("topaz-" + name + "-fdt-test")
        subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
        subprocess.run([command[-1], *arguments], env=env, stdout=log, stderr=subprocess.STDOUT,
                       check=True, timeout=120)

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
