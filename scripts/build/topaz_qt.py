"""Compile and test the Qt payload for a Topaz userdebug ext4 image."""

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
import rootfs
import shell_arm64 as shell
import topaz_userdebug as session
import qt_runtime

SOURCES = [*shell.SOURCES, shell.PHONE]
CASES = ("previewWithoutTerminal", "deviceDetails", "gestures", "systemPanels", "frameTiming",
         "deviceKeys", "displayControls", "keyboardEditing", "motionChoreography", "animationsUnderPressure",
         "bootLockAndZones", "radioProtocol", "networkSettings", "batteryTelemetry",
         "redesignedShell")


def identity():
    source = digest_files(ROOT, SOURCES)
    return dict(build_id="qt-arm64-" + source[:12], source_sha256=source,
                qt=shell.profile()["qt_version"], **session.GRAPHICS)


def check_log(text, version):
    require('"offscreen" ' + version in text and "arm64-little_endian" in text
            and "--boot" in text and "--wayland-server" in text,
            "expected ARM64 Qt offscreen and shell help")
    for case in ("initTestCase", *CASES, "cleanupTestCase"):
        require(f"PASS   : ShellTest::{case}()" in text, f"missing Qt test {case}")
    require(f"Totals: {len(CASES) + 2} passed, 0 failed, 0 skipped, 0 blacklisted," in text,
            "incomplete Qt run")


def test_client(work, stage, client, base):
    # Keep QtTest and the headless plugin out of the payload. Resolve all other
    # dependencies against the libraries, QML and fonts selected for the phone.
    extra = work / "test-only"
    extra.mkdir(mode=0o700)
    qt = work / "runtime/usr/lib"
    (extra / "platforms").mkdir()
    shutil.copyfile(qt / "qt6/plugins/platforms/libqoffscreen.so", extra / "platforms/libqoffscreen.so")
    shutil.copyfile(qt / "libQt6Test.so.6", extra / "libQt6Test.so.6")
    with tarfile.open(base / rootfs.TAR, "r:") as archive:
        (extra / "installed").write_bytes(archive.extractfile("lib/apk/db/installed").read())
    (extra / "fonts.conf").write_text((client / "fonts.conf").read_text().replace("/opt/orca", str(client)))
    lib = client / "lib"
    # Mirror the two executable modes selected by populate().
    (lib / qt_runtime.LOADER).chmod(0o755)
    (client / "bin/orca-shell").chmod(0o755)
    env = dict(HOME=str(extra), XDG_RUNTIME_DIR=str(extra), TMPDIR=str(extra), LC_ALL="C.UTF-8",
               QT_QUICK_BACKEND="software", QT_QPA_PLATFORM="offscreen", QSG_RENDER_LOOP="basic",
               QML_DISABLE_DISK_CACHE="1", QT_QUICK_CONTROLS_STYLE="Basic", ICU_DATA=str(client / "icu"),
               FONTCONFIG_FILE=str(extra / "fonts.conf"), ORCA_DATABASE=str(extra / "installed"),
               QT_PLUGIN_PATH=f"{lib}/qt6/plugins:{extra}", QML_IMPORT_PATH=str(lib / "qt6/qml"))
    command = [work / "qemu-aarch64", lib / qt_runtime.LOADER, "--library-path", f"{lib}:{extra}"]
    for path in [*(lib / "qt6/plugins" / plugin for plugin in session.PLUGINS),
                 *(lib / name for name in session.GPU_DRIVERS)]:
        subprocess.run([*command, "--list", path], cwd=extra, env=env,
                       stdout=subprocess.DEVNULL, check=True, timeout=60)
    with (stage / "test.log").open("x") as log:
        for args in ((client / "bin/orca-shell", "--help"), (stage / "orca-shell-test", *CASES)):
            subprocess.run([*command, *args], cwd=extra, env=env, stdout=log, stderr=subprocess.STDOUT,
                           timeout=360, check=True)
    check_log((stage / "test.log").read_text(), identity()["qt"])


def run_identity():
    if os.environ.get("GITHUB_ACTIONS") == "true":
        return {name: os.environ[name] for name in ("GITHUB_SHA", "GITHUB_RUN_ID", "GITHUB_RUN_ATTEMPT")}
    return None


def report(base, output, evidence, profile, tools, run):
    require(profile in ("arch", "ubuntu-24.04"), "unknown Qt build profile")
    pins = json.loads(kernel.LOCK.read_text())["profiles"][profile]
    for tool in ("clang", "lld"):
        require(tools[tool]["sha256"] == pins[tool + "_sha256"], "unexpected Qt toolchain")
    if run is not None:
        root = json.loads((base / "manifest.json").read_text())
        require(profile == "ubuntu-24.04" and root["revision"] == run["GITHUB_SHA"]
                and root["build_id"] == run["GITHUB_RUN_ID"] and root.get("attempt") == run["GITHUB_RUN_ATTEMPT"]
                and re.fullmatch("[1-9][0-9]*", run["GITHUB_RUN_ATTEMPT"]),
                "Qt and rootfs must come from the same CI run")
    app = identity()
    check_log((evidence / "test.log").read_text(), app["qt"])
    return dict(project="ORCA", target="aarch64-linux-musl", profile=profile, tools=tools, run=run,
                shell=app, rootfs_sha256=kernel.digest(base / rootfs.TAR),
                userdata_sha256=kernel.digest(output / session.IMAGE),
                test_sha256=kernel.digest(evidence / "test.log"), cases=list(CASES),
                test_platform="offscreen", test_renderer="software", verification="EMULATOR_TESTED",
                device="NOT_TESTED", boot="NOT_TESTED")


def verify(base, output, evidence):
    require({p.name for p in evidence.iterdir()} == {"manifest.json", "test.log", "SHA256SUMS"}
            and all(p.is_file() and not p.is_symlink() and p.stat().st_size < 1024 ** 2 for p in evidence.iterdir()),
            "unexpected Qt evidence")
    require((evidence / "SHA256SUMS").read_text() == kernel.checksums(evidence), "invalid Qt checksums")
    info = json.loads((evidence / "manifest.json").read_text())
    run = run_identity() or info["run"]
    if run is not None:
        require(run == info["run"], "different Qt CI run or attempt")
    require(info == report(base, output, evidence, info["profile"], info["tools"], run),
            "different Qt inputs or CI run")
    session.verify(output, session.inputs(base, None, qt=info["shell"]))
    return info


def package(base, output, evidence, profile, tools, stage, client):
    app = identity()
    check_log((stage / "test.log").read_text(), app["qt"])
    session.build(output, base, None, session.inputs(base, None, qt=app), prepared_client=client, profile=profile)
    evidence.mkdir(parents=True)
    shutil.copyfile(stage / "test.log", evidence / "test.log")
    data = report(base, output, evidence, profile, tools, run_identity())
    (evidence / "manifest.json").write_text(json.dumps(data, sort_keys=True, indent=2) + "\n")
    (evidence / "SHA256SUMS").write_text(kernel.checksums(evidence))


def build(base, output, evidence, profile, packages, base_inputs):
    require(os.geteuid() != 0 and not output.exists() and not evidence.exists(), "use new output directories")
    rootfs.verify(base)
    app = identity()
    with tempfile.TemporaryDirectory(prefix="orca-topaz-qt-") as tmp:
        work = Path(tmp)
        stage = work / "artifact"
        stage.mkdir()
        shell.acquire(work, base_inputs, packages, [shell.PHONE])
        tools = shell.compile_shell(work, stage, app["build_id"], profile_name=profile, alpine_tools=True)
        client = work / "client"
        shutil.copyfile(stage / "orca-shell", work / "runtime/usr/bin/orca-shell")
        rootfs.archive(work / "runtime", stage / qt_runtime.RUNTIME)
        session.prepare_client(stage, client)
        try:
            test_client(work, stage, client, base)
        finally:
            if (stage / "test.log").exists():
                print((stage / "test.log").read_text(errors="replace")[-3000:])
        require(identity() == app, "Qt inputs changed during assembly")
        package(base, output, evidence, profile, tools, stage, client)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("userdebug", type=Path)
    parser.add_argument("evidence", type=Path)
    parser.add_argument("--profile", choices=("arch", "ubuntu-24.04"), default="ubuntu-24.04")
    parser.add_argument("--packages", type=Path, help="offline cache of signed Qt packages")
    parser.add_argument("--base-inputs", type=Path, help="offline cache of signed Alpine packages")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if not args.verify:
        build(args.rootfs, args.userdebug, args.evidence, args.profile, args.packages, args.base_inputs)
    print(verify(args.rootfs, args.userdebug, args.evidence)["shell"]["build_id"], "checks passed")
