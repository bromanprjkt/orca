"""Check local build outputs against their sources and one validated Alpine archive."""

import argparse
import io
import json
from pathlib import Path
import re
import sys
import tarfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
from alpine_sysroot import require, sha256
from arm64_probe import digest_files
import rootfs
import shell_host
import virt_boot


def manifest(directory, required, base, sources):
    require(directory.is_dir() and not directory.is_symlink(), "invalid directory")
    files = []
    for path in sorted(directory.rglob("*")):
        require(not path.is_symlink(), "unexpected symlink")
        if path.is_dir():
            continue
        require(path.is_file() and 0 < path.stat().st_size <= 20_000_000, "invalid file")
        if path != directory / "SHA256SUMS":
            files.append(path)
    require(required <= {p.relative_to(directory).as_posix() for p in files}, "incomplete build")
    expected = "".join(f"{sha256(p.read_bytes())}  {p.relative_to(directory)}\n" for p in files)
    require((directory / "SHA256SUMS").read_text() == expected, "checksum mismatch")
    report = json.loads((directory / "manifest.json").read_text())
    require(report["project"] == "ORCA" and report["device"] == "NOT_TESTED", "unrecognized build")
    require(report["rootfs_sha256"] == base["rootfs_sha256"], "different rootfs")
    require(all(p.is_file() for p in sources) and report["source_sha256"] == digest_files(ROOT, sources),
            "stale sources")
    return report


def check_vm(archive, directory, base):
    report = manifest(directory, {"manifest.json", "initramfs.cpio.gz", "console.log"},
                      base, virt_boot.SOURCES)
    require(report["machine"] == "virt" and report["target"] == "aarch64"
            and report["verification"] == "EMULATOR_TESTED" and report["revision"] == base["revision"]
            and report["build_id"] == base["build_id"] + "-virt-" + report["source_sha256"][:12]
            and report["inputs"] == json.loads(virt_boot.CONFIG.read_text())
            and report["actions"] == ["reboot", "poweroff"], "unexpected virtual test")
    virt_boot.check_console((directory / "console.log").read_text())
    rebuilt = io.BytesIO()
    virt_boot.initramfs(archive, rebuilt)
    require(rebuilt.getvalue() == (directory / "initramfs.cpio.gz").read_bytes(), "different initramfs")
    print("Verified both boots and rebuilt initramfs", report["build_id"])


def check_qt_log(log, backends, version):
    runs = log.split("********* Start testing of ShellTest *********")[1:]
    require(len(runs) == len(backends), "unexpected number of Qt runs")
    for backend, run in zip(backends, runs):
        require(f'"{backend}" {version}' in run, "missing Qt platform")
        for case in ("rejectInvalidInputs", "workingSet", "memoryPressure", "batteryTelemetry", "commandLimits",
                     "packageOperations", "previewWithoutTerminal", "fileActions", "keyboardEditing", "androidDispatch", "screenPin",
                     "bootLockAndZones", "radioProtocol", "deviceKeys", "displayControls", "animationsUnderPressure",
                     "motionChoreography", "gestures", "networkSettings", "frameTiming", "deviceDetails", "systemPanels", "backgroundAndPaging",
                     "redesignedShell", "navigationSample", "mobile"):
            require(f"PASS   : ShellTest::{case}()" in run, f"missing Qt test {case}")
        require(re.search(r"^Totals: [1-9]\d* passed, 0 failed, 0 skipped, 0 blacklisted,", run, re.M)
                and "Finished testing of ShellTest" in run, "incomplete Qt tests")


def check_shell(archive, directory, base):
    report = manifest(directory, {"manifest.json", "installed", "orca-shell", "build.log"},
                      base, shell_host.SOURCES)
    require(report["target"] == "x86_64-linux-gnu" and report["verification"] == "INTEGRATION_TESTED"
            and report["build_id"] == "host-" + report["source_sha256"][:12]
            and type(report["weston"]) is bool, "unexpected host preview")
    with tarfile.open(archive / rootfs.TAR, "r:") as tar:
        installed = tar.extractfile("lib/apk/db/installed").read()
    require(installed == (directory / "installed").read_bytes(), "different package inventory")
    backends = ["offscreen", "wayland"] if report["weston"] else ["offscreen"]
    check_qt_log((directory / "build.log").read_text(), backends, report["qt"])
    for backend in backends:
        for view in ("preview", "home", "settings", "compact", "battery-fixture", "files", "empty", "packages",
                     "package-ops", "terminal", "terminal-empty", "controls", "recent", "compact-controls",
                     "paged", "battery-notification", "about", "boot", "notifications-empty", "notifications", "preferences",
                     "search", "touch-search", "banner", "portrait-controls", "gestures", "control-search",
                     "compact-notifications", "camera", "security", "locked", "apk-unavailable"):
            path = directory / backend / (view + ".png")
            with path.open("rb") as stream:
                require(stream.read(8) == b"\x89PNG\r\n\x1a\n", f"invalid capture {view}")
    print("Verified host preview and Alpine inventory", report["build_id"], *backends)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="verified rootfs build directory")
    parser.add_argument("--virt", type=Path, help="QEMU reboot test output")
    parser.add_argument("--shell", type=Path, help="host preview output")
    args = parser.parse_args()
    rootfs.verify(args.archive)
    base = json.loads((args.archive / "manifest.json").read_text())
    print("Verified Alpine rootfs", base["rootfs_sha256"])
    if args.virt:
        check_vm(args.archive, args.virt, base)
    if args.shell:
        check_shell(args.archive, args.shell, base)
