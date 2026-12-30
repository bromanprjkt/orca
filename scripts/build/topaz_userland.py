"""Build the Alpine userland embedded in an ORCA Topaz kernel, without phone access."""

import argparse
import hashlib
import json
import lzma
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tarfile
import tempfile
import zlib

from alpine_sysroot import require
from arm64_probe import ROOT, digest_files
import kernel
import rootfs
import userland
import topaz_debug

CONFIG = ROOT / "build/kernel/topaz-userland.config"
SESSION = ROOT / "system/userland/topaz-session.sh"
USB_LOG = ROOT / "system/userland/usb-log.sh"
ARCHIVE = "orca-topaz.cpio.xz"
XZ_LOCK = ROOT / "build/toolchain/xz.json"
XZ_OPTIONS = ("--threads=1", "--check=crc32", "--arm64",
              "--lzma2=preset=6,dict=64MiB,lc=2,lp=2,pb=2")
RAW_LIMIT = 512 * 1024 ** 2
RELEASE = kernel.SPEC["linux"]["version"] + "-orca"
PLUGINS = ("platforms/libqlinuxfb.so", "generic/libqevdevtouchplugin.so",
           "imageformats/libqsvg.so", "iconengines/libqsvgicon.so")
SOURCES = [Path(__file__).resolve(), CONFIG, SESSION, USB_LOG, *topaz_debug.SOURCES, *rootfs.SOURCES, kernel.KERNEL / "linux.json",
           XZ_LOCK, Path(kernel.__file__), ROOT / "scripts/validation/kernel_config.py"]


def compression():
    spec = json.loads(XZ_LOCK.read_text())
    return dict(format="xz", check="crc32", filters=["arm64", "lzma2"], preset=6,
                dictionary_bytes=64 * 1024 ** 2, lc=2, lp=2, pb=2, encoder=spec["version"],
                packages={name: item["sha256"] for name, item in spec["packages"].items()})


def prepare_xz(work):
    spec = json.loads(XZ_LOCK.read_text())
    prefix = work / "xz"
    prefix.mkdir()
    for name, item in spec["packages"].items():
        package = work / (name + ".deb")
        kernel.download(item, package)
        members = subprocess.check_output(["ar", "t", package], text=True).splitlines()
        data = [member for member in members if member.startswith("data.tar")]
        require(len(data) == 1 and data[0] in ("data.tar.xz", "data.tar.zst"), "invalid XZ tool package")
        content = subprocess.check_output(["ar", "p", package, data[0]])
        codec = "--xz" if data[0].endswith(".xz") else "--zstd"
        subprocess.run(["tar", codec, "--extract", "--file=-", "--directory", prefix,
                        "--no-same-owner", "--no-same-permissions"], input=content, check=True, timeout=60)
    executable = prefix / "usr/bin/xz"
    library = prefix / "usr/lib/x86_64-linux-gnu"
    env = dict(PATH="/usr/bin:/bin", LC_ALL="C", LD_LIBRARY_PATH=str(library.resolve()),
               XZ_OPT="", XZ_DEFAULTS="")
    version = subprocess.check_output([executable, "--version"], text=True, env=env, timeout=10)
    require(version.splitlines() == ["xz (XZ Utils) " + spec["version"], "liblzma " + spec["version"]],
            "unexpected XZ encoder or library")
    return executable, env


def archive_info(path):
    with path.open("rb") as stream:
        header = stream.read(12)
        require(header[:8] == b"\xfd7zXZ\0\0\x01"
                and int.from_bytes(header[8:], "little") == zlib.crc32(header[6:8]),
                "invalid XZ header or CRC32 check")
        size = stream.read(1)
        require(size and size != b"\0", "missing XZ block")
        block = size + stream.read((size[0] + 1) * 4 - 1)
        require(len(block) >= 12 and block[1:7] == b"\x01\x0a\0\x21\x01\x1c"
                and not any(block[7:-4])
                and int.from_bytes(block[-4:], "little") == zlib.crc32(block[:-4]),
                "expected ARM64 BCJ and 64 MiB LZMA2 filters")
    decoder = lzma.LZMADecompressor(format=lzma.FORMAT_XZ, memlimit=96 * 1024 ** 2)
    digest, total = hashlib.sha256(), 0
    try:
        with path.open("rb") as stream:
            while not decoder.eof:
                chunk = stream.read(1024 * 1024) if decoder.needs_input else b""
                require(chunk or not decoder.needs_input, "truncated XZ archive")
                data = decoder.decompress(chunk, max_length=1024 * 1024)
                total += len(data)
                require(total <= RAW_LIMIT, "uncompressed userland exceeds budget")
                digest.update(data)
            require(not decoder.unused_data and not stream.read(1), "trailing XZ data")
    except lzma.LZMAError as exc:
        raise ValueError("invalid userland XZ stream") from exc
    return dict(bytes=total, sha256=digest.hexdigest())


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
    require(b"QT_QPA_FB_DRM" in (dest / "lib/qt6/plugins/platforms/libqlinuxfb.so").read_bytes()
            and (dest / "lib/libdrm.so.2").is_file(),
            "Topaz requires linuxfb with DRM dumb buffer support and libdrm")
    (dest / "bin/qt.conf").write_text("[Paths]\nPrefix=../lib/qt6\nPlugins=plugins\nQmlImports=qml\n")
    (dest / "fonts.conf").write_text('<fontconfig><dir>/opt/orca/fonts</dir>'
                                     '<cachedir prefix="xdg">fontconfig</cachedir></fontconfig>\n')


def write_archive(tar, output, build_id, client=None, *, debug_binary=None):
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
    add("sbin/orca-usb-log", stat.S_IFREG | 0o700, USB_LOG.read_bytes())
    if debug_binary is not None:
        add("sbin/orca-usb-debug", stat.S_IFREG | 0o700, debug_binary)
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
                kernel=kernel.SPEC["linux"], storage="ram", compression=compression(),
                device="NOT_TESTED", boot="NOT_TESTED")


def manifest(folder, info):
    path = folder / ARCHIVE
    require(0 < path.stat().st_size < 128 * 1024 ** 2, "archive exceeds reference boot budget")
    return {**info, "archive": ARCHIVE, "bytes": path.stat().st_size, "sha256": kernel.digest(path),
            "uncompressed": archive_info(path)}


def verify(folder, info):
    require({p.name for p in folder.iterdir()} == {ARCHIVE, CONFIG.name, "manifest.json", "SHA256SUMS"}
            and all(p.is_file() and not p.is_symlink() for p in folder.iterdir()), "unexpected artifact set")
    require((folder / "SHA256SUMS").read_text() == kernel.checksums(folder), "invalid userland checksums")
    require((folder / CONFIG.name).read_bytes() == CONFIG.read_bytes(), "different kernel fragment")
    require(json.loads((folder / "manifest.json").read_text()) == manifest(folder, info),
            "different userland inputs or archive")


def build(output, base, shell, info, *, prepared_client=None, profile="ubuntu-24.04"):
    require(os.geteuid() != 0 and not output.exists(), "use a new directory as a regular user")
    with tempfile.TemporaryDirectory(prefix="orca-topaz-") as tmp:
        stage = Path(tmp) / "stage"
        stage.mkdir()
        client = Path(tmp) / "client" if shell else prepared_client
        require(bool(client) == bool(info["shell"]), "missing or unexpected Qt client")
        if shell:
            prepare_client(shell, client)
        raw = Path(tmp) / "userland.cpio"
        debug_binary = topaz_debug.build(Path(tmp) / "debug-build", profile=profile)
        with tarfile.open(base / rootfs.TAR, "r:") as tar, raw.open("xb") as stream:
            write_archive(tar, stream, info["build_id"], client, debug_binary=debug_binary)
        require(0 < raw.stat().st_size <= RAW_LIMIT, "uncompressed userland exceeds budget")
        executable, env = prepare_xz(Path(tmp))
        with (stage / ARCHIVE).open("xb") as stream:
            subprocess.run([executable, *XZ_OPTIONS, "--stdout", raw], env=env,
                           stdout=stream, check=True, timeout=900)
        require(archive_info(stage / ARCHIVE) == dict(bytes=raw.stat().st_size, sha256=kernel.digest(raw)),
                "compressed userland differs from source CPIO")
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
