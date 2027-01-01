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

from alpine_sysroot import require
from arm64_probe import ROOT, digest_files
import kernel
import topaz_userdebug as session
import topaz_qt
from virt_boot import newc

BOOTFB_TEST = ROOT / "tests/kernel/topaz_bootfb_fdt_test.c"
INPUT_TEST = ROOT / "tests/kernel/topaz_input_fdt_test.c"
STORAGE_TEST = ROOT / "tests/kernel/topaz_storage_overlay_test.c"
GPU_TEST = ROOT / "tests/kernel/topaz_gpu_fdt_test.c"
GPU_FIXTURE = ROOT / "tests/kernel/topaz_gpu.dts"
RADIO_TEST = ROOT / "tests/kernel/topaz_radio_fdt_test.c"
RADIO_FIXTURE = ROOT / "tests/kernel/topaz_radio.dts"
AUDIO_TEST = ROOT / "tests/unit/topaz_audio_fdt_test.c"
BOOT_POLICY = ROOT / "build/kernel/topaz-boot.json"
SOURCES = {*kernel.SOURCES, *session.SOURCES, Path(__file__).resolve(), BOOTFB_TEST, INPUT_TEST, STORAGE_TEST,
           GPU_TEST, GPU_FIXTURE, RADIO_TEST, RADIO_FIXTURE, AUDIO_TEST,
           BOOT_POLICY,
           ROOT / "scripts/build/virt_boot.py"}
PAGE = 4096
BOOT_LIMIT = 128 * 1024 ** 2
HEADER = struct.Struct("<8s9I1536sI")
# AOSP boot_img_hdr_v4, system/tools/mkbootimg at 808ecd09666ffe0ff5800f02af693abce56eb395.
# A small, empty generic ramdisk preserves the v4 container layout. Linux ignores it.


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


def check_image(image, config):
    session.check_config(config)
    details = kernel.image_info(image, config.read_bytes())
    load_window(image)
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
    command[1:1] = ["-I", kernel.TOPAZ_SMMU[0].parent]
    command[-1] = test
    subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
    subprocess.run([test], env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=10)
    overlay = out / "topaz-storage-test.dtbo"
    subprocess.run([out / "scripts/dtc/dtc", "-@", "-I", "dts", "-O", "dtb", "-o", overlay,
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


def build_revision():
    revision = os.environ.get("GITHUB_SHA", "")
    require(os.environ.get("GITHUB_ACTIONS") == "true" and re.fullmatch("[0-9a-f]{40}", revision),
            "run the full kernel build in GitHub Actions")
    require(os.environ.get("GITHUB_REF") == "refs/heads/main", "expected the main branch")
    if os.environ.get("GITHUB_EVENT_NAME") == "workflow_dispatch":
        return revision
    require(os.environ.get("GITHUB_EVENT_NAME") == "push", "unexpected build event")
    event = Path(os.environ.get("GITHUB_EVENT_PATH", ""))
    require(event.is_file() and event.stat().st_size <= 1024 ** 2, "missing build request")
    payload = json.loads(event.read_text())
    message = str((payload.get("head_commit") or {}).get("message", "")).lower()
    requested = [name for name in ("console", "qt") if f"[build-topaz-{name}]" in message]
    require(payload.get("ref") == "refs/heads/main" and payload.get("after") == revision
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


def build(folder, userdata):
    revision = build_revision()
    if os.environ.get("GITHUB_EVENT_NAME") == "push":
        profile = "qt" if json.loads((userdata.parent / "manifest.json").read_text()).get("shell") else "console"
        event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_text())
        require(f"[build-topaz-{profile}]" in event["head_commit"]["message"].lower(),
                "userdebug does not match the requested Topaz session")
    folder.mkdir(parents=True)
    source = digest_files(ROOT, SOURCES)
    with tempfile.TemporaryDirectory(prefix="orca-topaz-kernel-") as tmp:
        work = Path(tmp)
        require(shutil.disk_usage(work).free >= 8 * 1024 ** 3, "insufficient build space")
        env, versions = kernel.toolchain(work)
        src = kernel.prepare(work, "topaz")
        out = work / "build"
        out.mkdir()
        make = ["make", "-j2", f"O={out}", "ARCH=arm64", "LLVM=1", "LLVM_IAS=1", "HOSTCC=gcc"]
        with (folder / "build.log").open("x") as log:
            for target in ([f"KCONFIG_ALLCONFIG={session.CONFIG}", "alldefconfig"], ["scripts_dtc"], ["Image"]):
                run_make([*make, *target], src, env, log)
                session.check_config(out / ".config")
                if target == ["scripts_dtc"]:
                    run_make([*make, *("drivers/firmware/qcom/topaz-" + name + ".dtbo.o"
                                      for name in ("adreno", "radio", "audio"))], src, env, log)
                    # Compile the reference wiring only. The lab container takes its DTB from ABL.
                    kernel.check_board(src, out, env, log, "topaz")
                    check_bootfb(src, out, env, log)
            for key in ("SCSI_UFS_QCOM", "PHY_QCOM_QMP_UFS", "ARM_SMMU",
                        "TOUCHSCREEN_TOPAZ_FTS", "I2C_QCOM_GENI", "DRM_SIMPLEDRM",
                        "SM_GPUCC_6225", "QCOM_RPMPD", "DRM_MSM",
                        "QCOM_UBWC_CONFIG", "DEVFREQ_THERMAL",
                        "BATTERY_SM5602", "XIAOMI_TOPAZ_FINGERPRINT_IRQ", "ATH10K_SNOC",
                        "BT_QCOMSMD", "BT_HCIUART_QCA", "QCOM_Q6V5_PAS",
                        "SPMI_MSM_PMIC_ARB", "MFD_SPMI_PMIC", "POWER_RESET_QCOM_PON",
                        "PINCTRL_QCOM_SPMI_PMIC", "INPUT_PM8941_PWRKEY", "KEYBOARD_GPIO"):
                obj = kernel.objects_for("topaz")[key]
                print("Checked", obj, kernel.check_object(out / obj, env), file=log)
            for obj in ("drivers/scsi/sd.o", "fs/ext4/super.o", "block/early-lookup.o", "block/partitions/efi.o",
                        "drivers/ufs/core/ufshcd.o", "drivers/ufs/host/ufshcd-pltfrm.o",
                        "drivers/interconnect/qcom/khaje.o", "drivers/interconnect/qcom/icc-rpm.o",
                        "drivers/interconnect/qcom/icc-common.o", "drivers/interconnect/qcom/smd-rpm.o",
                        "drivers/firmware/qcom/topaz-storage.o", "drivers/firmware/qcom/topaz-ufs.dtbo.o",
                        "drivers/firmware/qcom/topaz-usb.o", "drivers/usb/dwc3/dwc3-qcom-legacy.o",
                        "drivers/phy/qualcomm/phy-qcom-snps-femto-v2.o",
                        "drivers/clk/qcom/clk-smd-rpm.o", "drivers/regulator/qcom_smd-regulator.o",
                        "drivers/rpmsg/qcom_glink_rpm.o", "drivers/soc/qcom/smd-rpm.o",
                        "drivers/iommu/arm/arm-smmu/arm-smmu-qcom.o",
                        "drivers/iommu/arm/arm-smmu/arm-smmu-impl.o",
                        "drivers/net/ipa/ipa_main.o", "drivers/net/ethernet/qualcomm/rmnet/rmnet_config.o",
                        "drivers/net/wwan/wwan_core.o", "drivers/net/wwan/rpmsg_wwan_ctrl.o",
                        "drivers/power/supply/topaz_bq2589x.o",
                        "net/qrtr/af_qrtr.o", "net/qrtr/smd.o", "drivers/rtc/rtc-pm8xxx.o",
                        "drivers/gpu/drm/msm/msm_gpu.o",
                        "drivers/gpu/drm/msm/adreno/a6xx_gpu.o", "drivers/gpu/drm/msm/adreno/a6xx_gmu.o",
                        "drivers/gpu/drm/msm/adreno/a6xx_catalog.o", "drivers/nvmem/qfprom.o",
                        "drivers/soc/qcom/mdt_loader.o", "drivers/firmware/qcom/qcom_pas.o",
                        "drivers/firmware/qcom/topaz-gpu.o", "drivers/firmware/qcom/topaz-adreno.dtbo.o",
                        "drivers/firmware/qcom/topaz-radio.o", "drivers/firmware/qcom/topaz-radio.dtbo.o",
                        "drivers/firmware/qcom/topaz-audio.o", "drivers/firmware/qcom/topaz-audio.dtbo.o"):
                print("Checked", obj, kernel.check_object(out / obj, env), file=log)
            obj = "drivers/firmware/qcom/topaz-bootfb.o"
            print("Checked", obj, kernel.check_object(out / obj, env), file=log)
            obj = "drivers/firmware/qcom/topaz-input.o"
            print("Checked", obj, kernel.check_object(out / obj, env), file=log)
        image = kernel.check_image(out)
        shutil.copyfile(out / ".config", folder / "kernel.config")
        shutil.copyfile(out / "arch/arm64/boot/Image", folder / "Image")
    info = dict(project="ORCA", profile="topaz-userdebug", revision=revision, source_sha256=source,
                build_id=f"topaz-{revision[:12]}-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}",
                target="aarch64", release=session.RELEASE, kernel=kernel.SPEC["linux"], tools=versions,
                userdata_sha256=kernel.digest(userdata), image=image, implementation="IN_PROGRESS",
                verification="COMPILED", device="NOT_TESTED", boot="NOT_TESTED")
    (folder / "manifest.json").write_text(json.dumps(info, indent=2, sort_keys=True) + "\n")
    (folder / "SHA256SUMS").write_text(kernel.checksums(folder))


def verify(folder, userdata):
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
    require(info["project"] == "ORCA" and info["profile"] == "topaz-userdebug" and info["target"] == "aarch64"
            and info["kernel"] == kernel.SPEC["linux"] and info["release"] == session.RELEASE
            and info["source_sha256"] == digest_files(ROOT, SOURCES) and info["userdata_sha256"] == kernel.digest(userdata)
            and info["implementation"] == "IN_PROGRESS" and info["verification"] == "COMPILED"
            and info["device"] == info["boot"] == "NOT_TESTED", "wrong kernel inputs or status")
    require(info["image"] == check_image(folder / "Image", folder / "kernel.config"), "wrong Image")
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
    parser.add_argument("userdebug", type=Path)
    parser.add_argument("kernel", type=Path)
    parser.add_argument("--verify", action="store_true", help="inspect an existing build")
    package_args = parser.add_mutually_exclusive_group()
    package_args.add_argument("--lab-v4", type=Path, help="wrap a verified kernel for offline format testing")
    package_args.add_argument("--boot-bundle", type=Path, help="create an unsigned boot v4 lab bundle")
    package_args.add_argument("--check-bundle", type=Path, help="verify a lab bundle against this kernel")
    clients = parser.add_mutually_exclusive_group()
    clients.add_argument("--shell", type=Path, help="matching phone runtime for a graphical userdebug")
    clients.add_argument("--qt-evidence", type=Path, help="matching offscreen test results from topaz_qt.py")
    args = parser.parse_args()
    if args.check_bundle and not args.verify:
        parser.error("--check-bundle requires --verify")
    qt = None
    if args.qt_evidence:
        qt = topaz_qt.verify(args.rootfs, args.userdebug, args.qt_evidence)
    else:
        session.verify(args.userdebug, session.inputs(args.rootfs, args.shell))
    userdata = args.userdebug / session.IMAGE
    if not args.verify:
        build(args.kernel, userdata)
    build_id = verify(args.kernel, userdata)
    check_origin(args.rootfs, args.kernel, qt)
    print(build_id, "checks passed")
    if args.lab_v4:
        package(args.kernel / "Image", args.lab_v4)
        print(kernel.digest(args.lab_v4), args.lab_v4, "unsigned lab image, device NOT_TESTED")
    if args.boot_bundle or args.check_bundle:
        report = bundle(args.kernel, args.userdebug, args.boot_bundle or args.check_bundle, check=bool(args.check_bundle))
        print(report["sha256"], report["session"], "unsigned lab image, device NOT_TESTED")
