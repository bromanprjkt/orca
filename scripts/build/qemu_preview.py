"""Assemble a diskless ORCA ARM64 preview with virtual display and pointer input."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from alpine_sysroot import require, sha256
from arm64_probe import ROOT, digest_files
import rootfs
import shell_arm64
import kernel
import virt_init
from virt_boot import CONFIG, kernel_image

GUEST = ROOT / "tests/boot/preview.sh"
NETWORK = GUEST.with_name("preview_network.sh")
LEASE = GUEST.with_name("preview_lease.sh")
SOURCES = [Path(__file__).resolve(), CONFIG, GUEST, NETWORK, LEASE, kernel.REFERENCE, Path(kernel.__file__),
           ROOT / "scripts/build/virt_boot.py", *shell_arm64.SOURCES]
MODULES = ("virtio_mmio", "evdev", "virtio_input", "virtio-gpu", "virtio_blk", "squashfs", "virtio_net")


def assemble(base, program, apk, artifact, output, source, reference=None):
    inputs = json.loads(CONFIG.read_text())
    if reference:
        inputs["kernel"] = kernel.preview_reference(reference)
        image = (reference / "Image").read_bytes()
        modules, drivers = [], []
    elif artifact:
        info = kernel.verify(artifact, "virt", image=True)
        inputs["kernel"] = {"origin": "orca", "release": info["release"], "build_id": info["build_id"],
                            "revision": info["revision"], "source_sha256": info["source_sha256"],
                            "image_sha256": info["image"]["sha256"]}
        image = (artifact / "Image").read_bytes()
        modules, drivers = [], []
    else:
        image = kernel_image(inputs["kernel"], apk)
        inputs["kernel"].update(origin="alpine", release="7.3.11-0-virt")
        modules, drivers = virt_init.read_drivers(apk, MODULES)
    require(sha256(image) == inputs["kernel"]["image_sha256"], "kernel changed during assembly")
    (output / "Image").write_bytes(image)
    preview_id = "preview-" + source[:12] + "-" + inputs["kernel"]["image_sha256"][:12]
    files = {"etc/orca-release": (0o644, (preview_id + "\n").encode()),
             "preview/orca-shell": (0o755, program.read_bytes()),
             "preview/network": (0o700, NETWORK.read_bytes()),
             "preview/lease": (0o700, LEASE.read_bytes()),
             "expected-release": (0o600, inputs["kernel"]["release"].encode())}
    virt_init.initramfs(base, output / "preview.cpio", drivers, GUEST.read_bytes(), files)
    return inputs, modules, preview_id


def check_kernel(manifest, image):
    info = manifest["inputs"]["kernel"]
    expected = json.loads(CONFIG.read_text())["kernel"]
    if info["origin"] == "orca-reference":
        require(info == kernel.preview_reference() and manifest["modules"] == [], "invalid reference Image or modules")
    elif info["origin"] == "orca":
        rev = info["revision"]
        require(re.fullmatch("[0-9a-f]{40}", rev) and
                re.fullmatch(rf"kernel-{rev[:12]}-[0-9]+-[0-9]+", info["build_id"]), "invalid kernel build ID")
        require(info["release"] == kernel.SPEC["linux"]["version"] + "-orca" and manifest["modules"] == []
                and info["source_sha256"] == digest_files(ROOT, kernel.SOURCES), "invalid ORCA kernel or modules")
    else:
        require(info == dict(expected, origin="alpine", release="7.3.11-0-virt") and manifest["modules"],
                "invalid Alpine kernel or modules")
    require(kernel.digest(image) == info["image_sha256"], "wrong preview kernel image")


HOST = ROOT / "build/qt/qemu-arch.json"
SOURCES.extend([HOST, ROOT / "orca-qemu", Path(virt_init.__file__)])


def command(display="gtk,gl=off,show-menubar=off,show-cursor=on", serial="stdio", network=False):
    nic = (["-netdev", "user,id=orca,restrict=on,ipv6=off,dhcpstart=10.0.2.15",
            "-device", "virtio-net-device,netdev=orca"] if network else ["-nic", "none"])
    boot = "console=ttyAMA0 vt.global_cursor_default=0 panic=0 video=Virtual-1:360x640@60e -- orca_preview=virt"
    if network:
        boot += " orca_preview_net=1"
    return ["./host/qemu-system-aarch64", "-name", "ORCA ARM64", "-machine", "virt,accel=tcg",
            "-cpu", "cortex-a53", "-m", "384M", "-smp", "1", "-nodefaults", *nic,
            "-display", display, "-global", "virtio-mmio.force-legacy=false",
            "-device", "virtio-gpu-device,xres=360,yres=640", "-device", "virtio-tablet-device",
            "-drive", "if=none,id=qt,format=raw,readonly=on,file=qt.sfs", "-device", "virtio-blk-device,drive=qt",
            "-monitor", "none", "-serial", serial, "-kernel", "Image", "-initrd", "preview.cpio",
            "-append", boot]


def checked_environment(folder):
    require(os.geteuid() != 0, "jalankan sebagai pengguna biasa")
    require(folder.is_dir(), "preview belum dirakit, lihat documentation/QEMU.md")
    require(sums(folder) == (folder / "SHA256SUMS").read_text(), "checksum preview tidak cocok")
    manifest = json.loads((folder / "manifest.json").read_text())
    require(manifest.get("source_sha256") == digest_files(ROOT, SOURCES), "sumber berubah, rakit ulang preview")
    check_kernel(manifest, folder / "Image")
    env = dict(os.environ, LD_LIBRARY_PATH=str(folder / "host/lib"), QEMU_MODULE_DIR=str(folder / "host/modules"))
    binary = folder / "host/qemu-system-aarch64"
    require(sha256(binary.read_bytes()) == json.loads(CONFIG.read_text())["qemu"]["binary_sha256"],
            "unexpected QEMU binary")
    displays = subprocess.run([binary, "-display", "help"], env=env, text=True, stdout=subprocess.PIPE, timeout=15)
    require(displays.returncode == 0 and "gtk" in displays.stdout.splitlines(), "QEMU GTK tidak tersedia")
    return env


def launch():
    parser = argparse.ArgumentParser(description="Jalankan ORCA ARM64 di QEMU")
    parser.add_argument("--check", action="store_true", help="periksa berkas dan GTK tanpa memulai QEMU")
    parser.add_argument("--network", action="store_true", help="sediakan Ethernet virtual terisolasi tanpa internet")
    parser.add_argument("--bundle", type=Path, default=ROOT / "out/qemu-local", help="lokasi hasil qemu_preview.py")
    args = parser.parse_args()
    folder = args.bundle.resolve()
    env = checked_environment(folder)
    release = json.loads((folder / "manifest.json").read_text())["inputs"]["kernel"]["release"]
    print(f"ORCA ARM64 — kernel {release}", flush=True)
    if args.network:
        print("Ethernet virtual terisolasi. Buka Setelan → Jaringan untuk menyambungkan.", flush=True)
    if args.check:
        print("ORCA ARM64 — checksum, sumber dan QEMU GTK OK")
        return
    require(env.get("DISPLAY") or env.get("WAYLAND_DISPLAY"), "buka terminal di desktop grafis")
    print("ORCA ARM64 — boot bisa beberapa menit. Tutup jendela QEMU untuk keluar.", flush=True)
    state = Path(env.get("XDG_STATE_HOME") or Path.home() / ".local/state")
    logs = state / "orca"
    logs.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix="boot-", suffix=".log", dir=logs, delete=False) as log:
        print(f"Log boot tersimpan di {log.name}", flush=True)
        result = run_logged(command(network=args.network), folder, env, log, sys.stdout.buffer)
    raise SystemExit(result)


def run_logged(argv, folder, env, log, console):
    # The host captures early kernel diagnostics even if no framebuffer ever appears.
    with subprocess.Popen(argv, cwd=folder, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as vm:
        try:
            while data := vm.stdout.read1(16384):
                log.write(data)
                log.flush()
                console.write(data)
                console.flush()
            return vm.wait()
        finally:
            if vm.poll() is None:
                vm.terminate()


def prepare_host(work, packages):
    # Only extract explicit, pinned members. No host package installation or install scripts.
    import urllib.request
    dest = work / "host"
    for filename, item in json.loads(HOST.read_text()).items():
        path = (packages or work) / filename
        if not packages:
            url = f"https://geo.mirror.pkgbuild.com/{item['repo']}/os/x86_64/{filename}"
            with urllib.request.urlopen(url, timeout=120) as response, path.open("xb") as f:
                require(response.url.startswith("https://"), "insecure host package redirect")
                shutil.copyfileobj(response, f)
        require(sha256(path.read_bytes()) == item["sha256"], f"wrong package {filename}")
        for target, member in item["files"].items():
            file = dest / target
            require(file.resolve().is_relative_to(dest) and not file.exists(), "invalid host file")
            file.parent.mkdir(parents=True, exist_ok=True)
            data = subprocess.check_output(["bsdtar", "-xOf", path, member], timeout=90)
            require(data.startswith(b"\x7fELF\x02\x01"), f"expected ELF {member}")
            file.write_bytes(data)
            file.chmod(0o755)
    require(sha256((dest / "qemu-system-aarch64").read_bytes()) == json.loads(CONFIG.read_text())["qemu"]["binary_sha256"],
            "unexpected QEMU binary")
    return dest


def sums(folder):
    import hashlib
    lines = []
    for path in sorted(folder.rglob("*")):
        require(not path.is_symlink(), "unexpected link in preview")
        if path.is_file() and path != folder / "SHA256SUMS":
            with path.open("rb") as file:
                digest = hashlib.file_digest(file, "sha256").hexdigest()
            lines.append(f"{digest}  {path.relative_to(folder)}\n")
    return "".join(lines)


def build(args):
    require(os.geteuid() != 0 and not args.output.exists(), "use a new directory as a regular user")
    base, shell = args.rootfs, args.shell
    rootfs.verify(base)
    root = json.loads((base / "manifest.json").read_text())
    require(sums(shell) == (shell / "SHA256SUMS").read_text(), "invalid ARM64 Shell checksums")
    app = json.loads((shell / "manifest.json").read_text())
    require(app["source_sha256"] == digest_files(ROOT, shell_arm64.SOURCES) and app["target"] == "aarch64-linux-musl"
            and app["verification"] == "EMULATOR_TESTED" and app["tests"]["rootfs_sha256"] == root["rootfs_sha256"],
            "expected the tested ARM64 client with the same base")
    source = digest_files(ROOT, SOURCES)
    with tempfile.TemporaryDirectory(prefix="orca-preview-") as tmp:
        work = Path(tmp)
        stage = work / "preview"
        stage.mkdir()
        inputs, modules, preview_id = assemble(base, shell / "orca-shell", args.kernel_apk, args.kernel, stage, source,
                                              args.kernel_reference)
        if args.reuse:
            checked_environment(args.reuse.resolve())
            previous = json.loads((args.reuse / "manifest.json").read_text())
            require(previous["rootfs_sha256"] == root["rootfs_sha256"] and previous["shell"] == app["build_id"],
                    "different preview runtime")
            host = args.reuse / "host"
            shutil.copyfile(args.reuse / "qt.sfs", stage / "qt.sfs")
            (stage / "build.log").write_text("Reused Qt and QEMU from " + previous["build_id"] + "\n")
        else:
            host = prepare_host(work, args.host_packages)
            shell_arm64.acquire(work, args.base_inputs, args.packages)
            with (stage / "build.log").open("x") as log:
                subprocess.run([host / "mksquashfs", work / "runtime", stage / "qt.sfs", "-noappend", "-all-root",
                                "-no-xattrs", "-processors", "1", "-comp", "lz4", "-b", "65536", "-no-progress",
                                "-all-time", "0", "-mkfs-time", "0"], check=True, timeout=360, stdout=log)
        shutil.copytree(host, stage / "host", ignore=shutil.ignore_patterns("mksquashfs"))
        require(source == digest_files(ROOT, SOURCES) and sums(shell) == (shell / "SHA256SUMS").read_text(),
                "preview inputs changed")
        report = dict(project="ORCA", build_id=preview_id, source_sha256=source,
                      revision=root["revision"], inputs=inputs, modules=modules,
                      machine="virt", target="aarch64", shell=app["build_id"], rootfs_sha256=root["rootfs_sha256"],
                      implementation="IMPLEMENTED", verification="NOT_TESTED", device="NOT_TESTED")
        (stage / "manifest.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
        (stage / "SHA256SUMS").write_text(sums(stage))
        shutil.copytree(stage, args.output)
        require(sums(args.output) == (stage / "SHA256SUMS").read_text(), "corrupted preview copy")
        print(report["build_id"], args.output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("shell", type=Path)
    parser.add_argument("output", type=Path)
    origin = parser.add_mutually_exclusive_group(required=True)
    origin.add_argument("--kernel-apk", type=Path, help="pinned Alpine linux-virt package")
    origin.add_argument("--kernel", type=Path, help="directory with a verified ORCA virt Image and manifest")
    origin.add_argument("--kernel-reference", type=Path, help="pinned earlier ORCA virt artifact for local previews")
    parser.add_argument("--host-packages", type=Path)
    parser.add_argument("--reuse", type=Path, help="reuse only Qt and QEMU from a matching verified local preview")
    parser.add_argument("--base-inputs", type=Path)
    parser.add_argument("--packages", type=Path)
    args = parser.parse_args()
    if args.reuse and (args.host_packages or args.base_inputs or args.packages):
        parser.error("--reuse cannot be combined with package directories")
    if args.kernel_apk and not args.kernel_apk.is_file():
        parser.error("expected the linux-virt APK specified in tests/boot/virt.json")
    build(args)
