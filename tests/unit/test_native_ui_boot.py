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
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import native_ui_boot as ui_boot


class NativeUiBootTests(unittest.TestCase):
    @staticmethod
    def screen(scene):
        # These PPM fixtures exercise capture ordering, without emulating a VM.
        application = scene in ("calculator.ppm", "result.ppm")
        background = (11, 16, 28) if application else (8, 20, 38)
        pixels = bytearray(bytes(background) * (720 * 1600))
        pixels[51:54], pixels[102:105] = bytes((40, 107, 226)), bytes((239, 245, 255))
        anchors = {
            "locked.ppm": ((48, 1074, (40, 107, 226)),),
            "home.ppm": ((48, 541, (40, 107, 226)), (48, 677, (27, 43, 67)),
                         (48, 1424, (27, 43, 67))),
            "settings.ppm": ((48, 1424, (27, 43, 67)),),
            "calculator.ppm": ((24, 541, (35, 45, 65)), (600, 541, (45, 104, 218))),
            "result.ppm": ((24, 541, (35, 45, 65)), (600, 541, (45, 104, 218))),
        }
        for x, y, color in anchors[scene]:
            offset = (y * 720 + x) * 3
            pixels[offset:offset + 3] = bytes(color)
        if scene == "result.ppm":
            for row, bits in enumerate((30, 1, 1, 14, 1, 1, 30)):
                for column in range(5):
                    color = (239, 244, 255) if bits & (1 << (4 - column)) else background
                    for dy in range(5):
                        for dx in range(5):
                            offset = ((493 + row * 5 + dy) * 720 + 674 + column * 5 + dx) * 3
                            pixels[offset:offset + 3] = bytes(color)
        return b"P6\n720 1600\n255\n" + pixels

    def capture(self, path, frames):
        clock = [100.0]
        vm = ui_boot.VirtualMachine.__new__(ui_boot.VirtualMachine)
        vm.deadline = clock[0] + 30
        vm.pump = mock.Mock(side_effect=lambda seconds=0: clock.__setitem__(0, clock[0] + seconds))
        frames = iter(frames)

        def command(name, arguments):
            self.assertEqual(name, "screendump")
            self.assertEqual(arguments, {"filename": str(path)})
            path.write_bytes(next(frames))

        vm.command = mock.Mock(side_effect=command)
        return vm, clock

    def test_capture_waits_for_the_rendered_frame_after_blank_scanout(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "locked.ppm"
            blank = b"P6\n720 1600\n255\n" + bytes(720 * 1600 * 3)
            expected = self.screen("locked.ppm")
            vm, clock = self.capture(path, (blank, blank, expected))
            # Pending serial data can return immediately from every pump.
            vm.pump.side_effect = lambda seconds=0: clock.__setitem__(0, clock[0] + 0.001)
            with mock.patch.object(ui_boot.time, "monotonic", side_effect=lambda: clock[0]):
                report = vm.screenshot(path)
            self.assertEqual(vm.command.call_count, 3)
            self.assertGreaterEqual(clock[0], 100.2)
            self.assertEqual(path.read_bytes(), expected)
            self.assertEqual(report["sha256"], ui_boot.boot.digest(path))

    def test_capture_times_out_and_retains_the_last_invalid_frame(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "locked.ppm"
            blank = b"P6\n720 1600\n255\n" + bytes(720 * 1600 * 3)
            vm, clock = self.capture(path, (blank,) * 400)
            vm.deadline = clock[0] + 0.25
            with mock.patch.object(ui_boot.time, "monotonic", side_effect=lambda: clock[0]), \
                    self.assertRaisesRegex(ValueError, r"capture timed out.*locked\.ppm"):
                vm.screenshot(path)
            self.assertGreater(vm.command.call_count, 1)
            self.assertEqual(path.read_bytes(), blank)
            self.assertLessEqual(clock[0], vm.deadline)

    def test_capture_also_has_a_shorter_deadline_than_the_whole_vm(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "locked.ppm"
            blank = b"P6\n720 1600\n255\n" + bytes(720 * 1600 * 3)
            vm, clock = self.capture(path, (blank,) * 10)
            with mock.patch.object(ui_boot.time, "monotonic", side_effect=lambda: clock[0]), \
                    mock.patch.object(ui_boot, "CAPTURE_TIMEOUT", 0.25), \
                    self.assertRaisesRegex(ValueError, "capture timed out"):
                vm.screenshot(path)
            self.assertAlmostEqual(clock[0], 100.25)
            self.assertLess(clock[0], vm.deadline)

    def test_capture_rejects_previous_pages_and_waits_for_result_pixels(self):
        with tempfile.TemporaryDirectory() as temporary:
            for previous, scene in (("locked.ppm", "home.ppm"), ("home.ppm", "settings.ppm"),
                                    ("calculator.ppm", "result.ppm")):
                with self.subTest(scene=scene):
                    path = Path(temporary) / scene
                    vm, clock = self.capture(path, (self.screen(previous), self.screen(scene)))
                    with mock.patch.object(ui_boot.time, "monotonic", side_effect=lambda: clock[0]):
                        vm.screenshot(path, scene == "result.ppm")
                    self.assertEqual(vm.command.call_count, 2)
                    self.assertEqual(path.read_bytes(), self.screen(scene))

    def test_scene_checks_preserve_each_page_and_the_calculator_result(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "screen.ppm"
            for scene in ui_boot.SCREEN_NAMES:
                with self.subTest(scene=scene):
                    path.write_bytes(self.screen(scene))
                    application = scene in ("calculator.ppm", "result.ppm")
                    ui_boot.check_screen(path, application, scene=scene)
                    if scene == "result.ppm":
                        pixels = bytearray(path.read_bytes())
                        pixels[len(b"P6\n720 1600\n255\n") + (493 * 720 + 674) * 3] ^= 1
                        path.write_bytes(pixels)
                        with self.assertRaises(ui_boot.ScreenPending):
                            ui_boot.check_screen(path, application, scene=scene)

    def test_capture_does_not_retry_invalid_geometry_or_guest_failure(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "locked.ppm"
            vm, clock = self.capture(path, (b"P6\n1 1\n255\n\0\0\0",))
            with mock.patch.object(ui_boot.time, "monotonic", side_effect=lambda: clock[0]), \
                    self.assertRaisesRegex(ValueError, "different screen geometry"):
                vm.screenshot(path)
            self.assertEqual(vm.command.call_count, 1)
            vm.pump.side_effect = ValueError("native graphical guest reported failure (BUG:)")
            with mock.patch.object(ui_boot.time, "monotonic", side_effect=lambda: clock[0]), \
                    self.assertRaisesRegex(ValueError, "guest reported failure"):
                vm.screenshot(path)
            self.assertEqual(vm.command.call_count, 1)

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

    def test_wait_timeout_identifies_the_expected_frame_without_masking_guest_failure(self):
        vm = ui_boot.VirtualMachine.__new__(ui_boot.VirtualMachine)
        vm.console = bytearray(b"ORCA_NATIVE_SYSTEM_UI frame=locked\n")
        vm.pump = mock.Mock(side_effect=ValueError("native graphical boot timed out"))
        with self.assertRaisesRegex(ValueError, "timed out waiting for ORCA_NATIVE_SYSTEM_UI frame=home"):
            vm.wait("ORCA_NATIVE_SYSTEM_UI frame=home")
        failure = ValueError("native graphical guest reported failure (BUG:)")
        vm.pump.side_effect = failure
        with self.assertRaises(ValueError) as raised:
            vm.wait("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.assertIs(raised.exception, failure)
        # A marker from a previous interaction cannot satisfy a later wait.
        vm.console.extend(b"ORCA_NATIVE_SYSTEM_UI frame=home\r\n")
        vm.pump.reset_mock()
        vm.pump.side_effect = ValueError("native graphical boot timed out")
        vm.wait("ORCA_NATIVE_SYSTEM_UI frame=home")
        vm.pump.assert_not_called()
        with self.assertRaisesRegex(ValueError, "timed out waiting for"):
            vm.wait("ORCA_NATIVE_SYSTEM_UI frame=home", len(vm.console))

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
        self.assertIn("--tty /dev/tty0", source)
        self.assertLess(source.index('[ "$requested" = 1 ] || exit 0'), source.index("mkdir -m 0700"))
        ready = (ROOT / "build/native/external/native-ready").read_text()
        self.assertLess(ready.index("ORCA_NATIVE_DEFAULT_READY"), ready.index("/usr/libexec/orca/native-ui-check"))
