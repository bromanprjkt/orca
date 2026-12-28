"""Boot the rootfs on QEMU virt in RAM. No host disks, networking or phone access."""

import argparse
import gzip
import io
import json
import os
from pathlib import Path
import re
import select
import shutil
import stat
import struct
import subprocess
import tarfile
import tempfile
import time
import urllib.request
import zlib

from alpine_sysroot import require, sha256
from arm64_probe import ROOT, digest_files
from rootfs import TAR, verify

CONFIG = ROOT / "tests/boot/virt.json"
GUEST = ROOT / "tests/boot/guest-check.sh"
INVENTORY = ROOT / "system/hardware/inventory.sh"
SOURCES = [CONFIG, GUEST, INVENTORY, Path(__file__).resolve()]
STEPS = ("Run /init as init process", "ORCA runlevel default", "ORCA started devfs",
         "ORCA started sysfs", "ORCA started hostname", "ORCA inventory OK", "ORCA loopback OK",
         "ORCA invalid hostname rejected", "ORCA service restart OK", "ORCA userspace OK",
         "ORCA awaiting action")
ACTIONS = (("reboot", "reboot: Restarting system"), ("poweroff", "reboot: Power down"))


def kernel_image(lock, local):
    if local:
        require(local.is_file() and local.stat().st_size < 50_000_000, "expected kernel package file")
        package = local.read_bytes()
    else:
        with urllib.request.urlopen(lock["url"], timeout=120) as response:
            require(response.url.startswith("https://"), "insecure kernel download")
            package = response.read(50_000_000)
    require(sha256(package) == lock["sha256"], "linux-virt package mismatch")
    with tarfile.open(fileobj=io.BytesIO(package), mode="r:gz", ignore_zeros=True) as tar:
        efi = tar.extractfile("boot/vmlinuz-virt").read()
    require(efi[4:8] == b"zimg" and efi[24:28] == b"gzip", "unexpected EFI zboot header")
    offset, size = struct.unpack_from("<II", efi, 8)
    image = zlib.decompress(efi[offset:offset + size], 31)
    require(image[56:60] == b"ARMd" and sha256(image) == lock["image_sha256"], "wrong ARM64 Image")
    return image


def newc(ino, name, mode, data=b"", gid=0):
    name = name.encode() + b"\0"
    fields = (ino, mode, 0, gid, 2 if stat.S_ISDIR(mode) else 1, 0, len(data), 0, 0, 0, 0, len(name), 0)
    header = b"070701" + b"".join(b"%08x" % value for value in fields) + name
    return header + bytes(-len(header) % 4) + data + bytes(-len(data) % 4)


def initramfs(rootfs, output):
    lock = json.loads((rootfs / "alpine.json").read_text())
    inventory = "".join(p + "\n" for p in sorted(lock["packages"]))
    with tarfile.open(rootfs / TAR, "r:") as tar, gzip.GzipFile(
            filename="", mode="wb", fileobj=output, mtime=0, compresslevel=2) as archive:
        for ino, entry in enumerate(tar, 1):
            if entry.isfile():
                mode, data = stat.S_IFREG, tar.extractfile(entry).read()
            elif entry.issym():
                mode, data = stat.S_IFLNK, entry.linkname.encode()
            else:
                require(entry.isdir(), "unexpected entry type")
                mode, data = stat.S_IFDIR, b""
            if entry.name == "etc/inittab":
                data += b"\n::once:/bin/sh /guest-check\n"
            archive.write(newc(ino, entry.name, mode | entry.mode, data, entry.gid))
        archive.write(newc(ino + 1, "init", stat.S_IFLNK | 0o777, b"sbin/init"))
        archive.write(newc(ino + 2, "guest-check", stat.S_IFREG | 0o600, GUEST.read_bytes()))
        archive.write(newc(ino + 3, "expected-packages", stat.S_IFREG | 0o600, inventory.encode()))
        archive.write(newc(ino + 4, "inventory", stat.S_IFREG | 0o600, INVENTORY.read_bytes()))
        archive.write(newc(0, "TRAILER!!!", 0))


def check_console(log):
    for failure in ("Kernel panic", "ERROR:", "Failed to", "Oops:", "segfault", "non existent service", "modprobe:", "guest check failed"):
        require(failure not in log, f"guest failure: {failure}")
    lines = re.sub(r"^\[\s*\d+\.\d+\] ", "", log, flags=re.MULTILINE).splitlines()
    events = [line for line in lines if line.startswith(("ORCA ", "reboot: ")) or line == STEPS[0]]
    expected = [event for action, result in ACTIONS for event in (*STEPS, f"ORCA {action}", result)]
    require(events == expected, f"unexpected boot sequence: {events}")


def run_cycle(command, work, timeout=900):
    """Keep the boot count on the host, with no persistent storage in the VM."""
    deadline = time.monotonic() + timeout
    data = bytearray()
    actions = iter(ACTIONS)
    with subprocess.Popen(command, cwd=work, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as vm:
        try:
            start = 0
            while True:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not select.select([vm.stdout], [], [], remaining)[0]:
                    raise TimeoutError("QEMU boot cycle timed out")
                block = os.read(vm.stdout.fileno(), 4096)
                if not block:
                    break
                data.extend(block)
                require(len(data) <= 1_000_000, "excessive console output")
                while (end := data.find(b"\n", start)) >= 0:
                    line = data[start:end].rstrip(b"\r")
                    start = end + 1
                    require(line != b"ORCA guest check failed", "guest check failed")
                    if line == b"ORCA awaiting action":
                        action = next(actions, None)
                        require(action, "unexpected additional boot")
                        vm.stdin.write((action[0] + "\n").encode())
                        vm.stdin.flush()
            require(vm.wait(timeout=max(0, deadline - time.monotonic())) == 0, "QEMU failed")
            log = data.decode(errors="replace").replace("\r", "")
            check_console(log)
            return log
        except BaseException:
            vm.kill()
            print(data[-3000:].decode(errors="replace"))
            raise


def boot(rootfs, destination, qemu, kernel):
    verify(rootfs)
    require(not destination.exists(), "use a new output directory")
    config = json.loads(CONFIG.read_text())
    require(os.geteuid() != 0 and qemu and Path(qemu).is_file(), "run unprivileged with qemu-system-aarch64")
    require(sha256(Path(qemu).read_bytes()) == config["qemu"]["binary_sha256"], "unrecognized QEMU binary")
    with tempfile.TemporaryDirectory(prefix="orca-virt-") as tmp:
        work = Path(tmp)
        (work / "Image").write_bytes(kernel_image(config["kernel"], kernel))
        with (work / "initramfs.cpio.gz").open("xb") as file:
            initramfs(rootfs, file)
        command = [str(Path(qemu).resolve()), "-machine", "virt,accel=tcg", "-cpu", "cortex-a53",
                   "-m", "192M", "-smp", "1", "-nodefaults", "-nic", "none", "-display", "none",
                   "-monitor", "none", "-serial", "stdio", "-kernel", "Image",
                   "-initrd", "initramfs.cpio.gz", "-append", "console=ttyAMA0 panic=1 -- orca_test=virt"]
        source = digest_files(ROOT, SOURCES)
        log = run_cycle(command, work)
        require(source == digest_files(ROOT, SOURCES), "boot sources changed during test")
        base = json.loads((rootfs / "manifest.json").read_text())
        report = dict(project="ORCA", machine="virt", target="aarch64", revision=base["revision"],
                      build_id=base["build_id"] + "-virt-" + source[:12], source_sha256=source,
                      rootfs_sha256=base["rootfs_sha256"], verification="EMULATOR_TESTED",
                      device="NOT_TESTED", inputs=config, args=command[1:],
                      actions=[action for action, _ in ACTIONS])
        destination.mkdir(parents=True)
        (destination / "console.log").write_text(log)
        (destination / "manifest.json").write_text(json.dumps(report, sort_keys=True, indent=2) + "\n")
        shutil.copyfile(work / "initramfs.cpio.gz", destination / "initramfs.cpio.gz")
        (destination / "SHA256SUMS").write_text("".join(
            f"{sha256(p.read_bytes())}  {p.name}\n" for p in sorted(destination.iterdir()) if p.name != "SHA256SUMS"))
        print("QEMU virt ARM64 service recovery, loopback, reboot and poweroff passed. No topaz test.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--qemu", default=shutil.which("qemu-system-aarch64"))
    parser.add_argument("--kernel-apk", type=Path)
    args = parser.parse_args()
    boot(args.rootfs, args.destination, args.qemu, args.kernel_apk)
