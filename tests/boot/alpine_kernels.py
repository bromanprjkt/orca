"""Inspect pinned Alpine kernels and optionally run the existing ARM64 serial cycle with linux-lts."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
import tarfile
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "scripts/build"), str(ROOT / "scripts/validation")]
from alpine_sysroot import require, sha256
from arm64_probe import digest_files
from kernel_config import report
from virt_boot import CONFIG, SOURCES, initramfs, run_cycle, verify

LTS = Path(__file__).resolve().with_name("lts.json")
VIRT = json.loads(CONFIG.read_text())
INPUTS = [*SOURCES, LTS, Path(__file__).resolve(), ROOT / "scripts/validation/kernel_config.py",
          ROOT / "scripts/build/arm64_probe.py", ROOT / "scripts/build/rootfs.py",
          ROOT / "scripts/build/alpine_sysroot.py"]


def inspect(path, pin, flavor):
    with path.open("rb") as file:
        require(hashlib.file_digest(file, "sha256").hexdigest() == pin["sha256"], "wrong Alpine kernel package")
        file.seek(0)
        with tarfile.open(fileobj=file, mode="r:gz", ignore_zeros=True) as tar:
            config, image = None, None
            boards = []
            for entry in tar:
                if not entry.isfile():
                    continue
                if entry.name.startswith(f"boot/dtbs-{flavor}/qcom/") and entry.name.endswith(".dtb"):
                    boards.append(Path(entry.name).name)
                elif entry.name == f"boot/config-7.3.11-0-{flavor}":
                    config = tar.extractfile(entry).read()
                elif entry.name == f"boot/vmlinuz-{flavor}":
                    blob = tar.extractfile(entry).read()
                    require(blob[4:8] == b"zimg" and blob[24:28] == b"gzip", "unknown zboot format")
                    offset, size = struct.unpack_from("<II", blob, 8)
                    image = zlib.decompress(blob[offset:offset + size], 31)
    require(config and boards and image and image[56:60] == b"ARMd", "missing ARM64 package content")
    require(sha256(image) == pin["image_sha256"], "different kernel Image")
    return {"package": pin, "config": report(config), "qcom_dtbs": len(boards),
            "filename_matches": sorted(b for b in boards if re.search("topaz|tapas|khaje|sm6225", b, re.I))}, image


def boot(rootfs, qemu, image, output, source):
    require(os.geteuid() != 0 and sha256(qemu.read_bytes()) == VIRT["qemu"]["binary_sha256"],
            "expected unprivileged user and pinned QEMU")
    verify(rootfs)
    base = json.loads((rootfs / "manifest.json").read_text())
    args = ["-machine", "virt,accel=tcg", "-cpu", "cortex-a53", "-m", "192M", "-smp", "1",
            "-nodefaults", "-nic", "none", "-display", "none", "-monitor", "none", "-serial", "stdio",
            "-kernel", "Image", "-initrd", "initramfs.cpio.gz", "-append", "console=ttyAMA0 panic=1 -- orca_test=virt"]
    with tempfile.TemporaryDirectory(prefix="orca-lts-") as tmp:
        work = Path(tmp)
        (work / "Image").write_bytes(image)
        archive = work / "initramfs.cpio.gz"
        with archive.open("xb") as file:
            initramfs(rootfs, file)
        log = run_cycle([str(qemu.resolve()), *args], work)
        require(log.count("Linux version 7.3.11-0-lts ") == 2, "wrong kernel release in guest")
        (output / "console.log").write_text(log)
        return {"build_id": base["build_id"] + "-lts-" + source[:12], "source_sha256": source,
                "revision": base["revision"], "rootfs_sha256": base["rootfs_sha256"],
                "initramfs_sha256": sha256(archive.read_bytes()), "qemu": VIRT["qemu"], "args": args,
                "verification": "EMULATOR_TESTED", "actions": ["reboot", "poweroff"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("virt", type=Path, help="local linux-virt APK")
    parser.add_argument("lts", type=Path, help="local linux-lts APK")
    parser.add_argument("output", type=Path, help="new report directory")
    parser.add_argument("--boot-lts", nargs=2, type=Path, metavar=("ROOTFS", "QEMU"))
    args = parser.parse_args()
    args.output.mkdir(parents=True)
    source = digest_files(ROOT, INPUTS)
    virtual = inspect(args.virt, VIRT["kernel"], "virt")[0]
    lts, image = inspect(args.lts, json.loads(LTS.read_text()), "lts")
    result = {"project": "ORCA", "target": "aarch64", "device": "NOT_TESTED", "source_sha256": source,
              "implementation": "IMPLEMENTED", "verification": "INTEGRATION_TESTED", "virt": virtual, "lts": lts}
    if args.boot_lts:
        result["lts_boot"] = boot(*args.boot_lts, image, args.output, source)
    (args.output / "manifest.json").write_text(json.dumps(result, sort_keys=True, indent=2) + "\n")
    checks = [f"{sha256(f.read_bytes())}  {f.name}\n" for f in sorted(args.output.iterdir())]
    (args.output / "SHA256SUMS").write_text("".join(checks))
    print("Report saved to", args.output)
