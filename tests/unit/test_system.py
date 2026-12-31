import json
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch
from urllib.error import HTTPError

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
sys.path.insert(0, str(ROOT / "scripts/validation"))
import kernel_config
import shell_arm64
from check_build import check_qt_log, manifest
from alpine_sysroot import sha256
from arm64_probe import digest_files
from rootfs import LOCK, INITTAB
from rootfs_check import resolve
from virt_boot import check_console, newc, run_cycle


class RootfsTest(unittest.TestCase):
    def test_phone_layers_are_explicit_and_separate(self):
        plain = shell_arm64.profile()
        mobile = shell_arm64.profile([shell_arm64.PHONE])
        full = shell_arm64.profile([shell_arm64.PHONE, shell_arm64.ANDROID])
        self.assertNotIn("firefox", plain["packages"])
        self.assertNotIn("waydroid", mobile["packages"])
        self.assertTrue({"firefox", "qt6-qtmultimedia", "modemmanager", "weston-backend-drm"}
                        <= set(mobile["world"]))
        self.assertTrue({"waydroid", "lxc", "python3"} <= full["packages"].keys())
        self.assertFalse(json.loads(LOCK.read_text())["packages"].keys() & full["packages"].keys())
        self.assertEqual(shell_arm64.profile(), plain)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            shell_arm64.profile([shell_arm64.PHONE, shell_arm64.PHONE])

    def test_phone_layers_reject_incomplete_locks(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "layer.json"
            for field, value in (("sha256", "x"), ("license", ""), ("aports_commit", "HEAD"), ("role", "headers")):
                layer = json.loads(shell_arm64.PHONE.read_text())
                layer["packages"]["firefox"][field] = value
                path.write_text(json.dumps(layer))
                with self.assertRaisesRegex(ValueError, "invalid runtime lock"):
                    shell_arm64.profile([path])

    def test_inputs(self):
        lock = json.loads(LOCK.read_text())
        self.assertTrue(set(lock["world"]) <= lock["packages"].keys())
        self.assertTrue({"apk-tools", "musl", "busybox", "openrc"} <= set(lock["world"]))
        self.assertEqual(set(lock["services"]), {"sysinit", "boot", "default", "shutdown"})
        self.assertEqual([line.split()[-1] for line in INITTAB.read_text().splitlines()],
                         ["sysinit", "boot", "default", "shutdown"])
        for spec in [*lock["keys"].values(), *lock["host"].values(), *lock["packages"].values()]:
            self.assertRegex(spec["sha256"], r"^[a-f0-9]{64}$")
        for spec in lock["packages"].values():
            self.assertIn(spec["arch"], ("aarch64", "noarch"))
            self.assertRegex(spec["aports_commit"], r"^[a-f0-9]{40}$")
        probe = json.loads((ROOT / "build/toolchain/arm64-musl.json").read_text())["alpine"]
        for name, item in (("musl", lock["packages"]["musl"]),
                           ("musl-dev", shell_arm64.profile()["packages"]["musl-dev"])):
            self.assertEqual(item["sha256"], probe["packages"][name]["sha256"])
            self.assertEqual(item["version"], probe["version"])
            self.assertEqual(item["aports_commit"], probe["aports_commit"])

    def test_qt_download_error_names_the_locked_package(self):
        pkg = shell_arm64.profile()["packages"]["musl-dev"]
        with tempfile.TemporaryDirectory() as directory, \
                patch.object(shell_arm64.rootfs, "acquire", return_value=(None, None, [])), \
                patch.object(shell_arm64, "profile", return_value={"packages": {"musl-dev": pkg}}), \
                patch("urllib.request.urlopen", side_effect=HTTPError("https://example.invalid", 404,
                                                                    "Not Found", {}, None)):
            with self.assertRaises(ValueError) as failure:
                shell_arm64.acquire(Path(directory), None, None)
            self.assertEqual(str(failure.exception), f"HTTP 404 downloading main/aarch64/musl-dev-{pkg['version']}.apk")

    def test_optional_packages_are_separate(self):
        base = json.loads(LOCK.read_text())["packages"]
        extras = json.loads((ROOT / "tests/rootfs/packages.json").read_text())
        self.assertEqual(set(extras), {"jq", "oniguruma"})
        self.assertFalse(extras.keys() & base.keys())
        for spec in extras.values():
            self.assertEqual(spec["arch"], "aarch64")
            self.assertRegex(spec["sha256"], r"^[a-f0-9]{64}$")
            self.assertRegex(spec["aports_commit"], r"^[a-f0-9]{40}$")
            self.assertTrue(spec["license"] and spec["version"])

    def test_link_checks(self):
        entry = tarfile.TarInfo("sbin/init")
        entry.type = tarfile.SYMTYPE
        for link in ("../../host", "init", "../sbin/init", "/unknown"):
            entry.linkname = link
            with self.subTest(link=link), self.assertRaises(ValueError):
                resolve({entry.name: entry}, entry.name)
        entry.linkname = "/bin/busybox"
        self.assertEqual(resolve({entry.name: entry, "bin/busybox": tarfile.TarInfo("bin/busybox")},
                                 entry.name), "bin/busybox")

    def test_cpio_padding(self):
        blob = newc(3, "init", 0o100755, b"abc")
        self.assertEqual(blob[:6], b"070701")
        self.assertEqual(int(blob[54:62], 16), 3)
        self.assertEqual(blob[110:116], b"init\0\0")
        self.assertEqual(blob[116:], b"abc\0")

    def test_partial_boot_is_not_success(self):
        for text in ("", "Power down", "ORCA userspace OK\nPower down", "Kernel panic"):
            with self.assertRaises(ValueError):
                check_console(text)

    def test_two_boot_serial_protocol(self):
        # Exercise the pipe protocol without starting QEMU or running guest commands.
        peer = r'''
import sys
for action, final in [("reboot", "Restarting system"), ("poweroff", "Power down")]:
    print("[    1.010000] Run /init as init process")
    print("ORCA runlevel default")
    for name in ("devfs", "sysfs", "hostname"):
        print("ORCA started", name)
    print("ORCA inventory OK\nORCA loopback OK\nORCA invalid hostname rejected")
    print("ORCA service restart OK\nORCA userspace OK")
    print("ORCA awaiting action\r", flush=True)
    if input() != action:
        sys.exit(2)
    print("ORCA", action)
    print("[  250.200030] reboot:", final)
'''
        log = run_cycle([sys.executable, "-c", peer], ROOT, timeout=5)
        for bad in (log.split("Restarting system")[0], log + log,
                    log.replace("ORCA loopback OK", "", 1), log + "Kernel panic",
                    log.replace("ORCA invalid hostname rejected", "", 1),
                    log.replace("Restarting system", "Power down"),
                    log.replace("ORCA service restart OK", "ORCA started hostname"),
                    log.replace("ORCA poweroff", "ORCA reboot")):
            with self.subTest(log=bad), self.assertRaises(ValueError):
                check_console(bad)

    def test_shell_syntax(self):
        for name in ("tests/boot/guest-check.sh", "system/hardware/inventory.sh"):
            subprocess.run(["sh", "-n", ROOT / name], check=True)


class BuildEvidenceTest(unittest.TestCase):
    def test_mismatched_sources_and_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            path = folder / "manifest.json"
            base = {"rootfs_sha256": "a" * 64}
            sample = dict(base, project="ORCA", device="NOT_TESTED", source_sha256=digest_files(ROOT, [LOCK]))
            path.write_text(json.dumps(sample))
            (folder / "SHA256SUMS").write_text(f"{sha256(path.read_bytes())}  manifest.json\n")
            self.assertEqual(manifest(folder, {path.name}, base, [LOCK]), sample)
            with self.assertRaisesRegex(ValueError, "stale sources"):
                manifest(folder, {path.name}, base, [INITTAB])
            with self.assertRaisesRegex(ValueError, "different rootfs"):
                manifest(folder, {path.name}, {"rootfs_sha256": "b" * 64}, [LOCK])
            path.write_text("{}")
            with self.assertRaisesRegex(ValueError, "checksum mismatch"):
                manifest(folder, {path.name}, base, [LOCK])

    def test_incomplete_qt_runs(self):
        sample = '''********* Start testing of ShellTest *********
QINFO  : ShellTest::initTestCase() "offscreen" 6.12.1
PASS   : ShellTest::rejectInvalidInputs()
PASS   : ShellTest::workingSet()
PASS   : ShellTest::memoryPressure()
PASS   : ShellTest::batteryTelemetry()
PASS   : ShellTest::commandLimits()
PASS   : ShellTest::packageOperations()
PASS   : ShellTest::previewWithoutTerminal()
PASS   : ShellTest::fileActions()
PASS   : ShellTest::keyboardEditing()
PASS   : ShellTest::androidDispatch()
PASS   : ShellTest::screenPin()
PASS   : ShellTest::bootLockAndZones()
PASS   : ShellTest::radioProtocol()
PASS   : ShellTest::deviceKeys()
PASS   : ShellTest::displayControls()
PASS   : ShellTest::animationsUnderPressure()
PASS   : ShellTest::motionChoreography()
PASS   : ShellTest::gestures()
PASS   : ShellTest::networkSettings()
PASS   : ShellTest::frameTiming()
PASS   : ShellTest::deviceDetails()
PASS   : ShellTest::systemPanels()
PASS   : ShellTest::backgroundAndPaging()
PASS   : ShellTest::redesignedShell()
PASS   : ShellTest::navigationSample()
PASS   : ShellTest::mobile()
Totals: 28 passed, 0 failed, 0 skipped, 0 blacklisted, 100ms
********* Finished testing of ShellTest *********
'''
        check_qt_log(sample, ["offscreen"], "6.12.1")
        for bad in (sample + sample, sample.replace("0 failed", "10 failed"),
                    sample.replace("mobile", "other"), sample.replace("offscreen", "wayland"),
                    sample.replace("gestures", "pending"), sample.replace("deviceDetails", "missing"),
                    sample.replace("systemPanels", "other"), sample.replace("screenPin", "pending"),
                    sample.replace("redesignedShell", "pending"),
                    sample.replace("keyboardEditing", "pending"),
                    sample.replace("displayControls", "pending"),
                    sample.replace("motionChoreography", "pending"),
                    sample.split("Finished")[0]):
            with self.assertRaises(ValueError):
                check_qt_log(bad, ["offscreen"], "6.12.1")


class HardwareTest(unittest.TestCase):
    def test_counts_and_missing_classes(self):
        with tempfile.TemporaryDirectory() as tmp:
            for folder in ("class/input/event0", "class/input/event1", "class/nfc",
                           "class/drm/card0-DSI-1", "bus/iio/devices/iio:device0"):
                (Path(tmp) / folder).mkdir(parents=True)
            (Path(tmp) / "class/drm/card0-DSI-1/status").touch()
            text = subprocess.check_output(["sh", ROOT / "system/hardware/inventory.sh", tmp], text=True)
            nodes = dict(line.split("\t") for line in text.splitlines())
            self.assertEqual(nodes["input_events"], "2")
            self.assertEqual(nodes["nfc"], "0")
            self.assertEqual(nodes["bluetooth"], "UNKNOWN")
            self.assertEqual(nodes["connectors"], "1")
            self.assertEqual(nodes["iio"], "1")
            self.assertNotIn(tmp, text)

    def test_kernel_sources_pinned(self):
        sources = json.loads(kernel_config.SOURCES.read_text())
        self.assertEqual(len({item["url"] for item in sources}), 6)
        # google and codelinaro carry the same GKI defaults at these revisions.
        self.assertEqual(len({item["sha256"] for item in sources}), 5)
        for item in sources:
            self.assertRegex(item["url"], r"^https://raw\.githubusercontent\.com/.+/[0-9a-f]{40}/arch/")
            self.assertRegex(item["sha256"], r"^[a-f0-9]{64}$")

    def test_defconfig_not_runtime(self):
        sample = b"CONFIG_NAMESPACES=y\n# CONFIG_PID_NS is not set\nCONFIG_VETH=m\n"
        info = kernel_config.report(sample)
        self.assertEqual(info["disabled_prerequisites"], ["PID_NS"])
        self.assertEqual(info["flags"]["container"]["IPC_NS"], "UNKNOWN")
        self.assertEqual(info["flags"]["image_and_network"]["VETH"], "m")
        self.assertEqual(info["android_runtime"], "BLOCKED")
        self.assertEqual(kernel_config.report(b"CONFIG_PID_NS=y")["android_runtime"], "NOT_TESTED")
        for bad in ("", "CONFIG_PID_NS=y\n# CONFIG_PID_NS is not set"):
            with self.assertRaises(ValueError):
                kernel_config.parse_config(bad)
