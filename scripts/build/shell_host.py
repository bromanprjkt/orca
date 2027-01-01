"""Build and test the local desktop preview with a verified Alpine package inventory."""

import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tarfile
import tempfile
import time
import xml.etree.ElementTree as ET
import glass_shader

from alpine_sysroot import require, sha256
from arm64_probe import ROOT, digest_files
from rootfs import TAR, verify

PROJECT = ROOT / "ui/shell/orca.pro"
TEST = ROOT / "tests/ui/shell_test.cpp"
RESOURCES = PROJECT.with_name("shell.qrc")
ASSETS = [PROJECT.parent / node.text for node in ET.parse(RESOURCES).iter("file")]
SOURCES = [ROOT / "core/power/power_supply.c", ROOT / "framework/include/orca/power.h",
           PROJECT, TEST, TEST.with_name("wayland_fixture.h"), Path(__file__).resolve(), glass_shader.SPEC, Path(glass_shader.__file__),
           RESOURCES, PROJECT.with_name("main.cpp"),
           PROJECT.with_name("Inventory.h"), PROJECT.with_name("Memory.h"),
           PROJECT.with_name("PackageOps.h"), PROJECT.with_name("Terminal.h"),
           PROJECT.with_name("Battery.h"), PROJECT.with_name("Connectivity.h"),
           PROJECT.with_name("SystemInfo.h"), PROJECT.with_name("ScreenLock.h"), PROJECT.with_name("AppServices.h"),
           PROJECT.with_name("WaylandHost.h"), PROJECT.with_name("ClientEnvironment.h"),
           PROJECT.with_name("FrameTiming.h"), PROJECT.with_name("DeviceKeys.h"), PROJECT.with_name("DisplayBrightness.h"),
           PROJECT.with_name("CpuAffinity.h"), PROJECT.with_name("TopazDisplay.h"),
           PROJECT.with_name("ZoneClock.h"), PROJECT.with_name("MobileRadio.h"), PROJECT.with_name("Fingerprint.h"), *ASSETS]


def run(*args, cwd=None, env=None):
    try:
        return subprocess.check_output(args, cwd=cwd, env=env, text=True, timeout=240)
    except subprocess.CalledProcessError as error:
        print(error.stdout)
        raise


def test(program, stage, backend, env):
    captures = stage / backend
    captures.mkdir()
    settings = dict(env, QT_QPA_PLATFORM=backend, QT_QUICK_BACKEND="software",
                    ORCA_DATABASE=str(stage / "installed"), ORCA_CAPTURES=str(captures))
    return run(program, env=settings)


def wayland_test(program, stage, work, env):
    version = run("weston", "--version").strip()
    require(version == "weston 16.0.93", "unreviewed Weston version")
    runtime = work / "runtime"
    runtime.mkdir(mode=0o700)
    settings = dict(env, XDG_RUNTIME_DIR=str(runtime), WAYLAND_DISPLAY="orca-test")
    cmd = ["weston", "--backend=headless", "--shell=kiosk", "--renderer=pixman", "--width=390",
           "--height=760", "--no-config", "--socket=orca-test", "--idle-time=0"]
    compositor = subprocess.Popen(cmd, env=settings, stdout=subprocess.DEVNULL)
    try:
        for _ in range(100):
            require(compositor.poll() is None, "Weston startup failed")
            if (runtime / "orca-test").is_socket():
                break
            time.sleep(0.1)
        else:
            raise TimeoutError("Wayland socket unavailable")
        return version + "\n" + test(program, stage, "wayland", settings)
    finally:
        compositor.terminate()
        compositor.wait(timeout=15)


def lint(qt_bin):
    glass_shader.verify()
    qml = [path for path in ASSETS if path.suffix == ".qml"]
    imports = Path(run("qmake6", "-query", "QT_INSTALL_QML").strip())
    args = [qt_bin / "qmllint", "--max-warnings", "0"]
    extra = os.environ.get("ORCA_QML_IMPORTS")
    if extra:
        args.extend(["-I", extra])
        imports = Path(extra)
    if not (imports / "QtMultimedia/qmldir").is_file():
        print("QtMultimedia unavailable. CameraCapture.qml needs the optional multimedia SDK for lint.", flush=True)
        qml.remove(PROJECT.with_name("CameraCapture.qml"))
    run(*args, *qml)


def build(rootfs, output, weston):
    require(not output.exists(), "use a new output directory")
    verify(rootfs)
    require(platform.machine() == "x86_64", "host preview only")
    version = run("qmake6", "-query", "QT_VERSION").strip()
    require(version == "6.12.1", "unreviewed Qt version")
    source = digest_files(ROOT, SOURCES)
    with tempfile.TemporaryDirectory(prefix="orca-shell-") as tmp:
        work = Path(tmp)
        stage = work / "artifact"
        stage.mkdir()
        with tarfile.open(rootfs / TAR, "r:") as tar:
            (stage / "installed").write_bytes(tar.extractfile("lib/apk/db/installed").read())
        qt_bin = Path(run("qmake6", "-query", "QT_INSTALL_BINS").strip())
        lint(qt_bin)
        for target in ["shell", "test"]:
            directory = work / target
            directory.mkdir()
            flags = ["CONFIG+=check_ui"] if target == "test" else []
            run("qmake6", PROJECT, "CONFIG+=debug", "CONFIG-=release",
                "DEFINES+=ORCA_BUILD_ID=host-" + source[:12], *flags, cwd=directory)
            run("make", "-j1", cwd=directory)
        shutil.copy(work / "shell/orca-shell", stage)
        program = work / "test/orca-shell-test"
        env = dict(os.environ, QT_QPA_PLATFORMTHEME="generic", XDG_CONFIG_HOME=str(work / "config"))
        log = test(program, stage, "offscreen", env)
        if weston:
            log += wayland_test(program, stage, work, env)
        require(source == digest_files(ROOT, SOURCES), "shell sources changed during test")
        (stage / "build.log").write_text(log)
        base = json.loads((rootfs / "manifest.json").read_text())
        manifest = dict(project="ORCA", target="x86_64-linux-gnu", qt=version,
                        compiler=run("g++", "-dumpfullversion").strip(), source_sha256=source,
                        revision=run("git", "-C", ROOT, "rev-parse", "HEAD").strip() if (ROOT / ".git").exists() else None,
                        build_id="host-" + source[:12], rootfs_sha256=base["rootfs_sha256"],
                        verification="INTEGRATION_TESTED", device="NOT_TESTED", weston=weston)
        (stage / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
        sums = "".join(f"{sha256(path.read_bytes())}  {path.relative_to(stage)}\n"
                       for path in sorted(stage.rglob("*")) if path.is_file())
        (stage / "SHA256SUMS").write_text(sums)
        shutil.copytree(stage, output)
        print(log)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--weston", action="store_true", help="also test on an isolated headless compositor")
    args = parser.parse_args()
    build(args.rootfs, args.output, args.weston)
