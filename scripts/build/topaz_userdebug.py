"""Assemble an unmounted ext4 filesystem for the Topaz userdebug UFS root."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

from alpine_sysroot import require
from arm64_probe import ROOT, digest_files
import kernel
import qt_runtime
import rootfs
import topaz_debug
import topaz_mobile as mobile
import topaz_firmware as firmware
import topaz_wayland as wayland
import topaz_radio_runtime as radio

CONFIG = ROOT / "build/kernel/topaz-userdebug.config"
RUNTIME = ROOT / "system/userdebug"
INIT = RUNTIME / "init.sh"
SESSION = RUNTIME / "topaz-session.sh"
USB_LOG = RUNTIME / "usb-log.sh"
IMAGE = "userdata.ext4"
LABEL = "ORCA_DEBUG"
SIZE = 512 * 1024 ** 2
GRAPHICAL_SIZE = 2 * 1024 ** 3
RELEASE = kernel.SPEC["linux"]["version"] + "-orca"
PLUGINS = ("platforms/libqlinuxfb.so", "generic/libqevdevtouchplugin.so",
           "platforms/libqeglfs.so", "egldeviceintegrations/libqeglfs-kms-integration.so",
           "wayland-graphics-integration-server/libqt-wayland-compositor-wayland-egl.so",
           "wayland-graphics-integration-server/libqt-wayland-compositor-linux-dmabuf-v1.so",
           "multimedia/libffmpegmediaplugin.so",
           "imageformats/libqsvg.so", "iconengines/libqsvgicon.so")
GPU_DRIVERS = ("dri/msm_dri.so", "gbm/dri_gbm.so")
GPU_LIBS = (*GPU_DRIVERS, "libEGL.so.1", "libGLESv2.so.2", "libgbm.so.1", "libdrm.so.2")
GRAPHICS = dict(window_system="wayland", compositor="qt-wayland-compositor",
                platform="eglfs", renderer="opengl", fallback="linuxfb/software", gpu="NOT_TESTED")
SOURCES = [Path(__file__).resolve(), CONFIG, INIT, SESSION, USB_LOG, *topaz_debug.SOURCES, *rootfs.SOURCES,
           kernel.KERNEL / "linux.json", Path(kernel.__file__), ROOT / "scripts/validation/kernel_config.py"]


def check_config(path):
    expected = kernel.parse_config(CONFIG.read_text())
    expected.update(ARM64="y", ARM_PSCI_FW="y", ARM_GIC_V3="y", BLOCK="y", MODULES="n",
                    BLK_DEV_INITRD="n", CMDLINE_FORCE="y", EFI_PARTITION="y", EXT4_FS="y",
                    SCSI_UFS_QCOM="y", PHY_QCOM_QMP_UFS="y", BLK_DEV_SD="y", DEVTMPFS_MOUNT="y",
                    ARCH_USE_MEMREMAP_PROT="y", SERIAL_CORE="y", SERIAL_CORE_CONSOLE="y",
                    SERIAL_EARLYCON="y", FONT_8x16="y")
    actual = kernel.parse_config(path.read_text())
    wrong = [key for key, value in expected.items() if actual.get(key) != value]
    for name in ("MMC_BLOCK", "BOOT_CONFIG", "INITRAMFS_FORCE"):
        if actual.get(name, "n") != "n":
            wrong.append(name)
    require(actual.get("INITRAMFS_SOURCE", '""') == '""', "unexpected initramfs")
    require(not wrong, f"incompatible Topaz userdebug kernel settings: {', '.join(wrong)}")


def prepare_client(folder, dest):
    with tarfile.open(folder / qt_runtime.RUNTIME, "r:") as runtime:
        # GBM and DRI open their backends at run time, outside DT_NEEDED.
        for name in GPU_DRIVERS:
            qt_runtime.copy_member(runtime, "usr/lib/" + name, dest / "lib" / name)
        qt_runtime.select_files(runtime, dest, PLUGINS)
    require(kernel.digest(dest / "bin/orca-shell") == kernel.digest(folder / "orca-shell"),
            "mixed shell and runtime")
    require(b"QT_QPA_FB_DRM" in (dest / "lib/qt6/plugins/platforms/libqlinuxfb.so").read_bytes()
            and (dest / "lib/libdrm.so.2").is_file(),
            "Topaz requires linuxfb with DRM dumb buffer support and libdrm")
    require(all((dest / "lib" / name).is_file() for name in GPU_LIBS), "missing Adreno runtime")
    gallium = list((dest / "lib").glob("libgallium-*.so"))
    require(len(gallium) == 1 and b"FD610" in gallium[0].read_bytes(), "Mesa lacks Freedreno A610")
    (dest / "bin/qt.conf").write_text("[Paths]\nPrefix=../lib/qt6\nPlugins=plugins\nQmlImports=qml\n")
    (dest / "fonts.conf").write_text('<fontconfig><dir>/opt/orca/fonts</dir>'
                                     '<cachedir prefix="xdg">fontconfig</cachedir></fontconfig>\n')


def populate(source, tree, build_id, client, debug_binary):
    # rootfs.verify has already checked all paths, link targets and parent directories.
    with tarfile.open(source, 'r:') as tar:
        for entry in tar:
            path = tree / entry.name
            if entry.issym():
                path.symlink_to(entry.linkname)
                continue
            if entry.isdir():
                path.mkdir()
            else:
                require(entry.isfile(), "unexpected rootfs entry")
                with tar.extractfile(entry) as src, path.open("xb") as out:
                    shutil.copyfileobj(src, out)
                    if entry.name == "etc/inittab":
                        out.write(b"\n::once:/bin/sh /sbin/orca-session\n")
            path.chmod(entry.mode)
    for name, text in (("release", build_id), ("topaz", RELEASE), ("profile", "topaz-userdebug")):
        with (tree / ("etc/orca-" + name)).open('x') as out:
            out.write(text + "\n")
    for name, src in (("init", INIT), ("session", SESSION), ("usb-log", USB_LOG), ("usb-debug", debug_binary)):
        path = tree / ("sbin/orca-" + name)
        with path.open('xb') as out:
            out.write(src.read_bytes())
        path.chmod(0o700)
    for name in ("home/orca", "home/orca/Berkas", "home/orca/.config"):
        (tree / name).mkdir(mode=0o700)
    if client:
        for path in [client, *sorted(client.rglob("*"))]:
            require(not path.is_symlink(), "unexpected client symlink")
            relative = path.relative_to(client)
            target = tree / "opt/orca" / relative
            if path.is_dir():
                target.mkdir()
                target.chmod(0o755)
            else:
                require(path.is_file(), "unexpected client file type")
                shutil.copyfile(path, target)
                executable = str(relative) in ("bin/orca-shell", "lib/" + qt_runtime.LOADER)
                target.chmod(0o755 if executable else 0o644)


def tool(*args, commands=None):
    env = dict(PATH=os.environ["PATH"] + ":/usr/sbin:/sbin", LC_ALL="C")
    result = subprocess.run(args, input=commands, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            env=env, timeout=120, text=True)
    require(result.returncode == 0, f"{args[0]} failed: {result.stderr[-512:]} {result.stdout[-512:]}")
    if args[0] == "debugfs":
        # debugfs returns zero even for invalid commands or missing files.
        errors = [line for line in result.stderr.splitlines() if not line.startswith("debugfs ")]
        require(not errors, f"debugfs error: {result.stderr[-512:]}")
    return result.stdout


def image_size(info):
    return GRAPHICAL_SIZE if info["shell"] else SIZE


def make_ext4(tree, image, *, size=None):
    # Create only a fresh, regular image. No loop devices, mounts or host chown.
    size = SIZE if size is None else size
    require(size in (SIZE, GRAPHICAL_SIZE), "unexpected ext4 image size")
    with image.open("xb") as output:
        output.truncate(size)
    tool("mke2fs", "-q", "-t", "ext4", "-b", "4096", "-m", "1", "-L", LABEL,
         "-E", "root_owner=0:0,lazy_itable_init=0,lazy_journal_init=0", "-d", tree, image)
    commands = []
    for path in sorted(tree.rglob("*")):
        name = path.relative_to(tree).as_posix()
        require(re.fullmatch(r"[a-zA-Z0-9_./:+@\[\]-]+", name), "unsupported ext4 path")
        owner = mobile.ACCOUNTS["orca"] if name == "home/orca" or name.startswith("home/orca/") else 0
        group = 42 if name == "etc/shadow" else owner
        if name == "etc/polkit-1/rules.d":
            group = mobile.ACCOUNTS["polkitd"]
        commands.extend((f"sif /{name} uid {owner}", f"sif /{name} gid {group}"))
    tool("debugfs", "-w", "-f", "-", image, commands="\n".join(commands) + "\n")


def check_ext4(image, info):
    size = image_size(info)
    require(not image.is_symlink() and image.is_file() and image.stat().st_size == size, "invalid ext4 image size")
    with image.open("rb") as stream:
        stream.seek(1024)
        sb = stream.read(1024)
    require(sb[56:58] == bytes.fromhex("53ef") and sb[120:136].rstrip(bytes(1)) == LABEL.encode()
            and int.from_bytes(sb[24:28], "little") == 2 and int.from_bytes(sb[4:8], "little") * 4096 == size,
            "wrong ext4 superblock or label")
    tool("e2fsck", "-fn", image)
    for name, contents in (("/etc/orca-release", info["build_id"] + "\n"), ("/etc/orca-profile", "topaz-userdebug\n"),
                           ("/etc/orca-topaz", RELEASE + "\n"), ("/sbin/orca-init", INIT.read_text()),
                           ("/sbin/orca-session", SESSION.read_text()), ("/sbin/orca-usb-log", USB_LOG.read_text()),
                           ("/etc/inittab", rootfs.INITTAB.read_text() + "\n::once:/bin/sh /sbin/orca-session\n")):
        require(tool("debugfs", "-R", f"cat {name}", image) == contents, f"wrong {name} in ext4")
    expected = {"sbin/orca-" + n: (0o100700, 0, 0) for n in ("init", "session", "usb-log", "usb-debug")}
    uid = mobile.ACCOUNTS["orca"]
    expected.update({"home/orca" + suffix: (0o40700, uid, uid) for suffix in ("", "/Berkas", "/.config")})
    expected["etc/shadow"] = (0o100640, 0, 42)
    expected["bin/busybox"] = (0o100755, 0, 0)
    if info["shell"]:
        firmware.check_ext4(image)
        radio.verify_ext4(image, tool)
        wayland_record = wayland.verify_ext4(image, tool)
        expected[wayland.RECORD] = (0o100644, 0, 0)
        for name, item in wayland_record["files"].items():
            expected[name] = (0o100000 | int(item["mode"], 8), 0, 0)
        expected["sbin/orca-device-firmware"] = (0o100700, 0, 0)
        expected["var/lib/misc/openrc-shutdowntime"] = (0o100600, 0, 0)
        for name in firmware.SPEC["firmware"]:
            expected["lib/firmware/" + name] = (0o100644, 0, 0)
        for source in firmware.NOTICES:
            expected["usr/share/licenses/orca-firmware/" + source.name] = (0o100644, 0, 0)
        for name in firmware.ZAP_NAMES:
            expected["lib/firmware/qcom/xiaomi/topaz/" + name] = (0o120777, 0, 0)
        helper = firmware.firmware_tools
        for name, item in helper.SPEC["files"].items():
            expected[helper.PREFIX + "/" + name] = (0o100000 | int(item["mode"], 8), 0, 0)
        for folder in (helper.PREFIX, helper.PREFIX + "/bin", helper.PREFIX + "/lib", helper.PREFIX + "/licenses"):
            expected[folder] = (0o40700, 0, 0)
        expected[helper.PREFIX + "/NOTICE"] = (0o100644, 0, 0)
        expected[helper.PREFIX + "/" + helper.TABLE.name] = (0o100600, 0, 0)
        for name in helper.LICENSES:
            expected[helper.PREFIX + "/licenses/" + name] = (0o100644, 0, 0)
        require(tool("debugfs", "-R", "cat /sbin/orca-device-firmware", image) == firmware.SERVICE.read_text(),
                "wrong device firmware service")
        for name in mobile.BINARIES:
            expected[name] = (0o100755, 0, 0)
        for script in mobile.INIT_SCRIPTS:
            name = "etc/init.d/" + script.name
            require(tool("debugfs", "-R", f"cat /{name}", image) == script.read_text(), f"wrong service {name}")
            expected[name] = (0o100755, 0, 0)
        require(tool("debugfs", "-R", "cat /etc/polkit-1/rules.d/10-orca.rules", image) == mobile.RULE.read_text(),
                "wrong permissions for mobile services")
        require(tool("debugfs", "-R", "cat /etc/udev/rules.d/99-orca-controls.rules", image) == mobile.DEVICE_RULES.read_text(),
                "wrong device control permissions")
        for name in ("usr/share/zoneinfo/Asia/Jakarta", "usr/share/zoneinfo/Asia/Kathmandu",
                     "etc/polkit-1/rules.d/10-orca.rules", "etc/udev/rules.d/99-orca-controls.rules"):
            expected[name] = (0o100644, 0, 0)
        expected["usr/share/zoneinfo/zone.tab"] = (0o100444, 0, 0)
        expected["etc/polkit-1/rules.d"] = (0o40750, 0, mobile.ACCOUNTS["polkitd"])
        for level, services in mobile.SERVICES.items():
            for name in services:
                expected[f"etc/runlevels/{level}/{name}"] = (0o120777, 0, 0)
        expected["opt/orca/bin/orca-shell"] = expected["opt/orca/lib/" + qt_runtime.LOADER] = (0o100755, 0, 0)
        for name in (*GPU_LIBS, *("qt6/plugins/" + plugin for plugin in PLUGINS)):
            expected["opt/orca/lib/" + name] = (0o100644, 0, 0)
    for folder in {str(Path(name).parent) for name in expected} | {"opt"}:
        for entry in tool("debugfs", "-R", f"ls -p /{folder}", image).splitlines():
            if not entry.startswith("/"):
                continue
            _, _, mode, uid, gid, name, *_ = entry.split("/")
            key = folder + "/" + name
            if key in expected:
                require(expected.pop(key) == (int(mode, 8), int(uid), int(gid)), f"wrong ext4 metadata for {key}")
            if key == "opt/orca":
                require(info["shell"], "unexpected graphical client")
    require(not expected, f"missing files in ext4: {sorted(expected)}")


def inputs(base, shell, *, qt=None):
    rootfs.verify(base)
    root_hash = kernel.digest(base / rootfs.TAR)
    sources = list(SOURCES)
    require(not (shell and qt), "select a single Qt client")
    app = qt
    if qt:
        sources.extend([Path(qt_runtime.__file__), ROOT / "scripts/build/topaz_qt.py"])
    if shell:
        info = qt_runtime.verified_inputs(shell)
        require(info["verification"] == "EMULATOR_TESTED" and info["tests"]["rootfs_sha256"] == root_hash,
                "expected the tested phone client with the matching rootfs")
        sources.append(Path(qt_runtime.__file__))
        app = dict(build_id=info["build_id"], qt=info["qt"], source_sha256=info["source_sha256"],
                   runtime_sha256=kernel.digest(shell / qt_runtime.RUNTIME), **GRAPHICS)
    if app:
        sources.extend(mobile.SOURCES)
        sources.extend(firmware.SOURCES)
        sources.extend(wayland.SOURCES)
        sources.extend(radio.SOURCES)
    source = digest_files(ROOT, sources)
    tag = "topaz-userdebug-" + source[:12] + ("-" + app["build_id"] if app else "-console")
    return dict(project="ORCA", profile="topaz-userdebug", target="aarch64-linux-musl", build_id=tag,
                source_sha256=source, rootfs_sha256=root_hash, shell=app, release=RELEASE,
                kernel=kernel.SPEC["linux"], storage="ufs", partition="userdata", filesystem="ext4",
                device="NOT_TESTED", boot="NOT_TESTED")


def manifest(folder, info):
    path = folder / IMAGE
    return {**info, "image": IMAGE, "bytes": image_size(info), "sha256": kernel.digest(path), "label": LABEL}


def verify(folder, info):
    require({p.name for p in folder.iterdir()} == {IMAGE, CONFIG.name, "manifest.json", "SHA256SUMS"}
            and all(p.is_file() and not p.is_symlink() for p in folder.iterdir()), "unexpected artifact set")
    require((folder / "SHA256SUMS").read_text() == kernel.checksums(folder), "invalid userdebug checksums")
    require((folder / CONFIG.name).read_bytes() == CONFIG.read_bytes(), "different kernel fragment")
    require(json.loads((folder / "manifest.json").read_text()) == manifest(folder, info),
            "different userdebug inputs or image")
    check_ext4(folder / IMAGE, info)


def build(output, base, shell, info, *, prepared_client=None, profile="ubuntu-24.04"):
    require(os.geteuid() != 0 and not output.exists(), "use a new directory as a regular user")
    with tempfile.TemporaryDirectory(prefix="orca-topaz-") as tmp:
        work = Path(tmp)
        stage, tree = work / "stage", work / "root"
        stage.mkdir()
        tree.mkdir()
        client = work / "client" if shell else prepared_client
        require(bool(client) == bool(info["shell"]), "missing or unexpected Qt client")
        if shell:
            prepare_client(shell, client)
        debug_binary = topaz_debug.build(work / "debug-build", profile=profile)
        populate(base / rootfs.TAR, tree, info["build_id"], client, debug_binary)
        if client:
            mobile.install(work / "mobile", tree)
            firmware.install(tree)
            radio.install(work / "radio", tree, profile=profile)
            wayland.install(work / "wayland", tree)
        make_ext4(tree, stage / IMAGE, size=image_size(info))
        app = info["shell"] if prepared_client else None
        require(inputs(base, shell, qt=app) == info, "userdebug inputs changed during assembly")
        shutil.copyfile(CONFIG, stage / CONFIG.name)
        (stage / "manifest.json").write_text(json.dumps(manifest(stage, info), indent=2, sort_keys=True) + "\n")
        (stage / "SHA256SUMS").write_text(kernel.checksums(stage))
        verify(stage, info)
        shutil.copytree(stage, output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--shell", type=Path, help="include Qt from a tested --phone-apps runtime")
    parser.add_argument("--kernel-config", type=Path, help="check the effective Kconfig of the userdebug profile")
    parser.add_argument("--profile", choices=("arch", "ubuntu-24.04"), default="ubuntu-24.04")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.kernel_config:
        check_config(args.kernel_config)
    data = inputs(args.rootfs, args.shell)
    if not args.verify:
        build(args.output, args.rootfs, args.shell, data, profile=args.profile)
    verify(args.output, data)
    print(data["build_id"], "checks passed")
