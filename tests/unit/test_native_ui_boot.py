import io
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import native_ui_boot as ui_boot


class NativeUiBootTests(unittest.TestCase):
    def test_graphical_arguments_retain_diskless_networkless_vm(self):
        args = ui_boot.arguments(ui_boot.boot.configuration(), Path("/tmp/private/qmp.sock"))
        self.assertEqual(args[args.index("-nic") + 1], "none")
        self.assertEqual(args[args.index("-display") + 1], "none")
        self.assertEqual(args[args.index("-global") + 1], "virtio-mmio.force-legacy=false")
        devices = [args[index + 1] for index, value in enumerate(args) if value == "-device"]
        self.assertEqual(devices, ["virtio-gpu-device,xres=720,yres=1600", "virtio-tablet-device"])
        options = ui_boot.boot.kernel.parse_config(ui_boot.boot.kernel.inputs("virt"))
        self.assertEqual(options["VIRTIO_MMIO"], "y")
        for name in ("DRM_VIRTIO_GPU", "VIRTIO_INPUT", "INPUT_EVDEV"):
            self.assertEqual(options[name], "y")
        self.assertNotIn("-drive", args)
        self.assertNotIn("-fsdev", args)
        self.assertIn("orca.native_ui_lab=1", args[args.index("-append") + 1])

    def test_guest_failure_marker_is_retained_with_a_bounded_stage(self):
        # A pipe exercises the real capture path without emulation.
        for data, expected in (
                (b"ORCA_NATIVE_UI_FAILED stage=framebuffer\n", "ORCA_NATIVE_UI_FAILED stage=framebuffer"),
                (b"ORCA_NATIVE_UI_FAILED stage=board\x1b[31m private text\n", "ORCA_NATIVE_UI_FAILED stage=board"),
                (b"Kernel panic - private text\n", "Kernel panic")):
            read_fd, write_fd = os.pipe()
            with os.fdopen(read_fd, "rb") as reader, os.fdopen(write_fd, "wb") as writer:
                vm = ui_boot.VirtualMachine.__new__(ui_boot.VirtualMachine)
                vm.console, vm.log = bytearray(), io.BytesIO()
                vm.deadline = time.monotonic() + 5
                vm.vm = SimpleNamespace(stdout=reader, poll=lambda: None)
                writer.write(data)
                writer.flush()
                with self.subTest(data=data), self.assertRaises(ValueError) as raised:
                    vm.pump(0)
                self.assertEqual(str(raised.exception), "native graphical guest reported failure (" + expected + ")")
                self.assertEqual(vm.log.getvalue(), data)
                self.assertNotIn("private", str(raised.exception))

    def test_guest_lab_preconditions_report_the_failing_stage(self):
        source = (ROOT / "build/native/external/native-ui-check").read_text()
        with tempfile.TemporaryDirectory(prefix="orca-ui-prerequisites-") as temporary:
            root = Path(temporary)
            cmdline, compatible, framebuffer = (root / name for name in ("cmdline", "compatible", "fb0"))
            script = root / "native-ui-check"
            script.write_text(source.replace("/proc/cmdline", str(cmdline))
                             .replace("/proc/device-tree/compatible", str(compatible))
                             .replace("/dev/fb0", str(framebuffer)))
            cmdline.write_text("orca.native_ui_lab=1\n")
            compatible.write_bytes(b"linux,dummy-virt\0")
            framebuffer.write_bytes(b"a regular file is never a framebuffer")
            for case in ("framebuffer", "board", "disabled"):
                if case == "board":
                    compatible.write_bytes(b"unrelated,board\0")
                if case == "disabled":
                    cmdline.write_text("console=ttyAMA0\n")
                result = subprocess.run(["/bin/sh", script], capture_output=True, text=True, timeout=5)
                with self.subTest(case=case):
                    if case == "disabled":
                        self.assertEqual(result.returncode, 0, result.stderr)
                        self.assertEqual(result.stdout, "")
                    else:
                        self.assertNotEqual(result.returncode, 0)
                        self.assertEqual(result.stdout, "ORCA_NATIVE_UI_FAILED stage=" + case + "\n")

    def test_screen_parser_checks_dimensions_pixels_size_and_symlinks(self):
        # Pixel fixtures test the parser only and never represent an emulator run.
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "screen.ppm"
            pixels = bytearray(bytes((8, 20, 38)) * (720 * 1600))
            pixels[51:54] = bytes((40, 107, 226))
            pixels[102:105] = bytes((239, 245, 255))
            data = b"P6\n720 1600\n255\n" + pixels
            path.write_bytes(data)
            self.assertEqual(ui_boot.check_screen(path)["width"], 720)
            with self.assertRaises(ValueError):
                ui_boot.check_screen(path, application=True)
            for changed in (data[:-1], data + b"x", data.replace(b"720 1600", b"721 1600"),
                            b"P6\n720 1600\n255\n" + bytes(len(pixels))):
                path.write_bytes(changed)
                with self.assertRaises(ValueError):
                    ui_boot.check_screen(path)
            path.write_bytes(data)
            link = Path(temporary) / "link.ppm"
            link.symlink_to(path.name)
            with self.assertRaises(ValueError):
                ui_boot.check_screen(link)

    def test_graphical_console_keeps_strict_openrc_order_and_failure_checks(self):
        # Text fixtures exercise rejection logic, never guest execution.
        base = ("Linux version 7.3.11-orca fixture\nRun /sbin/init as init process\n"
                "ORCA_NATIVE_CORE_READY kernel=7.3.11-orca\n"
                "ORCA_NATIVE_DEFAULT_READY kernel=7.3.11-orca\n")
        graphical = base + "ORCA_NATIVE_UI_START width=720 height=1600\nORCA_NATIVE_SYSTEM_UI frame=locked\n"
        ui_boot.boot.check_console(graphical, "7.3.11-orca", graphical=True)
        with self.assertRaises(ValueError):
            ui_boot.boot.check_console(graphical, "7.3.11-orca")
        for changed in ("ORCA_NATIVE_SYSTEM_UI frame=locked\n" + graphical,
                        graphical + "ORCA_NATIVE_UI_FAILED\n",
                        graphical + "Kernel panic - fixture\n",
                        graphical.replace("ORCA_NATIVE_CORE_READY", "ORCA_NATIVE_CORE_MISSING")):
            with self.subTest(console=changed), self.assertRaises(ValueError):
                ui_boot.boot.check_console(changed, "7.3.11-orca", graphical=True)

    def test_qmp_matching_ids_and_errors_are_checked(self):
        for response, accepted in (({"return": {}, "id": 1}, True),
                                   ({"error": {"class": "GenericError"}, "id": 1}, False)):
            client, peer = socket.socketpair()
            vm = ui_boot.VirtualMachine.__new__(ui_boot.VirtualMachine)
            vm.qmp, vm.serial = client, 0
            vm.stream = io.BytesIO(json.dumps(response).encode() + b"\n")
            try:
                if accepted:
                    self.assertEqual(vm.command("qmp_capabilities"), {})
                else:
                    with self.assertRaises(ValueError):
                        vm.command("qmp_capabilities")
                request = json.loads(peer.recv(4096))
                self.assertEqual(request, {"execute": "qmp_capabilities", "id": 1})
            finally:
                client.close()
                peer.close()

    def test_transition_evidence_rejects_identical_frames(self):
        screens = {name: {"sha256": str(index)} for index, name in enumerate(ui_boot.SCREEN_NAMES)}
        ui_boot.check_transitions(screens)
        for first, second in (("locked.ppm", "home.ppm"), ("home.ppm", "settings.ppm"),
                              ("calculator.ppm", "result.ppm")):
            changed = {name: dict(record) for name, record in screens.items()}
            changed[second] = dict(changed[first])
            with self.subTest(first=first, second=second), self.assertRaises(ValueError):
                ui_boot.check_transitions(changed)

    def test_ui_lab_entry_is_explicit_and_disabled_in_default_console(self):
        source = (ROOT / "build/native/external/native-ui-check").read_text()
        self.assertIn("orca.native_ui_lab=1", source)
        self.assertIn("linux,dummy-virt", source)
        self.assertIn("--shell-arg --lab-allow-root", source)
        self.assertLess(source.index('[ "$requested" = 1 ] || exit 0'), source.index("mkdir -m 0700"))
        ready = (ROOT / "build/native/external/native-ready").read_text()
        self.assertLess(ready.index("ORCA_NATIVE_DEFAULT_READY"), ready.index("/usr/libexec/orca/native-ui-check"))
