"""Run the non-terminal Qt tests under qemu-user with a private Wayland socket."""

import json
import os
from pathlib import Path
import subprocess
import tarfile
import time

CASES = ("rejectInvalidInputs", "workingSet", "memoryPressure", "batteryTelemetry", "previewWithoutTerminal",
         "fileActions", "keyboardEditing", "screenPin", "deviceKeys", "displayControls", "animationsUnderPressure",
         "motionChoreography", "gestures", "networkSettings", "frameTiming", "deviceDetails", "systemPanels",
         "backgroundAndPaging", "redesignedShell", "navigationSample")


def check_log(text, version):
    if any(issue in text for issue in ("Cannot create delegate", "during incubation", "being created at engine destruction")):
        raise ValueError("unfinished QML delegates")
    if f'"wayland" {version}' not in text or "arm64-little_endian" not in text:
        raise ValueError("expected Qt on ARM64 Wayland")
    for case in (*CASES, "cleanupTestCase"):
        if f"PASS   : ShellTest::{case}()" not in text:
            raise ValueError(f"missing test {case}")
    if f"Totals: {len(CASES) + 2} passed, 0 failed, 0 skipped, 0 blacklisted," not in text:
        raise ValueError("incomplete Qt test")


def check_phone_tools(work, sandbox, spec):
    packages = spec["packages"]
    if "firefox" not in packages:
        return {}
    # Waydroid resolves the caller by UID at import time. Keep the synthetic
    # account private to this sandbox and out of the rootfs and the artifact.
    passwd = (work / "runtime/etc/passwd").read_text()
    if not any(row.split(":")[2] == str(os.getuid()) for row in passwd.splitlines() if row):
        passwd += f"orca-test:x:{os.getuid()}:{os.getgid()}:Test:/tmp:/sbin/nologin\n"
    account = work / "test-passwd"
    account.write_text(passwd)
    commands = {"firefox": ["/usr/lib/firefox/firefox"], "modemmanager": ["/usr/bin/mmcli"]}
    if "waydroid" in packages:
        commands["waydroid"] = ["/usr/bin/python3", "/usr/bin/waydroid"]
    versions = {}
    for name, command in commands.items():
        result = subprocess.run([*sandbox, "--ro-bind", account, "/etc/passwd", "--", "/tmp/qemu", "-E",
                                 "LD_LIBRARY_PATH=/usr/lib:/lib:/usr/lib/firefox", *command, "--version"],
                                capture_output=True, text=True, timeout=90, check=True)
        expected = packages[name]["version"].split("-r")[0].split("_git")[0]
        if not result.stdout.splitlines() or result.stdout.splitlines()[0].split()[-1:] != [expected]:
            raise ValueError(f"unexpected version from {name}")
        versions[name] = expected
    return versions


def test(work, stage, rootfs, compositor, spec):
    from rootfs import TAR, verify
    verify(rootfs)
    ipc = work / "ipc"
    ipc.mkdir(mode=0o700)
    with tarfile.open(rootfs / TAR, "r:") as archive:
        (ipc / "installed").write_bytes(archive.extractfile("lib/apk/db/installed").read())
    env = dict(HOME="/tmp", PATH="/usr/bin:/bin", XDG_RUNTIME_DIR="/run", WAYLAND_DISPLAY="orca-test",
               QT_QUICK_BACKEND="software", QML_DISABLE_DISK_CACHE="1", QV4_FORCE_INTERPRETER="1",
               QT_QPA_PLATFORM="wayland", QML_IMPORT_PATH="/usr/lib/qt6/qml", QT_PLUGIN_PATH="/usr/lib/qt6/plugins",
               ORCA_DATABASE="/run/installed", ORCA_CAPTURES="/run")
    prefix = ["bwrap", "--unshare-all", "--die-with-parent", "--new-session", "--cap-drop", "ALL", "--clearenv",
              "--ro-bind", work / "runtime", "/", "--tmpfs", "/tmp", "--dev", "/dev", "--proc", "/proc",
              "--bind", ipc, "/run", "--ro-bind", work / "qemu-aarch64", "/tmp/qemu", "--chdir", "/tmp"]
    for name in ("orca-shell", "orca-shell-test"):
        prefix.extend(["--ro-bind", stage / name, "/tmp/" + name])
    for key, value in env.items():
        prefix.extend(["--setenv", key, value])
    versions = check_phone_tools(work, prefix, spec)
    prefix.extend(["--", "/tmp/qemu", "-E", "LD_LIBRARY_PATH=/usr/lib:/lib:/usr/lib/weston"])
    if compositor == "host":
        command = ["weston"]
        version = "16.0.93"
    else:
        command = [*prefix, "/usr/bin/weston"]
        version = spec["weston_version"]
    renderer = "noop" if compositor == "alpine-noop" else "pixman"
    settings = dict(os.environ, XDG_RUNTIME_DIR=str(ipc))
    command.extend(["--backend=headless", "--shell=kiosk", "--renderer=" + renderer, "--no-config",
                    "--width=390", "--height=760", "--socket=orca-test", "--idle-time=0"])
    with (stage / "weston.log").open("w") as log:
        server = subprocess.Popen(command, env=settings, stdout=log, stderr=subprocess.STDOUT)
        try:
            for _ in range(500):
                if server.poll() is not None:
                    raise RuntimeError("Weston could not start")
                if (ipc / "orca-test").is_socket():
                    break
                time.sleep(0.1)
            else:
                raise TimeoutError("missing private Wayland socket")
            with (stage / "test.log").open("w") as tests:
                for args in (("/tmp/orca-shell", "--help"), ("/tmp/orca-shell-test", *CASES)):
                    subprocess.run([*prefix, *args], check=True, stdout=tests, stderr=subprocess.STDOUT, timeout=420)
            if server.poll() is not None:
                raise RuntimeError("Weston exited during the test")
        finally:
            server.terminate()
            server.wait(timeout=15)
    check_log((stage / "test.log").read_text(), spec["qt_version"])
    if "weston " + version not in (stage / "weston.log").read_text():
        raise ValueError("unrecognized Weston version")
    for name in ("preview", "controls", "recent", "compact-controls", "paged", "battery-fixture",
                 "battery-notification", "network", "about", "boot", "notifications-empty", "notifications", "preferences",
                 "search", "touch-search", "banner", "portrait-controls", "gestures", "control-search",
                 "compact-notifications", "camera", "security", "locked", "apk-unavailable"):
        png = ipc / (name + ".png")
        if png.is_symlink() or not png.read_bytes().startswith(b"\x89PNG\r\n\x1a\n"):
            raise ValueError(f"missing {name} capture")
        (stage / png.name).write_bytes(png.read_bytes())
    return {"renderer": renderer, "compositor": compositor, "weston": version, "cases": CASES,
            "rootfs_sha256": json.loads((rootfs / "manifest.json").read_text())["rootfs_sha256"],
            "tool_versions": versions, "terminal": "NOT_TESTED", "gpu": "NOT_TESTED"}
