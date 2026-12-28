"""Exercise a verified ORCA virt Image or the pinned Alpine LTS control on a diskless ARM64 VM."""

import argparse
import json
import os
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import alpine_kernels
from alpine_sysroot import require, sha256
from arm64_probe import digest_files
import guest_probes
import kernel
import qemu_host
import rootfs
import virt_boot
import virt_init

START = Path(__file__).resolve().with_name("virt-services.sh")
SOURCES = [START, Path(__file__).resolve(), Path(virt_init.__file__), Path(guest_probes.__file__),
           Path(qemu_host.__file__), qemu_host.LOCK, guest_probes.HEADERS, *guest_probes.SOURCES,
           *alpine_kernels.INPUTS, *rootfs.SOURCES, kernel.LOCK]
MODULES = ("virtio_mmio", "evdev", "virtio_input", "virtio-gpu", "virtio_net", "zram")
STEPS = ("virt: framebuffer and tablet OK", "virt: bidirectional virtio UDP OK",
         "virt: private binderfs request and reply OK", "virt: cgroup and zram OK")
ARGS = ["-machine", "virt,accel=tcg", "-cpu", "cortex-a53", "-m", "256M", "-smp", "1", "-nodefaults",
        "-display", "none", "-monitor", "none", "-serial", "stdio", "-global", "virtio-mmio.force-legacy=false",
        "-device", "virtio-gpu-device,xres=360,yres=640", "-device", "virtio-tablet-device",
        "-netdev", "hubport,id=lan0,hubid=0", "-device", "virtio-net-device,netdev=lan0",
        "-netdev", "hubport,id=lan1,hubid=0", "-device", "virtio-net-device,netdev=lan1",
        "-kernel", "Image", "-initrd", "services.cpio", "-append",
        "console=ttyAMA0 panic=-1 psi=1 video=Virtual-1:360x640@60e -- orca_test=virt"]


def check(log, release):
    virt_boot.check_console(log)
    require(not any(error in log for error in ("NETDEV WATCHDOG", "TX timeout", "BUG:", "WARNING: CPU:")),
            "kernel diagnostic during guest checks")
    parts = log.split("Linux version ")
    require(len(parts) == 3, "expected two kernel boots")
    samples = []
    for boot, (action, _) in zip(parts[1:], virt_boot.ACTIONS):
        require(boot.startswith(release + " ") and f"ORCA {action}\n" in boot, "wrong kernel or action")
        require(tuple(line for line in boot.splitlines() if line.endswith(" OK") and line.startswith("virt: ")) == STEPS,
                "incomplete guest services")
        values = re.findall(r"^virt: read back 12582912 bytes, swap sample ([1-9]\d*) bytes$", boot, re.M)
        require(len(values) == 1 and int(values[0]) <= 16777216, "invalid guest memory result")
        samples.append(int(values[0]))
    return samples


def run(args):
    require(os.geteuid() != 0 and not args.output.exists(), "need a regular user and new output")
    rootfs.verify(args.rootfs)
    base = json.loads((args.rootfs / "manifest.json").read_text())
    sources = sorted(set(SOURCES + (kernel.SOURCES if args.kernel else [])))
    source = digest_files(ROOT, sources)
    if args.kernel:
        info = kernel.verify(args.kernel, "virt", image=True)
        release = info["release"]
        image = (args.kernel / "Image").read_bytes()
        require(sha256(image) == info["image"]["sha256"], "wrong ORCA image")
        origin, revision = info["build_id"], info["revision"]
        names, drivers = [], []
    else:
        lock = json.loads(alpine_kernels.LTS.read_text())
        _, image = alpine_kernels.inspect(args.alpine_lts, lock, "lts")
        origin, revision, release = "alpine-lts-control", lock["aports_commit"], "7.3.11-0-lts"
        names, drivers = virt_init.read_drivers(args.alpine_lts, MODULES)
    with tempfile.TemporaryDirectory(prefix="orca-services-") as temp:
        work = Path(temp)
        cmd, version = qemu_host.prepare(work, args.cache)
        (work / "Image").write_bytes(image)
        programs, tools = guest_probes.build(work)
        files = {"guest-check": (0o600, virt_boot.GUEST.read_bytes()),
                 "inventory": (0o600, virt_boot.INVENTORY.read_bytes()), "expected-release": (0o600, release.encode()),
                 "expected-packages": (0o600, "".join(p + "\n" for p in sorted(json.loads(rootfs.LOCK.read_text())["packages"])).encode())}
        archive = work / "services.cpio"
        virt_init.initramfs(args.rootfs, archive, drivers, START.read_bytes(), files | programs)
        print("Testing", release, version, flush=True)
        log = virt_boot.run_cycle(cmd + ARGS, work, timeout=1200)
        samples = check(log, release)
        require(source == digest_files(ROOT, sources), "changed service test sources")
        result = dict(project="ORCA", target="aarch64", machine="virt", kernel=origin, revision=revision,
                      release=release, image_sha256=sha256(image), source_sha256=source, modules=names,
                      build_id=f"{origin}-services-{source[:12]}", args=ARGS, qemu=version, tools=tools,
                      rootfs_sha256=base["rootfs_sha256"], initramfs_sha256=sha256(archive.read_bytes()),
                      swap_samples_bytes=samples, actions=[a for a, _ in virt_boot.ACTIONS],
                      implementation="IMPLEMENTED", verification="EMULATOR_TESTED", device="NOT_TESTED",
                      gpu="NOT_TESTED", android_runtime="NOT_TESTED")
        args.output.mkdir(parents=True)
        (args.output / "console.log").write_text(log)
        (args.output / "manifest.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
        (args.output / "SHA256SUMS").write_text("".join(
            f"{sha256(file.read_bytes())}  {file.name}\n" for file in sorted(args.output.iterdir())))
        print(release, "passed both boots. Swap samples (bytes)", samples)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("output", type=Path)
    origin = parser.add_mutually_exclusive_group(required=True)
    origin.add_argument("--kernel", type=Path, help="extracted ORCA kernel artifact")
    origin.add_argument("--alpine-lts", type=Path, help="pinned linux-lts APK, control test only")
    parser.add_argument("--cache", type=Path, help="verified QEMU package cache")
    run(parser.parse_args())
