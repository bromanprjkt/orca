"""Build a standalone Topaz entry probe. Never opens USB or installs an image."""

import argparse
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

import arm64_probe
from alpine_sysroot import require
import kernel
import topaz_kernel

ROOT = kernel.ROOT
SOURCE = ROOT / "device/xiaomi/redmi-note-12-4g/boot/probe"
LOCK = ROOT / "build/kernel/topaz-probe.json"
SOURCES = {*topaz_kernel.SOURCES, LOCK, Path(__file__).resolve(),
           ROOT / "LICENSES/BSD-2-Clause", ROOT / "LICENSES/GPL-2.0",
           ROOT / "tests/kernel/topaz_probe_fdt_test.c",
           ROOT / "tests/kernel/topaz_probe_string_test.c",
           *(p for p in SOURCE.rglob("*") if p.is_file())}
LIMIT = 256 * 1024
FILES = {"Image", "probe.elf", "boot-probe.img", "build.log", "manifest.json",
         "boot-probe-reference.img", "COPYING", "libfdt-license.txt", "SHA256SUMS"}


def image_from_elf(data):
    require(len(data) >= 64 and data[:7] == b"\x7fELF\x02\x01\x01", "expected ELF64 little-endian")
    kind, machine = struct.unpack_from("<HH", data, 16)
    entry, offset = struct.unpack_from("<QQ", data, 24)
    size, count = struct.unpack_from("<HH", data, 54)
    require(kind == 2 and machine == 183 and entry == 0 and size == 56 and 0 < count <= 16
            and struct.unpack_from("<I", data, 20)[0] == 1
            and struct.unpack_from("<H", data, 52)[0] == 64
            and offset >= 64 and offset + size * count <= len(data), "invalid probe ELF header")
    ranges, loads = [], []
    for i in range(count):
        ptype, _, start, va, pa, files, memory, _ = struct.unpack_from("<II6Q", data, offset + i * size)
        require(ptype not in (2, 3), "dynamic probe ELF is forbidden")
        if ptype != 1:
            continue
        require(va == pa and 0 < memory <= LIMIT and files <= memory and pa + memory <= LIMIT
                and start + files <= len(data), "invalid probe load segment")
        require(all(pa + memory <= a or pa >= b for a, b in ranges), "overlapping probe segments")
        ranges.append((pa, pa + memory))
        loads.append((pa, data[start:start + files]))
    require(ranges and min(a for a, _ in ranges) == 0, "missing probe entry segment")
    image = bytearray(max(b for _, b in ranges))
    for start, content in loads:
        image[start:start + len(content)] = content
    check_image(image)
    return bytes(image)


def check_image(data):
    require(64 <= len(data) <= LIMIT and data[56:60] == b"ARMd", "invalid probe ARM64 header")
    offset, memory, flags = struct.unpack_from("<QQQ", data, 8)
    instruction, reserved = struct.unpack_from("<II", data)
    branch = (instruction & 0x03ffffff) * 4
    require(instruction & 0xfc000000 == 0x14000000 and 64 <= branch < len(data) and reserved == 0
            and offset == 0 and memory == len(data) and flags == 10 and not any(data[32:56])
            and not any(data[60:64]), "invalid probe size or flags")
    return dict(bytes=len(data), sha256=arm64_probe.sha256(data), memory_bytes=memory)


def upstream(linux, work):
    spec = json.loads(LOCK.read_text())
    require(spec["linux_commit"] == kernel.SPEC["linux"]["commit"], "different libfdt revision")
    library = work / "libfdt"
    library.mkdir()
    for relative, digest in spec["sha256"].items():
        source = linux / relative
        require(source.is_file() and kernel.digest(source) == digest, f"unrecognized libfdt input {relative}")
        shutil.copyfile(source, library / source.name)
    return library


def build(dest, linux, profile):
    require(not dest.exists(), "use a new output directory")
    source_hash = arm64_probe.digest_files(ROOT, SOURCES)
    pins = json.loads(arm64_probe.LOCK.read_text())["profiles"][profile]
    with tempfile.TemporaryDirectory(prefix="orca-topaz-probe-") as temporary:
        work = Path(temporary)
        library = upstream(linux, work)
        clang, linker, versions = arm64_probe.tools(pins, work)
        stage = work / "artifact"
        stage.mkdir()
        objects = []
        flags = [clang, "--no-default-config", "--target=aarch64-none-elf", "-ffreestanding",
                 "-fno-builtin", "-fno-stack-protector", "-fno-pic", "-fno-ident", "-Os",
                 "-mgeneral-regs-only", "-mstrict-align", "-ffunction-sections", "-fdata-sections",
                 "-Wall", "-Wextra", "-Werror", "-nostdlib",
                 "-I", SOURCE / "include", "-I", library, "-I", kernel.BOOTFB[0].parent]
        with (stage / "build.log").open("x") as log:
            check_native(library, work, log)
            for source in (SOURCE / "start.S", SOURCE / "probe.c", SOURCE / "string.c",
                           library / "fdt.c", library / "fdt_ro.c"):
                obj = work / (source.stem + ".o")
                subprocess.run([*flags, "-c", source, "-o", obj], check=True, stdout=log, stderr=subprocess.STDOUT)
                relocations = subprocess.check_output(["readelf", "-rW", obj], text=True)
                require(source.suffix == ".S" or not re.search(r"R_AARCH64_(?:ABS(?:16|32|64)|GLOB_DAT|JUMP_SLOT)",
                        relocations), "absolute address in position-independent probe")
                log.write(relocations)
                objects.append(obj)
            elf = stage / "probe.elf"
            subprocess.run([linker, "-m", "aarch64elf", "-static", "--gc-sections",
                            "--build-id=none", "-T", SOURCE / "probe.ld", *objects, "-o", elf],
                           check=True, stdout=log, stderr=subprocess.STDOUT)
            report = subprocess.check_output(["readelf", "-hW", "-lW", "-rW", elf], text=True)
            require("R_AARCH64_" not in report, "unresolved probe relocation")
            log.write(report)
        image = stage / "Image"
        image.write_bytes(image_from_elf(elf.read_bytes()))
        topaz_kernel.package(image, stage / "boot-probe.img")
        reference_version = json.loads(LOCK.read_text())["reference_boot_os_version"]
        topaz_kernel.package(image, stage / "boot-probe-reference.img", os_version=reference_version)
        shutil.copyfile(ROOT / "LICENSES/GPL-2.0", stage / "COPYING")
        notices = json.loads(LOCK.read_text())["copyright_notices"]
        copyright = "libfdt from Linux " + kernel.SPEC["linux"]["commit"] + "\n" + "\n".join(notices) + "\n"
        (stage / "libfdt-license.txt").write_text(copyright + (library / "BSD-2-Clause").read_text())
        require(arm64_probe.digest_files(ROOT, SOURCES) == source_hash, "probe sources changed during build")
        info = dict(project="ORCA", profile="topaz-boot-probe", toolchain=profile, tools=versions,
                    source_sha256=source_hash, image=check_image(image.read_bytes()),
                    boot_sha256=kernel.digest(stage / "boot-probe.img"), implementation="IMPLEMENTED",
                    reference_boot_sha256=kernel.digest(stage / "boot-probe-reference.img"),
                    verification="COMPILED", device="NOT_TESTED", kernel="NOT_INCLUDED",
                    native_tests="PASSED",
                    storage_access="NONE", slot_operations="NONE", framebuffer="DT_RESERVED_ONLY")
        (stage / "manifest.json").write_text(json.dumps(info, indent=2, sort_keys=True) + "\n")
        (stage / "SHA256SUMS").write_text(kernel.checksums(stage))
        verify(stage)
        shutil.copytree(stage, dest)


def verify(folder):
    require({p.name for p in folder.iterdir()} == FILES and all(p.is_file() and not p.is_symlink()
            and 0 < p.stat().st_size <= 1024 ** 2 for p in folder.iterdir()), "unsafe probe bundle")
    require((folder / "SHA256SUMS").read_text() == kernel.checksums(folder), "probe checksums failed")
    info = json.loads((folder / "manifest.json").read_text())
    require(info["project"] == "ORCA" and info["profile"] == "topaz-boot-probe"
            and info["source_sha256"] == arm64_probe.digest_files(ROOT, SOURCES)
            and info["image"] == check_image((folder / "Image").read_bytes())
            and info["boot_sha256"] == kernel.digest(folder / "boot-probe.img")
            and info["reference_boot_sha256"] == kernel.digest(folder / "boot-probe-reference.img")
            and info["implementation"] == "IMPLEMENTED" and info["verification"] == "COMPILED"
            and info["device"] == "NOT_TESTED" and info["kernel"] == "NOT_INCLUDED"
            and info["native_tests"] == "PASSED"
            and info["storage_access"] == info["slot_operations"] == "NONE"
            and info["framebuffer"] == "DT_RESERVED_ONLY", "wrong probe inputs or status")
    pins = json.loads(arm64_probe.LOCK.read_text())["profiles"][info["toolchain"]]
    require(all(info["tools"][key]["sha256"] == pins[key + "_sha256"] for key in ("clang", "lld")),
            "unexpected probe toolchain")
    require((folder / "Image").read_bytes() == image_from_elf((folder / "probe.elf").read_bytes()),
            "probe ELF and Image differ")
    license_text = (ROOT / "LICENSES/BSD-2-Clause").read_text()
    spec = json.loads(LOCK.read_text())
    expected = "libfdt from Linux " + spec["linux_commit"] + "\n" + "\n".join(spec["copyright_notices"]) + "\n"
    require((folder / "libfdt-license.txt").read_text() == expected + license_text
            and (folder / "COPYING").read_bytes() == (ROOT / "LICENSES/GPL-2.0").read_bytes(),
            "different probe license notices")
    topaz_kernel.verify_boot(folder / "Image", folder / "boot-probe.img")
    topaz_kernel.verify_boot(folder / "Image", folder / "boot-probe-reference.img",
                             os_version=spec["reference_boot_os_version"])
    return info["image"]["sha256"]


def check_native(library, work, log):
    names = ("fdt", "fdt_ro", "fdt_rw", "fdt_wip", "fdt_sw", "fdt_empty_tree")
    test = work / "fdt-test"
    command = ["gcc", "-std=c11", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror",
               "-I", library, "-I", SOURCE, "-I", kernel.BOOTFB[0].parent,
               ROOT / "tests/kernel/topaz_probe_fdt_test.c",
               *(library / (name + ".c") for name in names), "-o", test]
    subprocess.run(command, check=True, stdout=log, stderr=subprocess.STDOUT, timeout=60)
    subprocess.run([test], check=True, stdout=log, stderr=subprocess.STDOUT, timeout=10)
    test = work / "string-test"
    functions = ("memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "strnlen", "strchr", "strrchr")
    command = ["gcc", "-std=c11", "-D_DEFAULT_SOURCE", "-ffreestanding", "-fno-builtin",
               "-Wall", "-Wextra", "-Werror", *("-D" + f + "=probe_" + f for f in functions),
               ROOT / "tests/kernel/topaz_probe_string_test.c", SOURCE / "string.c", "-o", test]
    subprocess.run(command, check=True, stdout=log, stderr=subprocess.STDOUT, timeout=60)
    subprocess.run([test], check=True, stdout=log, stderr=subprocess.STDOUT, timeout=10)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--linux", type=Path, help="local pinned Linux source tree for libfdt")
    parser.add_argument("--profile", choices=("arch", "ubuntu-24.04"), default="ubuntu-24.04")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if not args.verify:
        if not args.linux:
            parser.error("--linux is required for a build")
        build(args.directory, args.linux, args.profile)
    print(verify(args.directory), "probe compiled, kernel NOT_INCLUDED, device NOT_TESTED")
