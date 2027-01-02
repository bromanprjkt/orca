"""Build the ORCA console base from upstream source with a pinned Buildroot."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

import rust_toolchain
from source_tools import fetch

ROOT = Path(__file__).resolve().parents[2]
LOCK = ROOT / "build/native/source-base.json"
GPU_FIRMWARE_LOCK = ROOT / "build/firmware/topaz.json"
EXTERNAL = LOCK.parent / "external"
RADIO_HEADER = ROOT / "device/xiaomi/redmi-note-12-4g/kernel/include/linux/soc/qcom/mdt-elf64.h"
SOURCES = [Path(__file__).resolve(), LOCK, GPU_FIRMWARE_LOCK, ROOT / "build/firmware/native-tools.json",
           RADIO_HEADER, ROOT / "LICENSES/GPL-2.0",
           ROOT / "scripts/build/source_tools.py", ROOT / "build/platform/orca.json",
           ROOT / "LICENSES/qcom-firmware-license.txt", ROOT / "LICENSES/qcom-firmware-notice.txt",
           Path(rust_toolchain.__file__).resolve(), rust_toolchain.LOCK,
           ROOT / ".github/workflows/native-platform.yml",
           *sorted(EXTERNAL.rglob("*")), *sorted((ROOT / "core").rglob("*")),
           *sorted((ROOT / "framework").rglob("*")), *sorted((ROOT / "graphics").rglob("*")),
           *sorted((ROOT / "runtime").rglob("*")), *sorted((ROOT / "ui/native").rglob("*")),
           *sorted((ROOT / "system/native").rglob("*")), *sorted((ROOT / "system/debug").rglob("*")),
           *sorted((ROOT / "applications/native").rglob("*"))]
SOURCES = [path for path in SOURCES if path.is_file()]
FRAMEWORK_HEADERS = {name: ROOT / ("framework/" + name) for name in
                     ("include/orca/power.h", "include/orca/graphics.h")}
FRAMEWORK_LIBRARIES = {
    "lib/liborca-core.a": {"orca_power_read"},
    "lib/liborca-graphics.a": {"orca_graphics_surface_init", "orca_graphics_fill_rect", "orca_graphics_blit"},
}
NATIVE_HEADERS = {name: ROOT / ("framework/" + name) for name in
                  ("include/orca/application.h", "include/orca/surface.h", "include/orca/ui.h")}
NATIVE_LIBRARIES = {
    "lib/liborca-runtime.a": {"orca_application_" + name for name in
                                ("read_metadata", "launch", "poll", "wait", "signal", "terminate", "destroy")},
    "lib/liborca-surface.a": {"orca_surface_" + name for name in
                                ("connect", "adopt", "graphics", "id", "is_system", "present",
                                 "wait_event", "set_locked", "activate", "home", "close")},
    "lib/liborca-ui.a": {"orca_ui_" + name for name in
                           ("init", "clear", "panel", "text_width", "text", "button",
                            "contains", "press", "release", "cancel")},
}
NATIVE_APPLICATIONS = ("org.orca.calculator", "org.orca.terminal")
NATIVE_PROGRAMS = ("usr/bin/orca-compositor", "usr/bin/orca-system-ui",
                   "usr/libexec/orca/topaz-session", "usr/libexec/orca/usb-debug",
                   "usr/libexec/orca/radio-mdt-validate",
                   *("usr/lib/orca/applications/" + name + "/orca-" + name.rsplit(".", 1)[-1]
                     for name in NATIVE_APPLICATIONS))
NATIVE_GPU_PROGRAMS = ("usr/libexec/orca/gpu-vendor-table", "usr/sbin/dmsetup")
NATIVE_GPU_LIBRARIES = {"libEGL.so.1", "libGLESv2.so.2", "libgbm.so.1", "libdrm.so.2"}
# The pinned Mesa recipe links EGL/GBM to this shared Gallium library.
NATIVE_GPU_DRIVER = "libgallium-26.2.8.so"
NATIVE_RADIO_LINKS = {
    "usr/lib/firmware/qcom/xiaomi/topaz/" + name: "/run/orca/radio-firmware/image/" + name
    for name in ("modem.mdt", *(f"modem.b{index:02d}" for index in range(100)))
}

NATIVE_SCRIPTS = {
    "usr/libexec/orca/native-ui-check": EXTERNAL / "native-ui-check",
    "usr/libexec/orca/topaz-init": ROOT / "system/native/topaz-init.sh",
    "usr/libexec/orca/topaz-debug": ROOT / "system/native/topaz-debug.sh",
    "usr/libexec/orca/usb-log": ROOT / "system/native/usb-log.sh",
    "etc/init.d/orca-topaz": ROOT / "system/native/topaz-service",
    "etc/init.d/orca-native-debug": ROOT / "system/native/topaz-debug-service",
    "usr/libexec/orca/gpu-firmware": ROOT / "system/native/gpu-firmware.sh",
    "etc/init.d/orca-gpu-firmware": ROOT / "system/native/gpu-firmware-service",
    "usr/libexec/orca/radio-firmware": ROOT / "system/native/radio-firmware.sh",
    "etc/init.d/orca-radio": ROOT / "system/native/radio-service",
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def run_logged(command, environment, log, timeout):
    try:
        subprocess.run(command, env=environment, stdout=log, stderr=subprocess.STDOUT,
                       check=True, timeout=timeout)
    except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
        log.flush()
        with Path(log.name).open("rb") as recorded:
            recorded.seek(max(0, recorded.seek(0, os.SEEK_END) - 32768))
            tail = recorded.read().decode("utf-8", errors="replace").splitlines()[-60:]
        print("Build command failed. Final log lines follow.", file=sys.stderr)
        for line in tail:
            print(re.sub(r"[\x00-\x08\x0b-\x1f\x7f]", "?", line), file=sys.stderr)
        raise
    finally:
        log.flush()


def stable_tar_metadata(item, epoch):
    # TarInfo may retain its owning TarFile and the live output stream.
    # Metadata normalization needs a shallow copy of the record only.
    return item.replace(uid=0, gid=0, uname="root", gname="root", mtime=epoch, deep=False)


def source_digest():
    hashes = {str(path.relative_to(ROOT)): digest(path) for path in SOURCES}
    return hashlib.sha256(json.dumps(hashes, sort_keys=True).encode()).hexdigest()


def stage_sources(selected):
    for part in ("core", "framework", "graphics", "runtime", "ui/native",
                 "applications/native", "system/native", "system/debug"):
        (selected / part).parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(ROOT / part, selected / part)
    for source in (RADIO_HEADER, ROOT / "LICENSES/GPL-2.0"):
        destination = selected / source.relative_to(ROOT)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)


def prepare_gpu_firmware(selected):
    """Stage the redistributable pinned SQE only. Device ZAP is never bundled."""
    spec = json.loads(GPU_FIRMWARE_LOCK.read_text())
    require(re.fullmatch(r"[0-9a-f]{40}", spec["revision"])
            and spec["repository"] == "https://gitlab.com/kernel-firmware/linux-firmware",
            "unexpected GPU firmware origin")
    require(set(spec["firmware"]) == {"qcom/a630_sqe.fw"}, "unexpected shared GPU firmware")
    item = spec["firmware"]["qcom/a630_sqe.fw"]
    require(item["path"] == "qcom/a630_sqe.fw" and item["license"] == "LicenseRef-LICENSE.qcom",
            "unexpected SQE path or license")
    cache = os.environ.get("ORCA_FIRMWARE_INPUTS")
    if cache:
        source = Path(cache) / "a630_sqe.fw"
        require(source.is_file() and not source.is_symlink() and source.stat().st_size == item["bytes"],
                "unsafe local SQE input")
        data = source.read_bytes()
    else:
        data = fetch(dict(item, url=spec["repository"] + "/-/raw/" + spec["revision"] + "/" + item["path"]))
    require(len(data) == item["bytes"] and hashlib.sha256(data).hexdigest() == item["sha256"],
            "GPU SQE firmware checksum mismatch")
    directory = selected / "system/native/firmware"
    require(not directory.exists(), "GPU firmware staging already exists")
    (directory / "qcom").mkdir(parents=True)
    (directory / item["path"]).write_bytes(data)
    (directory / item["path"]).chmod(0o644)
    require(set(spec["notices"]) == {"qcom-firmware-license.txt", "qcom-firmware-notice.txt"},
            "unexpected GPU notices")
    for name, notice in spec["notices"].items():
        content = (ROOT / "LICENSES" / name).read_bytes()
        require(hashlib.sha256(content).hexdigest() == notice["sha256"], "GPU firmware notice checksum mismatch")
        (directory / name).write_bytes(content)
        (directory / name).chmod(0o644)


def readelf_report(path, options):
    process = subprocess.run(["readelf", options, path], text=True, capture_output=True, timeout=15)
    require(process.returncode == 0 and not process.stderr.strip(), "native ELF inspection failed")
    return process.stdout


def acquire(directory, offline=None):
    spec = json.loads(LOCK.read_text())["buildroot"]
    filename = "buildroot-" + spec["version"] + ".tar.xz"
    source = (offline / filename) if offline else directory / filename
    if not offline:
        require(spec["url"].startswith("https://"), "HTTPS required")
        with urllib.request.urlopen(spec["url"], timeout=90) as response, source.open("xb") as output:
            require(response.url.startswith("https://"), "HTTPS redirect required")
            count = 0
            while data := response.read(1024 * 1024):
                count += len(data)
                require(count <= 16 * 1024 * 1024, "Buildroot archive exceeds limit")
                output.write(data)
    require(source.is_file() and not source.is_symlink() and source.stat().st_size <= 16 * 1024 * 1024,
            "unsafe Buildroot archive")
    require(digest(source) == spec["sha256"], "Buildroot checksum mismatch")
    prefix = "buildroot-" + spec["version"]
    with tarfile.open(source, "r:xz") as archive:
        members = archive.getmembers()
        require(len(members) <= 100000 and sum(item.size for item in members) <= 512 * 1024 * 1024,
                "Buildroot extraction exceeds limit")
        require(all(PurePosixPath(item.name).parts[0] == prefix for item in members), "wrong source prefix")
        def source_filter(item, destination):
            if item.issym() and item.linkname.startswith("/"):
                # Skeleton links address the eventual target root. Represent them
                # relatively inside the extracted skeleton so they cannot escape.
                require("/skeleton/" in item.name, "unexpected absolute source link")
                skeleton = item.name.rsplit("/skeleton/", 1)[0] + "/skeleton"
                target = skeleton + item.linkname
                item = item.replace(linkname=os.path.relpath(target, str(PurePosixPath(item.name).parent)))
            return tarfile.data_filter(item, destination)
        archive.extractall(directory, filter=source_filter)
    return directory / prefix


def check_config(text):
    required = {"BR2_aarch64=y", "BR2_TOOLCHAIN_BUILDROOT=y", "BR2_TOOLCHAIN_BUILDROOT_MUSL=y",
                "BR2_INIT_OPENRC=y", "BR2_PACKAGE_ORCA_CORE=y", "BR2_PACKAGE_ORCA_GRAPHICS=y", "BR2_REPRODUCIBLE=y",
                "BR2_DOWNLOAD_FORCE_CHECK_HASHES=y", "BR2_TARGET_ROOTFS_CPIO=y",
                "BR2_TARGET_ROOTFS_TAR=y", "BR2_DEFAULT_KERNEL_VERSION=\"7.3.11\"",
                "BR2_TOOLCHAIN_BUILDROOT_CXX=y", "BR2_PACKAGE_HOST_RUSTC=y", "BR2_PACKAGE_HOST_RUST_BIN=y"}
    if json.loads(LOCK.read_text()).get("native_components", False):
        required.add("BR2_PACKAGE_ORCA_NATIVE=y")
    require(required <= set(text.splitlines()), "native configuration lost required options")
    for forbidden in ("BR2_LINUX_KERNEL=y", "BR2_PACKAGE_QT6=y", "BR2_PACKAGE_XWAYLAND=y",
                      "BR2_PACKAGE_APK_TOOLS=y", "BR2_TARGET_ENABLE_ROOT_LOGIN=y"):
        require(forbidden not in text.splitlines(), "unexpected native profile option " + forbidden)


def check_core_elf(data):
    report = elf_report(data, program=True)
    needed = re.findall(r"\(NEEDED\).*?\[([^]\n]+)\]", report)
    require('libc.so' in needed and len(needed) == len(set(needed))
            and set(needed) <= {'libc.so', 'libgcc_s.so.1'}, 'different Core dependencies')


def elf_report(data, program=False):
    require(len(data) >= 64 and data[:7] == b"\x7fELF\x02\x01\x01"
            and data[16:18] == b"\x03\x00" and data[18:20] == b"\xb7\x00",
            "native object is not AArch64 ELF DYN")
    require(not program or int.from_bytes(data[24:32], "little") != 0, "missing ELF entry point")
    with tempfile.TemporaryDirectory(prefix="orca-core-elf-") as temporary:
        executable = Path(temporary) / "object"
        executable.write_bytes(data)
        report = readelf_report(executable, "-hldW")
    require(re.search(r"Machine:\s+AArch64", report) and re.search(r"Type:\s+DYN\b", report),
            "wrong native ELF architecture or type")
    interpreters = re.findall(r"\[Requesting program interpreter: ([^]\n]+)\]", report)
    require(interpreters == ["/lib/ld-musl-aarch64.so.1"] if program else not interpreters,
            "wrong native loader")
    require("libQt" not in report and "libapk" not in report
            and not re.search(r"RPATH|RUNPATH|libc\.so\.6", report), "wrong native dependencies")
    return report


def check_rootfs(path, build_id=None, native_components=False, native_gpu=False):
    required = {"etc/inittab", "etc/os-release", "usr/bin/orca-power",
                "usr/share/orca/platform-status", "etc/shadow", "etc/passwd",
                "usr/bin/busybox", "usr/bin/stat", "usr/bin/timeout",
                "usr/sbin/openrc", "usr/sbin/openrc-run",
                "usr/bin/rc-status", "usr/sbin/rc-service",
                "sbin/init", "bin/sh", "lib/ld-musl-aarch64.so.1",
                "usr/libexec/orca/native-ready", "etc/runlevels/default/orca-native-check"}
    if native_components:
        required |= set(NATIVE_PROGRAMS) | set(NATIVE_SCRIPTS)
        required |= {"usr/lib/orca/applications/" + name + "/application.conf" for name in NATIVE_APPLICATIONS}
    if native_gpu:
        required |= set(NATIVE_GPU_PROGRAMS)
    with tarfile.open(path, "r:") as archive:
        entries = {}
        members = archive.getmembers()
        require(len(members) <= 100000 and sum(item.size for item in members) <= 512 * 1024 * 1024,
                "native rootfs exceeds limit")
        for item in members:
            name = item.name.removeprefix("./")
            parts = PurePosixPath(name).parts
            require(not name.startswith("/") and ".." not in parts, "unsafe rootfs path")
            require(name not in entries, "duplicate rootfs entry")
            entries[name] = item
            require(item.uid == 0 and item.gid == 0, "unexpected native owner")
            require(not item.mode & 0o6000, "unexpected set-id program")
            require(not item.isdev() or item.ischr() and
                    (name, item.devmajor, item.devminor) in (("dev/console", 5, 1), ("dev/null", 1, 3)),
                    "unexpected device node")
            require(not item.isfifo(), "unexpected FIFO")
            require(not item.islnk() or not item.linkname.startswith("/") and
                    ".." not in PurePosixPath(item.linkname).parts, "unsafe hardlink")

        def resolve(name):
            pending, done, links = list(PurePosixPath(name).parts), [], 0
            while pending:
                part = pending.pop(0)
                if part in ("", ".", "/"):
                    continue
                if part == "..":
                    require(done, "native link escapes root")
                    done.pop()
                    continue
                done.append(part)
                current = "/".join(done)
                require(current in entries, "incomplete native rootfs: " + current)
                entry = entries[current]
                if entry.issym() or entry.islnk():
                    links += 1
                    require(links <= 32, "native link cycle")
                    target = entry.linkname
                    if entry.islnk() or target.startswith("/"):
                        done = []
                    else:
                        done.pop()
                    pending = list(PurePosixPath(target).parts) + pending
                elif pending:
                    require(entry.isdir(), "native path traverses file")
            return "/".join(done)

        for name in required:
            resolve(name)
        for name, target in (("bin", "usr/bin"), ("sbin", "usr/sbin"), ("lib", "usr/lib")):
            require(name in entries and entries[name].issym() and entries[name].linkname == target,
                    "different merged usr layout")
        require(not any("apk" in PurePosixPath(name).parts or name == "etc/alpine-release"
                        for name in entries), "Alpine payload in native rootfs")

        def read(name, maximum=65536):
            entry = entries[resolve(name)]
            require(entry.isfile() and entry.size <= maximum, "invalid rootfs record")
            return archive.extractfile(entry).read()

        identity = read("etc/os-release").decode()
        require("ID=orca" in identity.splitlines() and "Alpine" not in identity, "wrong OS identity")
        require(build_id is None or "BUILD_ID=" + build_id in identity.splitlines(), "wrong native build identity")
        require(read("etc/inittab") == (EXTERNAL / "inittab").read_bytes(), "different ORCA inittab")
        for name, source in (("usr/libexec/orca/native-ready", "native-ready"),
                             ("etc/init.d/orca-native-check", "orca-native-check")):
            require(read(name) == (EXTERNAL / source).read_bytes() and entries[resolve(name)].mode & 0o111,
                    "different native readiness script")
        if native_components:
            for name, source in NATIVE_SCRIPTS.items():
                require(read(name) == source.read_bytes() and entries[resolve(name)].mode == 0o755,
                        "different native profile script")
            for name, target in NATIVE_RADIO_LINKS.items():
                require(name in entries and entries[name].issym() and entries[name].linkname == target,
                        "different native radio firmware link")
        accounts = [line.split(b":") for line in read("etc/passwd").splitlines()]
        roots = [fields for fields in accounts if fields[0] == b"root"]
        require(len(roots) == 1 and len(roots[0]) == 7 and roots[0][2:4] == [b"0", b"0"]
                and all(len(fields) == 7 and (fields[2] != b"0" or fields[0] == b"root")
                        for fields in accounts), "invalid root account")
        shadow = [line.split(b":") for line in read("etc/shadow").splitlines()]
        roots = [fields for fields in shadow if fields[0] == b"root"]
        require(len(roots) == 1 and len(roots[0]) == 9 and roots[0][1] in (b"!", b"*"),
                "root account unlocked or missing")
        require(entries[resolve("etc/shadow")].mode == 0o600, "unsafe shadow permissions")
        require(resolve("sbin/init") == resolve("bin/sh") == "usr/bin/busybox", "wrong native PID 1 or shell")
        require(all(resolve("usr/bin/" + name) == "usr/bin/busybox" for name in ("stat", "timeout")),
                "different required BusyBox applet links")
        require(resolve("lib/ld-musl-aarch64.so.1") == "usr/lib/libc.so", "different native libc layout")
        reports = [elf_report(read("lib/ld-musl-aarch64.so.1", 4 * 1024 * 1024))]
        programs = ("usr/bin/orca-power", "usr/bin/busybox", "usr/sbin/openrc", "usr/sbin/openrc-run",
                    "usr/bin/rc-status", "usr/sbin/rc-service") + (NATIVE_PROGRAMS if native_components else ())
        if native_gpu:
            programs += NATIVE_GPU_PROGRAMS
        for name in programs:
            entry = entries[resolve(name)]
            require(entry.mode & 0o111 and not entry.mode & 0o022, "unsafe native executable")
            data = read(name, 4 * 1024 * 1024)
            if name == "usr/bin/orca-power":
                check_core_elf(data)
            report = elf_report(data, program=True)
            if native_gpu and name == "usr/bin/orca-compositor":
                require(NATIVE_GPU_LIBRARIES <= set(re.findall(r"\(NEEDED\).*?\[([^]\n]+)\]", report)),
                        "native compositor missing GPU dependencies")
            reports.append(report)
        if native_components:
            for name in ("usr", "usr/lib", "usr/lib/orca", "usr/lib/orca/applications",
                         *("usr/lib/orca/applications/" + name for name in NATIVE_APPLICATIONS)):
                require(name in entries and entries[name].isdir() and not entries[name].mode & 0o022,
                        "unsafe native application directory")
            metadata = tuple("usr/lib/orca/applications/" + name + "/application.conf" for name in NATIVE_APPLICATIONS)
            for name in (*NATIVE_PROGRAMS, *metadata):
                require(entries[name].isfile() and not entries[name].islnk() and not entries[name].issym()
                        and not entries[name].mode & 0o022, "unsafe native application file")
            for application in NATIVE_APPLICATIONS:
                name = "usr/lib/orca/applications/" + application + "/application.conf"
                require(read(name) == (ROOT / "applications/native" / application / "application.conf").read_bytes()
                        and not entries[resolve(name)].mode & 0o022, "different or unsafe native application metadata")
        if native_gpu:
            require(native_components, "GPU profile requires native components")
            for library in sorted(NATIVE_GPU_LIBRARIES):
                reports.append(elf_report(read("usr/lib/" + library, 64 * 1024 * 1024)))
            driver = resolve("usr/lib/" + NATIVE_GPU_DRIVER)
            reports.append(elf_report(read(driver, 64 * 1024 * 1024)))
            require(not entries[driver].mode & 0o022, "unsafe GPU Gallium library")
            firmware = json.loads(GPU_FIRMWARE_LOCK.read_text())
            for name, item in firmware["firmware"].items():
                content = read("usr/lib/firmware/" + name, 1024 * 1024)
                require(len(content) == item["bytes"] and hashlib.sha256(content).hexdigest() == item["sha256"],
                        "wrong native GPU firmware")
            for name, item in firmware["notices"].items():
                require(hashlib.sha256(read("usr/share/licenses/orca-firmware/" + name)).hexdigest() == item["sha256"],
                        "wrong native GPU notice")
        visited = set()
        while reports:
            report = reports.pop()
            for library in re.findall(r"\(NEEDED\).*?\[([^]\n]+)\]", report):
                require(re.fullmatch(r"lib[a-zA-Z0-9_.+-]+\.so(?:\.[0-9]+)*", library),
                        "unsafe native library dependency")
                name = resolve("usr/lib/" + library)
                if name not in visited:
                    visited.add(name)
                    require(len(visited) <= 64 and not entries[name].mode & 0o022, "unsafe native library")
                    reports.append(elf_report(read(name, 64 * 1024 * 1024 if native_gpu else 4 * 1024 * 1024)))
        for name in entries:
            if name.startswith("etc/runlevels/") and not entries[name].isdir():
                service = entries[resolve(name)]
                require(service.isfile() and service.mode & 0o111, "invalid OpenRC runlevel service")


def check_framework(path, native_components=False):
    headers = FRAMEWORK_HEADERS | (NATIVE_HEADERS if native_components else {})
    libraries = FRAMEWORK_LIBRARIES | (NATIVE_LIBRARIES if native_components else {})
    with tarfile.open(path, "r:") as archive, tempfile.TemporaryDirectory(prefix="orca-interface-") as temporary:
        entries = archive.getmembers()
        require(len(entries) == len(headers) + len(libraries)
                and {item.name for item in entries} == headers.keys() | libraries.keys(),
                "different native interface set")
        for item in entries:
            require(item.isfile() and item.mode == 0o644 and item.size <= 128 * 1024 * 1024,
                    "unsafe native interface")
            data = archive.extractfile(item).read()
            if item.name in headers:
                require(data == headers[item.name].read_bytes(), "different native header")
                continue
            require(data.startswith(b"!<arch>\n"), "not a native static library")
            library = Path(temporary) / PurePosixPath(item.name).name
            library.write_bytes(data)
            report = readelf_report(library, "-hW")
            machines = re.findall(r"Machine:\s+([^\n]+)", report)
            types = re.findall(r"Type:\s+(\S+)", report)
            require(machines and set(machines) == {"AArch64"} and set(types) == {"REL"}
                    and len(machines) == len(types), "wrong native library architecture")
            symbols = readelf_report(library, "-sW")
            exported = set(re.findall(r"^\s*\d+:\s+[0-9a-f]+\s+\d+\s+FUNC\s+GLOBAL\s+DEFAULT\s+\d+\s+(\S+)$",
                                      symbols, re.M))
            require({name for name in exported if name.startswith("orca_")} == libraries[item.name],
                    "different native C ABI")


def verify(output):
    report = json.loads((output / "manifest.json").read_text())
    required = {"manifest.json", "buildroot.config", "build.log", "SHA256SUMS"}
    require(report["verification"] in ("CONFIGURATION_ONLY", "COMPILED"), "invalid native build status")
    if report["verification"] == "COMPILED":
        required |= {"rootfs.tar", "rootfs.cpio.gz", "licenses.tar", "framework.tar"}
    require({path.name for path in output.iterdir()} == required, "different native artifact set")
    require(all(path.is_file() and not path.is_symlink()
                and path.stat().st_size <= (1024 if path.name == "licenses.tar" else 512) * 1024 * 1024
                for path in output.iterdir()), "unsafe native artifact")
    sums = "".join(f"{digest(path)}  {path.name}\n" for path in sorted(output.iterdir())
                   if path.name != "SHA256SUMS")
    require((output / "SHA256SUMS").read_text() == sums, "native artifact checksum mismatch")
    require(report["project"] == "ORCA" and report["target"] == "aarch64-linux-musl"
            and report["kind"] == "source-built-console" and report["prebuilt_distribution_packages"] is False
            and report["native_ui"] is False and report["boot"] == "NOT_TESTED", "wrong native profile")
    require(report["recipe"] == json.loads(LOCK.read_text()) and report["source_sha256"] == source_digest(),
            "different native source or recipe")
    components = bool(report["recipe"].get("native_components", False))
    require(report.get("native_components", False) is components, "different native components")
    require(report["build_id"] == "native-" + report["source_sha256"][:12], "wrong native build ID")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        require(report["revision"] == os.environ["GITHUB_SHA"], "different native revision")
    check_config((output / "buildroot.config").read_text())
    if report["verification"] == "COMPILED":
        check_rootfs(output / "rootfs.tar", report["build_id"], components,
                     "BR2_PACKAGE_ORCA_NATIVE_GPU=y" in (output / "buildroot.config").read_text().splitlines())
        check_framework(output / "framework.tar", components)
    return report


def build(output, offline=None, configure_only=False, jobs=2):
    require(os.geteuid() != 0 and not output.exists(), "use a new output directory as a regular user")
    require(1 <= jobs <= 4, "job count must be between 1 and 4")
    require(os.access(EXTERNAL / "post-build.sh", os.X_OK), "native post-build hook is not executable")
    minimum = 256 * 1024 ** 2 if configure_only else 8 * 1024 ** 3
    require(shutil.disk_usage(tempfile.gettempdir()).free >= minimum, "insufficient build workspace")
    spec = json.loads(LOCK.read_text())
    source = source_digest()
    output.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="orca-source-base-") as temporary, (output / "build.log").open("w") as log:
        work = Path(temporary)
        tree = acquire(work, offline)
        rust_toolchain.check_buildroot(tree)
        selected = work / "source"
        stage_sources(selected)
        target = work / "output"
        environment = dict(os.environ, LC_ALL="C", TZ="UTC",
                           SOURCE_DATE_EPOCH=str(spec["source_date_epoch"]),
                           ORCA_NATIVE_BUILD_ID="native-" + source[:12])
        command = ["make", "-C", str(tree), "O=" + str(target), "BR2_EXTERNAL=" + str(EXTERNAL),
                   "ORCA_CORE_SOURCE=" + str(selected)]

        def run(*arguments, timeout=6600):
            run_logged([*command, *arguments], environment, log, timeout)

        run(spec["defconfig"], timeout=180)
        config = target / ".config"
        check_config(config.read_text())
        shutil.copyfile(config, output / "buildroot.config")
        if not configure_only:
            gpu = "BR2_PACKAGE_ORCA_NATIVE_GPU=y" in config.read_text().splitlines()
            if gpu:
                prepare_gpu_firmware(selected)
            run("-j" + str(jobs), "BR2_JLEVEL=" + str(jobs))
            run("legal-info", timeout=600)
            for name in ("rootfs.tar", "rootfs.cpio.gz"):
                shutil.copyfile(target / "images" / name, output / name)
            components = bool(spec.get("native_components", False))
            check_rootfs(output / "rootfs.tar", environment["ORCA_NATIVE_BUILD_ID"], components, gpu)
            def stable_metadata(item):
                return stable_tar_metadata(item, spec["source_date_epoch"])

            with tarfile.open(output / "framework.tar", "x:") as archive:
                staging = target / "staging/usr"
                interfaces = FRAMEWORK_HEADERS.keys() | FRAMEWORK_LIBRARIES.keys()
                if components:
                    interfaces |= NATIVE_HEADERS.keys() | NATIVE_LIBRARIES.keys()
                for name in sorted(interfaces):
                    path = staging / name
                    require(path.is_file() and not path.is_symlink(), "missing native interface output")
                    archive.add(path, arcname=name, recursive=False, filter=stable_metadata)
            check_framework(output / "framework.tar", components)
            with tarfile.open(output / "licenses.tar", "x:") as archive:
                legal = target / "legal-info"
                require((legal / "manifest.csv").is_file() and (legal / "host-manifest.csv").is_file(),
                        "missing license inventory")
                for path in sorted(legal.rglob("*")):
                    relative = path.relative_to(legal)
                    if path.is_file() and not path.is_symlink():
                        archive.add(path, arcname="legal-info/" + str(relative), recursive=False,
                                    filter=stable_metadata)
                # Keep source archives, applied patches, ORCA recipes and the
                # matching configuration alongside the binary artifacts.
                buildroot = (offline or work) / ("buildroot-" + spec["buildroot"]["version"] + ".tar.xz")
                archive.add(buildroot, arcname="upstream/" + buildroot.name, recursive=False, filter=stable_metadata)
                for path in SOURCES:
                    archive.add(path, arcname="orca/" + str(path.relative_to(ROOT)), recursive=False,
                                filter=stable_metadata)
                archive.add(config, arcname="orca/buildroot.config", recursive=False, filter=stable_metadata)
        require(source_digest() == source, "sources changed during build")
        report = {"project": "ORCA", "target": spec["target"], "kind": spec["kind"],
                  "source_sha256": source, "build_id": environment["ORCA_NATIVE_BUILD_ID"],
                  "verification": "CONFIGURATION_ONLY" if configure_only else "COMPILED",
                  "boot": "NOT_TESTED", "native_ui": False, "prebuilt_distribution_packages": False,
                  "native_components": bool(spec.get("native_components", False)),
                  "revision": os.environ.get("GITHUB_SHA"), "recipe": spec, "build_jobs": jobs}
        (output / "manifest.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    (output / "SHA256SUMS").write_text("".join(
        f"{digest(path)}  {path.name}\n" for path in sorted(output.iterdir()) if path.is_file()))
    verify(output)
    print(report["verification"] + ". Native UI and physical boot remain untested.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--offline-buildroot", type=Path)
    parser.add_argument("--configure-only", action="store_true")
    parser.add_argument("--verify", action="store_true")
    parser.add_argument("--jobs", type=int, default=2)
    arguments = parser.parse_args()
    if arguments.verify:
        verify(arguments.output)
        print("Native artifacts verified. Boot and UI remain untested.")
    else:
        build(arguments.output, arguments.offline_buildroot, arguments.configure_only, arguments.jobs)
