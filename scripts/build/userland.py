"""Package the verified ORCA ARM64 client for a local UserLAnd X11 desktop."""

import argparse
import gzip
import hashlib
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
import shell_arm64

RUN = ROOT / "system/userland/run.sh"
RUNTIME = "orca-phone-runtime.tar"
BUNDLE = "orca-userland-arm64.tar.gz"
LOADER = "ld-musl-aarch64.so.1"
PRIVATE_PATHS = {"libproxy.so.1": "/usr/lib/libproxy", "libpxbackend-1.0.so": "/usr/lib/libproxy",
                 "libLLVM.so.23.1": "/usr/lib/llvm23"}
PLUGINS = ("platforms/libqxcb.so", "imageformats/libqsvg.so", "iconengines/libqsvgicon.so")
MODULES = ("QML", "QtCore", "QtQml", "QtQml/Models", "QtQml/WorkerScript", "QtQuick", "QtQuick/Window",
           "QtQuick/Layouts", "QtQuick/Templates", "QtQuick/Controls", "QtQuick/Controls/impl",
           "QtQuick/Controls/Basic", "QtQuick/Controls/Basic/impl")


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def verified_inputs(folder):
    sums = (folder / "SHA256SUMS").read_text().splitlines()
    for name in ("manifest.json", "orca-shell", RUNTIME):
        path = folder / name
        require(path.is_file() and not path.is_symlink() and f"{digest(path)}  {name}" in sums,
                f"missing or corrupt {name}")
    manifest = json.loads((folder / "manifest.json").read_text())
    require(manifest["project"] == "ORCA" and manifest["qt"] == shell_arm64.profile()["qt_version"]
            and manifest["runtime_kind"] == "testing-sysroot" and manifest["runtime"] == RUNTIME
            and manifest["target"] == "aarch64-linux-musl" and manifest["android_images"] is False,
            "expected an ORCA ARM64 phone test runtime")
    sources = [*shell_arm64.SOURCES, shell_arm64.PHONE]
    if manifest["waydroid_cli"]:
        sources.append(shell_arm64.ANDROID)
    source = digest_files(ROOT, sources)
    require(manifest["source_sha256"] == source and manifest["build_id"] == "qt-arm64-" + source[:12],
            "client sources changed, rebuild with --phone-apps")
    return manifest


def copy_member(archive, name, dest):
    # Flatten library SONAME links. Never recreate a link, device or an archive path.
    entry = archive.getmember(name)
    if entry.issym():
        require(re.fullmatch(r"[A-Za-z0-9_+.-]+", entry.linkname), "invalid library link")
        entry = archive.getmember(str(Path(name).with_name(entry.linkname)))
    limit = 192 if name == "usr/lib/libLLVM.so.23.1" else 64
    require(entry.isfile() and 0 < entry.size <= limit * 1024 * 1024, f"invalid file {name}")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with archive.extractfile(entry) as member, dest.open("xb") as out:
        shutil.copyfileobj(member, out)


def needed(path, dest):
    info = subprocess.check_output(["readelf", "-hdW", path], env=dict(os.environ, LC_ALL="C"),
                                   text=True, timeout=15)
    require(re.search(r"Machine:\s+AArch64", info) and "(RPATH)" not in info, f"unexpected ELF {path.name}")
    for runpath in re.findall(r"\(RUNPATH\).*?\[(.*?)\]", info):
        # Preserve Alpine's known ELF search paths. The musl launcher resolves
        # every dependency from the bundle before these fallback paths.
        if runpath == PRIVATE_PATHS.get(path.name):
            continue
        require(re.fullmatch(r"\$ORIGIN(?:/\.\.)*/?", runpath)
                and (path.parent / runpath.removeprefix("$ORIGIN").lstrip("/")).resolve() == dest / "lib",
                f"unexpected library search path {path.name}")
    names = re.findall(r"\(NEEDED\).*?\[(.*?)\]", info)
    require(all(re.fullmatch(r"lib[A-Za-z0-9_+.-]+", name) for name in names), "invalid SONAME")
    return names


def select_files(archive, dest, plugins=PLUGINS):
    copy_member(archive, "usr/bin/orca-shell", dest / "bin/orca-shell")
    copy_member(archive, "lib/" + LOADER, dest / "lib" / LOADER)
    for plugin in plugins:
        copy_member(archive, "usr/lib/qt6/plugins/" + plugin, dest / "lib/qt6/plugins" / plugin)
    for font in ("DejaVuSans.ttf", "DejaVuSans-Bold.ttf"):
        copy_member(archive, "usr/share/fonts/dejavu/" + font, dest / "fonts" / font)
    members = set(archive.getnames())
    require(len(members) == len(archive.getmembers()), "duplicate runtime member")
    for name in members:
        if re.fullmatch(r"usr/share/icu/[0-9.]+/icudt[0-9]+l.dat", name):
            copy_member(archive, name, dest / "icu" / Path(name).name)
        if name.startswith("usr/lib/qt6/qml/"):
            path = Path(name.removeprefix("usr/lib/qt6/qml/"))
            if str(path.parent) in MODULES and re.fullmatch(r"qmldir|[A-Za-z0-9_]+\.(?:qml|so|js)", path.name):
                copy_member(archive, name, dest / "lib/qt6/qml" / path)
    require((dest / "icu").is_dir() and all((dest / "lib/qt6/qml" / mod / "qmldir").is_file() for mod in MODULES),
            "incomplete ICU data or QML imports")
    # The PIN implementation loads OpenSSL dynamically. The musl loader supplies libc itself.
    pending = {"libcrypto.so.3"}
    for path in [dest / "bin/orca-shell", dest / "lib" / LOADER, *dest.rglob("*.so")]:
        pending.update(needed(path, dest))
    while pending:
        lib = pending.pop()
        path = dest / "lib" / lib
        if path.exists() or lib == "libc.musl-aarch64.so.1":
            continue
        if lib == "libpxbackend-1.0.so":
            name = "usr/lib/libproxy/" + lib
        else:
            name = "usr/lib/" + lib if "usr/lib/" + lib in members else "lib/" + lib
        copy_member(archive, name, path)
        pending.update(needed(path, dest))


def pack(directory, output):
    files = sorted(f for f in directory.rglob("*") if f.is_file())
    sums = directory / "SHA256SUMS"
    sums.write_text("".join(f"{digest(f)}  {f.relative_to(directory)}\n" for f in files))
    with output.open("xb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0, compresslevel=3) as gz:
        with tarfile.open(mode="w|", fileobj=gz, format=tarfile.GNU_FORMAT) as tar:
            for path in [*files, sums]:
                name = path.relative_to(directory).as_posix()
                item = tarfile.TarInfo("orca-userland/" + name)
                item.size = path.stat().st_size
                item.mode = 0o700 if name in ("run", "bin/orca-shell", "lib/" + LOADER) else 0o600
                with path.open("rb") as file:
                    tar.addfile(item, file)


def build(folder, output):
    require(os.geteuid() != 0 and not output.exists(), "run as a regular user with a new output directory")
    client = verified_inputs(folder)
    with tempfile.TemporaryDirectory(prefix="orca-userland-") as work:
        dest = Path(work) / "client"
        with tarfile.open(folder / RUNTIME, "r:") as runtime:
            select_files(runtime, dest)
        require(digest(dest / "bin/orca-shell") == digest(folder / "orca-shell"), "mixed shell and runtime")
        shutil.copyfile(RUN, dest / "run")
        (dest / "bin/qt.conf").write_text("[Paths]\nPrefix=../lib/qt6\nPlugins=plugins\nQmlImports=qml\n")
        (dest / "fonts.conf").write_text('<fontconfig><dir prefix="relative">fonts</dir>'
                                         '<cachedir prefix="xdg">fontconfig</cachedir></fontconfig>\n')
        info = dict(project="ORCA", profile="userland-x11", build_id=client["build_id"], qt=client["qt"],
                    target=client["target"], source_sha256=client["source_sha256"],
                    packaging_sha256=digest_files(ROOT, [RUN, Path(__file__).resolve()]),
                    renderer="software", device="NOT_TESTED")
        (dest / "manifest.json").write_text(json.dumps(info, indent=2, sort_keys=True) + "\n")
        package = Path(work) / BUNDLE
        pack(dest, package)
        checksum = digest(package)
        output.mkdir(parents=True)
        shutil.copyfile(package, output / BUNDLE)
        require(checksum == digest(output / BUNDLE), "output checksum mismatch")
        (output / "SHA256SUMS").write_text(f"{checksum}  {BUNDLE}\n")
        print(f"{checksum}  {output / BUNDLE}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--shell", type=Path, required=True, help="shell_arm64.py output with --phone-apps")
    args = parser.parse_args()
    build(args.shell, args.output)
