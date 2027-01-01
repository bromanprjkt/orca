"""Compile the ORCA client and Qt tests against signed Alpine ARM64 packages on x86_64."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request

from alpine_sysroot import require, sha256
from arm64_probe import LOCK, ROOT, digest_files, tools
import rootfs
import shell_host
import glass_shader

SPEC = ROOT / "build/qt/alpine.json"
PHONE = SPEC.with_name("phone.json")
ANDROID = SPEC.with_name("waydroid.json")
sys.path.insert(0, str(ROOT / "tests/ui"))
import arm64_wayland

SOURCES = [SPEC, LOCK, Path(__file__).resolve(), ROOT / "tests/ui/arm64_wayland.py",
           *rootfs.SOURCES, *shell_host.SOURCES]
HOST_QT = Path("/usr/lib/qt6")
MODULES = ("Core", "DBus", "Gui", "OpenGL", "Qml", "Quick", "WaylandCompositor", "Test")


def profile(extra=()):
    spec = json.loads(SPEC.read_text())
    for path in extra:
        layer = json.loads(path.read_text())
        packages = layer["packages"]
        require(not packages.keys() & spec["packages"].keys(), "duplicate packages in profile")
        require(set(layer["world"]) <= packages.keys(), "missing profile package")
        require(all(item["role"] == "runtime" and item["license"]
                    and re.fullmatch("[0-9a-f]{40}", item["aports_commit"])
                    and re.fullmatch("[0-9a-f]{64}", item["sha256"]) for item in packages.values()),
                "invalid runtime lock")
        spec["world"].extend(layer["world"])
        spec["packages"].update(packages)
    return spec


def acquire(work, base_inputs, packages, extra=()):
    base = json.loads(rootfs.LOCK.read_text())
    spec = profile(extra)
    apk, qemu, runtime = rootfs.acquire(work, base, base_inputs)
    headers = {}
    extras = []
    for name, item in spec["packages"].items():
        filename = f"{name}-{item['version']}.apk"
        require(name not in base["packages"] and Path(filename).name == filename, "invalid extra package")
        require(item["repo"] in ("main", "community") and item["role"] in ("headers", "runtime"), "bad package role")
        path = (packages or work) / filename
        if packages is None:
            url = base["repository"].replace("/main/", f"/{item['repo']}/") + filename
            try:
                with urllib.request.urlopen(url, timeout=180) as response, path.open("xb") as file:
                    require(response.url.startswith("https://"), "insecure APK redirect")
                    shutil.copyfileobj(response, file, 1024 * 1024)
            except urllib.error.HTTPError as error:
                raise ValueError(f"HTTP {error.code} downloading {item['repo']}/aarch64/{filename}") from error
        with path.open("rb") as file:
            require(hashlib.file_digest(file, "sha256").hexdigest() == item["sha256"], f"bad APK {name}")
        extras.append(path)
        if item["role"] == "headers":
            headers[name] = path
        else:
            runtime.append(path)
            base["packages"][name] = item
    subprocess.run([apk, "--no-network", "--keys-dir", work / "aarch64", "verify", *extras],
                   check=True, timeout=300, stdout=subprocess.DEVNULL)
    base["world"].extend(spec["world"])
    rootfs.assemble(work, work / "runtime", base, apk, qemu, runtime)
    sdk = work / "sdk"
    sdk.mkdir()
    for name, path in headers.items():
        members = ["usr/include/*"]
        if name == "musl-dev":
            members.extend(["usr/lib/Scrt1.o", "usr/lib/crti.o", "usr/lib/crtn.o"])
        subprocess.run(["tar", "--warning=no-unknown-keyword", "-izxf", path, "--no-same-owner",
                        "--no-same-permissions", "-C", sdk, "--wildcards", *members], check=True, timeout=300)
    return qemu


def compile_shell(work, stage, build_id, *, profile_name="arch", alpine_tools=False):
    glass_shader.verify()
    spec = json.loads(SPEC.read_text())
    tc = json.loads(LOCK.read_text())
    clang, linker, versions = tools(tc["profiles"][profile_name], work)
    qt = shell_host.PROJECT.parent
    inc = work / "sdk/usr/include"
    cxx = inc / "c++" / spec["packages"]["libstdc++-dev"]["version"].split("-r")[0]
    crt = work / "sdk/usr/lib"
    runtime = work / "runtime"
    lib = runtime / "usr/lib"
    env = dict(PATH=os.environ["PATH"], LC_ALL="C", SOURCE_DATE_EPOCH="0", TMPDIR=str(work),
               LD_LIBRARY_PATH=os.environ.get("LD_LIBRARY_PATH", ""))

    def run(*args):
        return subprocess.check_output(args, cwd=work, env=env, timeout=240)

    def generate(name, *args):
        if alpine_tools:
            # Use moc and rcc from the same signed qt6-qtbase APK as the target.
            return run(work / "qemu-aarch64", "-L", runtime, "-E", "LD_LIBRARY_PATH=/usr/lib:/lib",
                       lib / "qt6/libexec" / name, *args)
        tool = HOST_QT / name
        require(sha256(tool.read_bytes()) == spec["host"][name], f"unexpected Qt host tool {name}")
        return run(tool, *args)

    headers = ("Battery.h", "Connectivity.h", "Memory.h", "Inventory.h", "PackageOps.h", "Terminal.h",
               "ScreenLock.h", "AppServices.h", "FrameTiming.h", "DeviceKeys.h", "ZoneClock.h", "MobileRadio.h",
               "Fingerprint.h", "DisplayBrightness.h", "WaylandHost.h")
    code = b"".join(generate("moc", "-i", qt / name) for name in headers)
    code += generate("rcc", "-name", "shell", shell_host.RESOURCES)
    (work / "shell_test.moc").write_bytes(generate("moc", "-i", shell_host.TEST))
    resource = Path(run(clang, "--print-resource-dir").decode().strip())
    include = [cxx, cxx / "aarch64-alpine-linux-musl", cxx / "backward", resource / "include", inc, inc / "qt6"]
    include.extend(inc / "qt6" / ("Qt" + mod) for mod in MODULES)
    flags = [arg for directory in include for arg in ("-isystem", directory)]
    run(clang, "--no-default-config", "--target=" + tc["target"], "--sysroot=" + str(work / "sdk"),
        "-nostdinc", "-std=c11", "-fPIC", "-Os", "-isystem", resource / "include", "-isystem", inc,
        "-c", ROOT / "core/power/power_supply.c", "-o", "orca-power.o")
    for name, entry in (("orca-shell", qt / "main.cpp"), ("orca-shell-test", shell_host.TEST)):
        # Compile the resource and meta-object definitions with each entry point to limit compiler runs.
        (work / "unit.cpp").write_bytes(f'#include "{entry.name}"\n'.encode() + code)
        run(clang, "--no-default-config", "--target=" + tc["target"], "--sysroot=" + str(work / "sdk"),
            "-nostdinc", "-std=c++17", "-fPIC", "-Os", "-DQT_GUI_LIB", "-DQT_CORE_LIB", "-DQT_NO_DEBUG",
            "-DORCA_TOPAZ_GPU", "-DORCA_BUILD_ID=" + build_id, "-I", entry.parent, "-I", work,
            *flags, "-c", "unit.cpp", "-o", "unit.o")
        program = stage / name
        modules = MODULES if entry == shell_host.TEST else MODULES[:-1]
        # Qt Quick is imported from QML. Keep it in DT_NEEDED even without a C++ reference.
        run(linker, "-m", "aarch64elf", "-pie", "-z", "relro", "-z", "now",
            "--dynamic-linker=/lib/ld-musl-aarch64.so.1", "-o", program, crt / "Scrt1.o", crt / "crti.o", "unit.o", "orca-power.o",
            *(lib / f"libQt6{mod}.so.6" for mod in reversed(modules)), lib / "libstdc++.so.6", lib / "libgcc_s.so.1",
            lib / "libEGL.so.1", lib / "libGLESv2.so.2", runtime / "lib/libc.musl-aarch64.so.1", crt / "crtn.o")
        elf = run("readelf", "-hldW", program).decode()
        require(re.search(r"Machine:\s+AArch64", elf) and "/lib/ld-musl-aarch64.so.1]" in elf
                and "[libQt6Quick.so.6]" in elf and "[libc.musl-aarch64.so.1]" in elf
                and not re.search(r"RPATH|RUNPATH|libc\.so\.6", elf), f"wrong ABI for {name}")
        (stage / (name + ".elf.txt")).write_text(elf)
    return versions


def phone_runtime(work, stage, spec, android):
    root = work / "runtime"
    library = root / "usr/lib"
    for required in ("usr/bin/firefox", "usr/lib/firefox/firefox", "usr/bin/mmcli",
                     "usr/lib/qt6/qml/QtMultimedia/qmldir", "usr/lib/qt6/plugins/multimedia/libffmpegmediaplugin.so",
                     "usr/lib/dri/msm_dri.so", "usr/lib/dri/swrast_dri.so",
                     "usr/lib/libweston-" + spec["weston_version"].split(".")[0] + "/drm-backend.so"):
        require((root / required).resolve().is_relative_to(root) and (root / required).is_file(),
                f"missing phone runtime {required}")
    if android:
        require((root / "usr/bin/waydroid").resolve().is_relative_to(library)
                and (root / "usr/bin/waydroid").is_file(), "missing Waydroid CLI")
    shutil.copy2(stage / "orca-shell", root / "usr/bin/orca-shell")
    # This is a sysroot for lab testing. APK hooks and privileged services are
    # deliberately not initialized during assembly.
    require(not any(not path.is_symlink() and path.is_file() and path.stat().st_mode & 0o6000 for path in root.rglob("*")),
            "unexpected set-id binary in phone runtime")
    rootfs.archive(root, stage / "orca-phone-runtime.tar")


def build(output, base_inputs, packages, test_rootfs, compositor, phone=False, waydroid=False):
    require(os.geteuid() != 0 and not output.exists(), "run unprivileged with a new output directory")
    require(phone or not waydroid, "Waydroid tooling requires --phone-apps")
    extra = [PHONE] if phone else []
    if waydroid:
        extra.append(ANDROID)
    sources = SOURCES + extra
    source = digest_files(ROOT, sources)
    with tempfile.TemporaryDirectory(prefix="orca-qt-") as tmp:
        work = Path(tmp)
        stage = work / "artifact"
        stage.mkdir()
        acquire(work, base_inputs, packages, extra)
        build_id = "qt-arm64-" + source[:12]
        versions = compile_shell(work, stage, build_id)
        spec = profile(extra)
        (stage / "build.log").write_text(f"Qt {spec['qt_version']} for aarch64-linux-musl\n"
                                         + json.dumps(versions, indent=2) + "\n")
        tests = None
        if test_rootfs:
            try:
                tests = arm64_wayland.test(work, stage, test_rootfs, compositor, spec)
            except Exception:
                for name in ("weston.log", "test.log"):
                    if (stage / name).is_file():
                        print((stage / name).read_text(errors="replace")[-2400:], file=sys.stderr)
                raise
        if phone:
            phone_runtime(work, stage, spec, waydroid)
        require(source == digest_files(ROOT, sources), "sources changed during build")
        result = dict(project="ORCA", target="aarch64-linux-musl", source_sha256=source, tools=versions,
                      qt=spec["qt_version"], build_id=build_id, tests=tests,
                      revision=os.environ.get("GITHUB_SHA"), implementation="IN_PROGRESS",
                      verification="EMULATOR_TESTED" if tests else "COMPILED", device="NOT_TESTED")
        if phone:
            result.update(runtime="orca-phone-runtime.tar", runtime_kind="testing-sysroot", waydroid_cli=waydroid,
                          android_images=False, packages={name: info["version"] for name, info in spec["packages"].items()
                                                          if info["role"] == "runtime"})
        (stage / "manifest.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
        sums = []
        for path in sorted(stage.iterdir()):
            with path.open("rb") as file:
                sums.append(f"{hashlib.file_digest(file, 'sha256').hexdigest()}  {path.name}\n")
        (stage / "SHA256SUMS").write_text("".join(sums))
        shutil.copytree(stage, output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--base-inputs", type=Path, help="offline inputs for the 22-package base and host tools")
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--packages", type=Path, help="directory with the additional signed Alpine APKs")
    inputs.add_argument("--fetch", action="store_true", help="download additional APKs from Alpine")
    parser.add_argument("--test-rootfs", type=Path, help="run ARM64 Qt tests with this base inventory")
    parser.add_argument("--compositor", choices=("host", "alpine", "alpine-noop"), default="host")
    parser.add_argument("--phone-apps", action="store_true", help="assemble an optional ARM64 test sysroot with phone apps")
    parser.add_argument("--waydroid-tools", action="store_true", help="add Waydroid CLI and LXC, without Android images")
    args = parser.parse_args()
    build(args.output, args.base_inputs, args.packages, args.test_rootfs, args.compositor,
          args.phone_apps, args.waydroid_tools)
