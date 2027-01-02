"""Compile ORCA profiles against a pinned Linux release on the manual Ubuntu runner."""

import argparse
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zlib

from source_tools import require, retryable_download_error, sha256
from toolchain import LOCK, ROOT, digest_files, tools

sys.path.insert(0, str(ROOT / "scripts/validation"))
from kernel_config import parse_config, report

KERNEL = ROOT / "build/kernel"
REFERENCE = KERNEL / "virt-reference.json"
PACKAGES = KERNEL / "ubuntu-24.04.json"
WORKFLOW = ROOT / ".github/workflows/build-kernel.yml"
SPEC = json.loads((KERNEL / "linux.json").read_text())
BOARDS = {"topaz": SPEC["board_probe"], "tapas": SPEC["tapas_board_probe"]}
PROFILES = ("virt", *BOARDS)
DEVICE = ROOT / "device/xiaomi/redmi-note-12-4g/kernel"
TREE = DEVICE.parent / "device-tree"
GAUGE = [DEVICE / "drivers/power/supply" / f
         for f in ("sm5602_data.h", "sm5602_battery.c", "topaz_bq2589x.c", "topaz_bq2589x_data.h")]
CLOCKS = [DEVICE / "drivers/clk/qcom/gcc-khaje.c", DEVICE / "include/dt-bindings/clock/qcom,gcc-khaje.h"]
GPU_CLOCKS = [DEVICE / "drivers/clk/qcom/gpucc-khaje.c",
              DEVICE / "include/dt-bindings/clock/qcom,gpucc-khaje.h"]
RPM_POWER = [DEVICE / "include/dt-bindings/power/qcom,sm6225-rpmpd.h"]
USB_PHY = [DEVICE / "drivers/phy/qualcomm/phy-qcom-snps-femto-v2-tuning.h"]
UFS_PHY = [DEVICE / "drivers/phy/qualcomm/phy-qcom-qmp-ufs-khaje.h"]
FINGERPRINT_IRQ = [DEVICE / "drivers/misc/topaz-fingerprint-irq.c"]
TOUCH = [DEVICE / "drivers/input/touchscreen" / name for name in ("topaz-fts.c", "topaz-fts-report.h")]
BOOTFB = [DEVICE / "drivers/firmware/qcom" / name for name in ("topaz-bootfb.c", "topaz-bootfb-fdt.h")]
TOPAZ_INPUT = [DEVICE / "drivers/firmware/qcom" / name
               for name in ("topaz-input.c", "topaz-input-fdt.h", "topaz-keys-fdt.h", "topaz-ufs-fdt.h",
                            "topaz-cpu-fdt.h", "topaz-pmic-fdt.h", "topaz-fdt-log.h")]
TOPAZ_USB = [DEVICE / "drivers/firmware/qcom" / name for name in ("topaz-usb.c", "topaz-usb-fdt.h")]
TOPAZ_GPU = [DEVICE / "drivers/firmware/qcom" / name
             for name in ("topaz-gpu.c", "topaz-gpu-fdt.h", "topaz-adreno.dtso")]
MDT_ELF64 = [DEVICE / "include/linux/soc/qcom/mdt-elf64.h",
             DEVICE / "drivers/soc/qcom/mdt-loader-elf64.h"]
TOPAZ_RADIO = [DEVICE / "drivers/firmware/qcom" / name
               for name in ("topaz-radio.c", "topaz-radio-fdt.h", "topaz-radio.dtso")]
TOPAZ_AUDIO = [DEVICE / "drivers/firmware/qcom" / name
               for name in ("topaz-audio.c", "topaz-audio-fdt.h", "topaz-audio.dtso")]
AUDIO_POWER = [DEVICE / "include/dt-bindings/power/qcom,sm6225-audio-rpmpd.h"]
TOPAZ_STORAGE = [DEVICE / "drivers/interconnect/qcom/khaje.c",
                 *(DEVICE / "drivers/firmware/qcom" / name
                   for name in ("topaz-storage.c", "topaz-storage-fdt.h", "topaz-storage-log.h", "topaz-ufs.dtso"))]
TOPAZ_SMMU = [DEVICE / "drivers/iommu/arm/arm-smmu/topaz-smmu.h"]
PORTS = {"fuel_gauge": (GAUGE, "sm5602.patch"), "qup_clocks": (CLOCKS, "gcc-khaje.patch"),
         "gpu_clocks": (GPU_CLOCKS, "gpucc-khaje.patch"),
         "adreno_khaje": ((), "adreno-khaje.patch"),
         "ufs_phy": (UFS_PHY, "ufs-khaje.patch"), "rpm": ((), "rpm-khaje.patch"),
         "rpm_power": (RPM_POWER, "rpmpd-khaje.patch"),
         "fingerprint_irq": (FINGERPRINT_IRQ, "fingerprint.patch"), "topaz_fts": (TOUCH, "topaz-fts.patch"),
         "boot_display": (BOOTFB, "topaz-bootfb.patch"),
         "topaz_input": (TOPAZ_INPUT, "topaz-input.patch"),
         "topaz_usb": (TOPAZ_USB, "topaz-usb.patch"),
         "topaz_gpu": (TOPAZ_GPU, "topaz-gpu.patch"),
         "topaz_storage": (TOPAZ_STORAGE, "topaz-storage.patch"),
         "topaz_smmu": (TOPAZ_SMMU, "topaz-smmu.patch"),
         "usb_phy": (USB_PHY, "usb-phy-khaje.patch"),
         "mdt_elf64": (MDT_ELF64, "mdt-elf64-khaje.patch"),
         "ath10k_khaje": ((), "ath10k-khaje.patch"),
         "topaz_radio": (TOPAZ_RADIO, "topaz-radio.patch"),
         "topaz_uart": ((), "topaz-geni-uart.patch"),
         "topaz_audio": (TOPAZ_AUDIO, "topaz-audio.patch"),
         "audio_pas": (AUDIO_POWER, "audio-pas-khaje.patch")}
SOURCES = [LOCK, WORKFLOW, Path(__file__).resolve(), ROOT / "scripts/build/source_tools.py",
           ROOT / "scripts/build/toolchain.py", ROOT / "scripts/validation/kernel_config.py",
           PACKAGES, KERNEL / "linux.json", KERNEL / "khaje.patch",
           *(file for files, _ in PORTS.values() for file in files),
           *(KERNEL / patch for _, patch in PORTS.values()),
           KERNEL / "common.config", KERNEL / "khaje.config", TREE / "khaje.dtsi", TREE / "khaje-gpu.dtsi",
           TREE / "redmi-note-12-4g.dtsi", *(TREE / board["source"] for board in BOARDS.values()),
           *(KERNEL / (profile + ".config") for profile in PROFILES)]


def digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def objects_for(profile):
    require(profile in PROFILES, "unknown ORCA kernel profile")
    if profile in BOARDS:
        return {**SPEC["objects"]["khaje"], **SPEC["objects"].get(profile, {})}
    return SPEC["objects"][profile]


def object_targets(profile):
    targets = {path: option for option, path in objects_for(profile).items()}
    if profile in BOARDS:
        for option, paths in SPEC.get("additional_objects", {}).get("khaje", {}).items():
            require(option in objects_for(profile), "additional object has no built-in driver")
            for path in paths:
                require(path not in targets, "duplicate driver object")
                targets[path] = option
    return targets


def inputs(profile):
    require(profile in PROFILES, "unknown ORCA kernel profile")
    parts = ["common"] + (["khaje"] if profile in BOARDS else []) + [profile]
    return "".join((KERNEL / (part + ".config")).read_text() for part in parts)


def board_dtb(profile):
    return f"{profile}-probe.dtb"


def check_config(target, profile):
    expected = parse_config(inputs(profile))
    actual = parse_config(target.read_text())
    require(all(expected[k] == "y" for k in objects_for(profile)), "driver not requested as built-in")
    expected.update(ARM64="y", ARM_PSCI_FW="y", ARM_GIC="y", SECCOMP="y")
    missing = {k: actual.get(k, "UNKNOWN") for k, v in expected.items() if actual.get(k) != v}
    require(not missing, f"Kconfig rejected ORCA settings: {missing}")
    return report(target.read_bytes())


def download(item, path, maximum=None):
    require(item["url"].startswith("https://"), "HTTPS required")
    require(not path.exists() and not path.is_symlink(), "download destination already exists")
    for attempt in range(3):
        temporary = None
        try:
            with tempfile.NamedTemporaryFile(dir=path.parent, prefix=path.name + ".",
                                             suffix=".part", delete=False) as out:
                temporary = Path(out.name)
                with urllib.request.urlopen(item["url"], timeout=180) as response:
                    require(response.url.startswith("https://"), "insecure source redirect")
                    size = 0
                    while chunk := response.read(1024 * 1024):
                        size += len(chunk)
                        require(maximum is None or size <= maximum, "download exceeds size limit")
                        out.write(chunk)
            require(digest(temporary) == item["sha256"], f"checksum mismatch for {path.name}")
            # Publish only complete, verified bytes and never replace an existing file.
            os.link(temporary, path)
            return
        except (urllib.error.URLError, TimeoutError, ConnectionError, http.client.IncompleteRead) as error:
            retry = retryable_download_error(error)
            if isinstance(error, urllib.error.HTTPError):
                error.close()
            if attempt == 2 or not retry:
                raise
            time.sleep(attempt + 1)
        finally:
            if temporary is not None:
                temporary.unlink()


def apply_pinctrl(src, source):
    info = SPEC["pin_controller"]
    require(digest(source) == info["sha256"], "unexpected Khaje pin table")
    dest = src / "drivers/pinctrl/qcom/pinctrl-khaje.c"
    with dest.open("xb") as out:
        out.write(source.read_bytes())
    subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", KERNEL / "khaje.patch"],
                   cwd=src, timeout=30, check=True)
    for name, expected in info["patched_sha256"].items():
        require(digest(src / name) == expected, f"unexpected patch output for {name}")


def apply_ports(src):
    for name, (files, patch) in PORTS.items():
        for path, expected in SPEC[name].get("input_sha256", {}).items():
            require(digest(src / path) == expected, f"unexpected {name} patch input for {path}")
        for file in files:
            path = src / file.relative_to(DEVICE)
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("xb") as target:
                target.write(file.read_bytes())
        subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", KERNEL / patch],
                       cwd=src, timeout=30, check=True)
        for path, expected in SPEC[name]["patched_sha256"].items():
            require(digest(src / path) == expected, f"unexpected {name} patch output for {path}")


def prepare(work, profile):
    base = SPEC["linux"]
    archive = work / "linux.tar.xz"
    download(base, archive)
    subprocess.run(["tar", "--no-same-owner", "-xf", archive], cwd=work, check=True, timeout=420)
    src = work / ("linux-" + base["version"])
    if profile in BOARDS:
        table = work / "pinctrl-khaje.c"
        download(SPEC["pin_controller"], table)
        apply_pinctrl(src, table)
        apply_ports(src)
    return src


def check_board(src, out, env, log, profile):
    spec = BOARDS[profile]
    preprocessed, binary = out / f"{profile}.pp", out / board_dtb(profile)
    commands = [
        ["clang", "-E", "-P", "-nostdinc", "-undef", "-D__DTS__", "-x", "assembler-with-cpp",
         "-I", src / "include", "-I", DEVICE / "include", "-I", src / "arch/arm64/boot/dts/qcom",
         TREE / spec["source"], "-o", preprocessed],
        [out / "scripts/dtc/dtc", "-@", "-I", "dts", "-O", "dtb", "-o", binary, preprocessed],
    ]
    for command in commands:
        print(*command, file=log, flush=True)
        proc = subprocess.run(command, env=env, capture_output=True, timeout=60, text=True)
        print(proc.stdout, proc.stderr, file=log, flush=True)
        require(proc.returncode == 0 and not proc.stderr.strip(), f"{profile} DT diagnostics, see build.log")
    require(digest(binary) == spec["dtb_sha256"], f"unexpected compiled {profile} tree")
    return spec


def toolchain(work):
    profile = json.loads(LOCK.read_text())["profiles"]["ubuntu-24.04"]
    clang, linker, versions = tools(profile, work)
    prefix = work / "packages"
    for name, pkg in json.loads(PACKAGES.read_text()).items():
        path = work / (name + ".deb")
        download(pkg, path, maximum=32 * 1024 * 1024)
        subprocess.run(["dpkg-deb", "-x", path, prefix], check=True)
    binaries = prefix / "usr/lib/llvm-18/bin"
    for name, source in (("clang", clang), ("clang++", clang), ("ld.lld", linker)):
        (binaries / name).symlink_to(source)
    env = {"PATH": f"{binaries}:{prefix}/usr/bin:/usr/bin:/bin", "HOME": str(work), "LC_ALL": "C",
           "KBUILD_BUILD_USER": "orca", "KBUILD_BUILD_HOST": "actions", "KBUILD_BUILD_VERSION": "1"}
    for tool in ("bc", "patch", "make", "gcc", "flex", "bison", "llvm-nm", "llvm-objcopy", "llvm-dis",
                 "llvm-ar", "llvm-strip", "llvm-readelf", "llvm-objdump", "llvm-link", "openssl"):
        flag = "version" if tool == "openssl" else "--version"
        versions[tool] = subprocess.check_output([tool, flag], env=env, text=True).splitlines()[0]
    return env, versions


def check_object(path, env):
    # Kbuild may emit ThinLTO bitcode until the final link.
    with path.open("rb") as file:
        header = file.read(20)
    if header.startswith(b"BC\xc0\xde"):
        ir = subprocess.check_output(["llvm-dis", path, "-o", "-"], env=env, timeout=60)
        require(b'target triple = "aarch64-' in ir, f"wrong bitcode target in {path}")
    else:
        check_elf(header, (1,))
    symbols = subprocess.check_output(["llvm-nm", "--defined-only", path], env=env, timeout=60)
    require(symbols.strip(), f"empty object {path}")
    if path.name in ("sm5602_battery.o", "topaz_bq2589x.o"):
        refs = subprocess.check_output(["llvm-nm", "--undefined-only", path], env=env, timeout=60)
        bus = {line.split()[-1] for line in refs.splitlines() if b"i2c_" in line}
        read = b"i2c_smbus_read_word_data" if path.name == "sm5602_battery.o" else b"i2c_smbus_read_byte_data"
        require(bus == {b"i2c_del_driver", b"i2c_register_driver", read}, f"unexpected bus operations for {path.name}")
    return digest(path)


def check_elf(header, kinds):
    require(header[:6] == b"\x7fELF\x02\x01" and int.from_bytes(header[16:18], "little") in kinds
            and header[18:20] == b"\xb7\0", "expected a little-endian AArch64 ELF")


def check_image(out):
    with (out / "vmlinux").open("rb") as file:
        # A relocatable ARM64 kernel uses ET_DYN. A fixed-address kernel uses ET_EXEC.
        check_elf(file.read(20), (2, 3))
    return image_info(out / "arch/arm64/boot/Image", (out / ".config").read_bytes())


def image_info(image, config):
    require(1024 * 1024 < image.stat().st_size <= 128 * 1024**2, "invalid kernel image size")
    data = image.read_bytes()
    require(data[56:60] == b"ARMd" and not data[24] & 1, "expected little-endian ARM64 Image")
    # Check the config that Kbuild actually linked into the raw Image.
    start = data.find(b"IKCFG_ST\x1f\x8b\x08")
    end = data.find(b"IKCFG_ED", start + 8)
    require(0 <= start < end and len(config) <= 2_000_000, "missing kernel config")
    inflater = zlib.decompressobj(31)
    try:
        embedded = inflater.decompress(data[start + 8:end], len(config) + 1)
    except zlib.error as exc:
        raise ValueError("corrupt embedded config") from exc
    require(inflater.eof and not inflater.unused_data and embedded == config, "Image/config mismatch")
    release = SPEC["linux"]["version"] + "-orca"
    require(b"Linux version " + release.encode() + b" " in data, "wrong release in Image")
    return {"sha256": hashlib.sha256(data).hexdigest(), "size": len(data)}


def checksums(directory):
    return "".join(f"{digest(path)}  {path.name}\n" for path in sorted(directory.iterdir())
                   if path.name != "SHA256SUMS")


def verify(directory, profile, image):
    return _verify(directory, profile, image, digest_files(ROOT, SOURCES))


def preview_reference(directory=None):
    """Allow one prior CI Image for local UI testing, never as evidence for a new build."""
    require(os.environ.get("GITHUB_ACTIONS") != "true", "reference Image is local only")
    pin = json.loads(REFERENCE.read_text())
    expected = pin["kernel"]
    for name in ("common.config", "virt.config"):
        require(digest(KERNEL / name) == pin["configs"][name], "different virt configuration")
    require(expected["release"] == SPEC["linux"]["version"] + "-orca", "different kernel release")
    if directory is not None:
        require(digest(directory / "SHA256SUMS") == pin["checksums_sha256"], "unrecognized reference artifact")
        info = _verify(directory, "virt", True, expected["source_sha256"])
        require(all(expected[k] == info[k] for k in ("revision", "build_id", "release")) and
                expected["image_sha256"] == info["image"]["sha256"], "wrong reference Image")
    return expected


def _verify(directory, profile, image, source_digest):
    require(profile in PROFILES, "unsupported kernel artifact")
    board = BOARDS.get(profile)
    names = {"build.log", "kernel.config", "manifest.json", "SHA256SUMS"}
    if image:
        names.add("Image")
    if board:
        names.add(board_dtb(profile))
    require({p.name for p in directory.iterdir()} == names, "wrong kernel file set")
    for p in directory.iterdir():
        limit = 128 * 1024**2 if p.name in ("Image", "build.log") else 2_000_000
        require(p.is_file() and not p.is_symlink() and 0 < p.stat().st_size <= limit, "unsafe kernel artifact")
    require(checksums(directory) == (directory / "SHA256SUMS").read_text(), "kernel checksum mismatch")
    info = json.loads((directory / "manifest.json").read_text())
    revision = info["revision"]
    require(re.fullmatch("[0-9a-f]{40}", revision) and
            re.fullmatch(rf"kernel-{revision[:12]}-[0-9]+-[0-9]+", info["build_id"]), "wrong kernel build ID")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        require(revision == os.environ["GITHUB_SHA"] and
                info["build_id"] == f"kernel-{revision[:12]}-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}",
                "wrong kernel CI run")
    require(info["project"] == "ORCA" and info["target"] == "aarch64" and info["profile"] == profile and
            info["kernel"] == SPEC["linux"] and info["release"] == SPEC["linux"]["version"] + "-orca" and
            info["pin_controller"] == (SPEC["pin_controller"] if profile in BOARDS else None) and
            all(info.get(port) == (SPEC[port] if board else None) for port in PORTS) and
            info["board_probe"] == board and
            info["source_sha256"] == source_digest, "wrong kernel profile or sources")
    if board:
        require(digest(directory / board_dtb(profile)) == board["dtb_sha256"], "wrong board probe DTB")
    require(info["implementation"] == "IN_PROGRESS" and info["verification"] == "COMPILED" and
            info["device"] == info["boot"] == "NOT_TESTED",
            "incorrect compile status")
    config = directory / "kernel.config"
    require(info["config"] == check_config(config, profile), "kernel configuration mismatch")
    require(set(info["objects"]) == set(object_targets(profile)) and
            all(re.fullmatch("[0-9a-f]{64}", v) for v in info["objects"].values()), "missing driver evidence")
    pins = json.loads(LOCK.read_text())["profiles"]["ubuntu-24.04"]
    for name in ("clang", "lld"):
        require(info["tools"][name]["sha256"] == pins[name + "_sha256"], "wrong toolchain")
    expected = image_info(directory / "Image", config.read_bytes()) if image else None
    require(info["image"] == expected, "wrong kernel Image")
    return info


def build(output, image, profile):
    requested = inputs(profile)
    targets = list(object_targets(profile))
    revision = os.environ.get("GITHUB_SHA", "")
    native_ci = (os.environ.get("GITHUB_ACTIONS") == "true"
                 and os.environ.get("GITHUB_WORKFLOW") == "ORCA native platform"
                 and os.environ.get("GITHUB_REF") == "refs/heads/main"
                 and os.environ.get("GITHUB_EVENT_NAME") == "push"
                 and profile == "virt")
    require((os.environ.get("GITHUB_EVENT_NAME") == "workflow_dispatch" or native_ci)
            and re.fullmatch("[0-9a-f]{40}", revision), "run in an authorized GitHub Actions build")
    output.mkdir(parents=True)
    source = digest_files(ROOT, SOURCES)
    with tempfile.TemporaryDirectory(prefix="orca-kernel-") as tmp:
        work = Path(tmp)
        require(shutil.disk_usage(work).free >= 8 * 1024 ** 3, "need at least 8 GiB of free workspace")
        env, versions = toolchain(work)
        src = prepare(work, profile)
        out = work / "build"
        out.mkdir()
        config = out / ".config"
        fragment = work / "requested.config"
        fragment.write_text(requested)
        make = ["make", "-j2", f"O={out}", "ARCH=arm64", "LLVM=1", "LLVM_IAS=1", "HOSTCC=gcc"]
        with (output / "build.log").open("x") as log:
            def run(*targets):
                print("Building", *targets, flush=True)
                print(*make, *targets, file=log, flush=True)
                subprocess.run([*make, *targets], cwd=src, env=env, check=True, stdout=log, stderr=subprocess.STDOUT)

            run(f"KCONFIG_ALLCONFIG={fragment}", "alldefconfig")
            evidence = check_config(config, profile)
            shutil.copyfile(config, output / "kernel.config")
            run(*targets)
            objects = {item: check_object(out / item, env) for item in targets}
            board = check_board(src, out, env, log, profile) if profile in BOARDS else None
            if board:
                shutil.copyfile(out / board_dtb(profile), output / board_dtb(profile))
            if image:
                run("Image")
                shutil.copyfile(out / "arch/arm64/boot/Image", output / "Image")
            release = (out / "include/config/kernel.release").read_text().strip()
            require(release == SPEC["linux"]["version"] + "-orca", "wrong kernel release")
            require(digest(config) == evidence["sha256"], "configuration changed during build")
        result = {"project": "ORCA", "target": "aarch64", "revision": revision, "source_sha256": source,
                  "build_id": f"kernel-{revision[:12]}-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}",
                  "kernel": SPEC["linux"], "release": release, "profile": profile,
                  "pin_controller": SPEC["pin_controller"] if profile in BOARDS else None,
                  **{port: SPEC[port] if profile in BOARDS else None for port in PORTS},
                  "board_probe": board,
                  "tools": versions, "config": evidence, "objects": objects,
                  "image": check_image(out) if image else None, "verification": "COMPILED",
                  "implementation": "IN_PROGRESS", "boot": "NOT_TESTED", "device": "NOT_TESTED",
                  "limitations": ["No boot test in compile stage", "Phone DT and power sequences are unverified"]}
        (output / "manifest.json").write_text(json.dumps(result, sort_keys=True, indent=2) + "\n")
        (output / "SHA256SUMS").write_text(checksums(output))
        verify(output, profile, image)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--target", choices=PROFILES, default="virt", help="ORCA kernel profile")
    parser.add_argument("--image", action="store_true", help="also compile vmlinux and the raw ARM64 kernel")
    parser.add_argument("--verify", action="store_true", help="only inspect an extracted artifact")
    args = parser.parse_args()
    if args.verify:
        print(verify(args.output, args.target, args.image)["build_id"], "checks passed")
    else:
        build(args.output, args.image, args.target)
