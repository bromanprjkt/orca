"""Build the Alpine userland embedded in an ORCA Topaz kernel, without phone access."""

import argparse
import json
import lzma
import os
from pathlib import Path
import shutil
import stat
import tarfile
import tempfile

from alpine_sysroot import require
from arm64_probe import ROOT, digest_files
import kernel
import rootfs
import userland

CONFIG = ROOT / "build/kernel/topaz-userland.config"
SESSION = ROOT / "system/userland/topaz-session.sh"
ARCHIVE = "orca-topaz.cpio.xz"
RELEASE = kernel.SPEC["linux"]["version"] + "-orca"
PLUGINS = ("platforms/libqlinuxfb.so", "generic/libqevdevtouchplugin.so",
           "imageformats/libqsvg.so", "iconengines/libqsvgicon.so")
SOURCES = [Path(__file__).resolve(), CONFIG, SESSION, *rootfs.SOURCES, kernel.KERNEL / "linux.json",
           Path(kernel.__file__), ROOT / "scripts/validation/kernel_config.py"]


def check_config(path):
    expected = kernel.parse_config(CONFIG.read_text())
    expected.update(ARM64="y", ARM_PSCI_FW="y", ARM_GIC_V3="y", BLOCK="n", MODULES="n",
                    INITRAMFS_FORCE="y", CMDLINE_FORCE="y", INITRAMFS_SOURCE=f'"{ARCHIVE}"',
                    ARCH_USE_MEMREMAP_PROT="y", SERIAL_CORE="y", SERIAL_CORE_CONSOLE="y",
                    SERIAL_EARLYCON="y", FONT_8x16="y")
    actual = kernel.parse_config(path.read_text())
    wrong = [key for key, value in expected.items() if actual.get(key) != value]
    for name in ("SCSI_UFS_QCOM", "BLK_DEV_SD", "MMC_BLOCK", "SWAP", "ZRAM", "REMOTEPROC"):
        if actual.get(name, "n") != "n":
            wrong.append(name)
    require(not wrong, f"incompatible Topaz RAM kernel settings: {', '.join(wrong)}")


def prepare_client(folder, dest):
    with tarfile.open(folder / userland.RUNTIME, "r:") as runtime:
        userland.select_files(runtime, dest, PLUGINS)
    require(kernel.digest(dest / "bin/orca-shell") == kernel.digest(folder / "orca-shell"),
            "mixed shell and runtime")
    (dest / "bin/qt.conf").write_text("[Paths]\nPrefix=../lib/qt6\nPlugins=plugins\nQmlImports=qml\n")
    (dest / "fonts.conf").write_text('<fontconfig><dir>/opt/orca/fonts</dir>'
                                     '<cachedir prefix="xdg">fontconfig</cachedir></fontconfig>\n')


def write_archive(tar, output, build_id, client=None):
    # Stream large libraries. Device nodes exist only as newc metadata in the archive.
    names = set()

    def add(name, mode, data=b"", gid=0, device=(0, 0)):
        require(name not in names and name != "" and not name.startswith("/") and ".." not in Path(name).parts,
                f"invalid cpio member {name}")
        names.add(name)
        label = name.encode() + b"\0"
        size = data.stat().st_size if isinstance(data, Path) else len(data)
        fields = (len(names), mode, 0, gid, 2 if stat.S_ISDIR(mode) else 1, 0, size, 0, 0, *device, len(label), 0)
        header = b"070701" + b"".join(b"%08x" % n for n in fields) + label
        output.write(header + bytes(-len(header) % 4))
        if isinstance(data, Path):
            with data.open("rb") as f:
                shutil.copyfileobj(f, output, 1024 * 1024)
        else:
            output.write(data)
        output.write(bytes(-size % 4))

    for entry in tar:
        if entry.isfile():
            data = tar.extractfile(entry).read()
            if entry.name == "etc/inittab":
                data += b"\n::once:/bin/sh /sbin/orca-session\n"
            add(entry.name, stat.S_IFREG | entry.mode, data, entry.gid)
        elif entry.issym():
            add(entry.name, stat.S_IFLNK | entry.mode, entry.linkname.encode())
        else:
            require(entry.isdir(), "unexpected rootfs entry")
            add(entry.name, stat.S_IFDIR | entry.mode)
    add("dev/console", stat.S_IFCHR | 0o600, device=(5, 1))
    add("dev/null", stat.S_IFCHR | 0o666, device=(1, 3))
    add("init", stat.S_IFLNK | 0o777, b"sbin/init")
    add("etc/orca-release", stat.S_IFREG | 0o644, (build_id + "\n").encode())
    add("etc/orca-topaz", stat.S_IFREG | 0o644, (RELEASE + "\n").encode())
    add("sbin/orca-session", stat.S_IFREG | 0o700, SESSION.read_bytes())
    if client:
        for path in [client, *sorted(client.rglob("*"))]:
            name = path.relative_to(client).as_posix()
            relative = str(Path("opt/orca") / name)
            require(not path.is_symlink(), "unexpected client symlink")
            if path.is_dir():
                add(relative, stat.S_IFDIR | 0o755)
            else:
                require(path.is_file(), "unexpected client file type")
                executable = name in ("bin/orca-shell", "lib/" + userland.LOADER)
                add(relative, stat.S_IFREG | (0o755 if executable else 0o644), path)
    add("TRAILER!!!", 0)


def inputs(base, shell, *, qt=None):
    rootfs.verify(base)
    root_hash = kernel.digest(base / rootfs.TAR)
    sources = list(SOURCES)
    require(not (shell and qt), "select a single Qt client")
    app = qt
    if qt:
        sources.extend([Path(userland.__file__), ROOT / "scripts/build/topaz_qt.py"])
    if shell:
        info = userland.verified_inputs(shell)
        require(info["verification"] == "EMULATOR_TESTED" and info["tests"]["rootfs_sha256"] == root_hash,
                "expected the tested phone client with the matching rootfs")
        sources.append(Path(userland.__file__))
        app = dict(build_id=info["build_id"], qt=info["qt"], source_sha256=info["source_sha256"],
                   runtime_sha256=kernel.digest(shell / userland.RUNTIME), renderer="software", platform="linuxfb")
    source = digest_files(ROOT, sources)
    tag = "topaz-" + source[:12] + ("-" + app["build_id"] if app else "-console")
    return dict(project="ORCA", profile="topaz-userland", target="aarch64-linux-musl", build_id=tag,
                source_sha256=source, rootfs_sha256=root_hash, shell=app, release=RELEASE,
                kernel=kernel.SPEC["linux"], storage="ram", device="NOT_TESTED", boot="NOT_TESTED")


def manifest(folder, info):
    path = folder / ARCHIVE
    require(0 < path.stat().st_size < 128 * 1024 ** 2, "archive exceeds reference boot budget")
    return {**info, "archive": ARCHIVE, "bytes": path.stat().st_size, "sha256": kernel.digest(path)}


def verify(folder, info):
    require({p.name for p in folder.iterdir()} == {ARCHIVE, CONFIG.name, "manifest.json", "SHA256SUMS"}
            and all(p.is_file() and not p.is_symlink() for p in folder.iterdir()), "unexpected artifact set")
    require((folder / "SHA256SUMS").read_text() == kernel.checksums(folder), "invalid userland checksums")
    require((folder / CONFIG.name).read_bytes() == CONFIG.read_bytes(), "different kernel fragment")
    require(json.loads((folder / "manifest.json").read_text()) == manifest(folder, info),
            "different userland inputs or archive")


def build(output, base, shell, info, *, prepared_client=None):
    require(os.geteuid() != 0 and not output.exists(), "use a new directory as a regular user")
    with tempfile.TemporaryDirectory(prefix="orca-topaz-") as tmp:
        stage = Path(tmp) / "stage"
        stage.mkdir()
        client = Path(tmp) / "client" if shell else prepared_client
        require(bool(client) == bool(info["shell"]), "missing or unexpected Qt client")
        if shell:
            prepare_client(shell, client)
        with tarfile.open(base / rootfs.TAR, "r:") as tar, lzma.open(
                stage / ARCHIVE, "xb", check=lzma.CHECK_CRC32, preset=2) as stream:
            write_archive(tar, stream, info["build_id"], client)
        app = info["shell"] if prepared_client else None
        require(inputs(base, shell, qt=app) == info, "userland inputs changed during assembly")
        shutil.copyfile(CONFIG, stage / CONFIG.name)
        (stage / "manifest.json").write_text(json.dumps(manifest(stage, info), indent=2, sort_keys=True) + "\n")
        (stage / "SHA256SUMS").write_text(kernel.checksums(stage))
        shutil.copytree(stage, output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--shell", type=Path, help="include Qt from a tested --phone-apps runtime")
    parser.add_argument("--kernel-config", type=Path, help="check the effective Kconfig of the native RAM profile")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.kernel_config:
        check_config(args.kernel_config)
    data = inputs(args.rootfs, args.shell)
    if not args.verify:
        build(args.output, args.rootfs, args.shell, data)
    verify(args.output, data)
    print(data["build_id"], "checks passed")
