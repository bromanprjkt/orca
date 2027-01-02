import ctypes
import errno
import os
from pathlib import Path
import re
import select
import struct
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import native_ui_boot


class Color(ctypes.Structure):
    _fields_ = [(field, ctypes.c_uint8) for field in ("red", "green", "blue", "alpha")]


class Rectangle(ctypes.Structure):
    _fields_ = [("x", ctypes.c_int32), ("y", ctypes.c_int32),
                ("width", ctypes.c_uint32), ("height", ctypes.c_uint32)]


class Surface(ctypes.Structure):
    _fields_ = [("api_version", ctypes.c_uint32), ("pixels", ctypes.c_void_p),
                ("size_bytes", ctypes.c_size_t), ("width", ctypes.c_uint32),
                ("height", ctypes.c_uint32), ("stride_bytes", ctypes.c_size_t)]


class Context(ctypes.Structure):
    _fields_ = [("api_version", ctypes.c_uint32), ("surface", Surface), ("clip", Rectangle)]


class Pointer(ctypes.Structure):
    _fields_ = [("active_id", ctypes.c_uint32), ("x", ctypes.c_int32),
                ("y", ctypes.c_int32), ("down", ctypes.c_int)]


class Calculator(ctypes.Structure):
    _fields_ = [("display", ctypes.c_char * 32), ("accumulator", ctypes.c_double),
                ("operation", ctypes.c_char), ("replace", ctypes.c_int),
                ("error", ctypes.c_int)]


class NativeUITests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        evidence = os.environ.get("ORCA_NATIVE_UI_EVIDENCE")
        if evidence:
            Path(evidence).mkdir(parents=True, exist_ok=True)
        cls.temporary = tempfile.TemporaryDirectory(prefix="orca-native-ui-build-")
        cls.build = Path(tempfile.mkdtemp(prefix="build-", dir=evidence)) if evidence else Path(cls.temporary.name)
        commands = []
        for component in ("core", "graphics", "runtime", "graphics/native"):
            output = cls.build / {"graphics/native": "surface"}.get(component, component)
            commands.append(["make", "-C", ROOT / component, "BUILD_DIR=" + str(output)])
        commands += [
            ["make", "-C", ROOT / "ui/native", "BUILD_DIR=" + str(cls.build / "ui"),
             "GRAPHICS_DIR=" + str(cls.build / "graphics"), "SURFACE_DIR=" + str(cls.build / "surface"),
             "RUNTIME_DIR=" + str(cls.build / "runtime"), "CORE_DIR=" + str(cls.build / "core")],
            ["make", "-C", ROOT / "applications/native", "BUILD_DIR=" + str(cls.build / "applications"),
             "UI_DIR=" + str(cls.build / "ui"), "GRAPHICS_DIR=" + str(cls.build / "graphics"),
             "SURFACE_DIR=" + str(cls.build / "surface")],
            ["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic", "-fPIC", "-c",
             "-I", ROOT / "framework/include", ROOT / "applications/native/calculator_engine.c",
             "-o", cls.build / "calculator-engine.o"],
            ["g++", "-std=c++20", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Werror", "-pedantic", "-fPIC", "-shared",
             "-I", ROOT / "framework/include", ROOT / "ui/native/toolkit.cpp",
             ROOT / "graphics/raster.cpp", cls.build / "calculator-engine.o",
             "-o", cls.build / "libui-test.so"],
        ]
        with (cls.build / "build.log").open("wb") as log:
            for command in commands:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=120)
        cls.lib = ctypes.CDLL(str(cls.build / "libui-test.so"))
        definitions = {
            "orca_ui_init": [ctypes.POINTER(Context), ctypes.POINTER(Surface)],
            "orca_ui_clear": [ctypes.POINTER(Context), Color],
            "orca_ui_panel": [ctypes.POINTER(Context), Rectangle, ctypes.c_uint32, Color],
            "orca_ui_text_width": [ctypes.c_char_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)],
            "orca_ui_text": [ctypes.POINTER(Context), ctypes.c_int32, ctypes.c_int32,
                             ctypes.c_char_p, ctypes.c_uint32, Color],
            "orca_ui_button": [ctypes.POINTER(Context), Rectangle, ctypes.c_char_p, ctypes.c_uint32,
                               ctypes.c_int, Color, Color],
            "orca_ui_contains": [Rectangle, ctypes.c_int32, ctypes.c_int32],
            "orca_ui_press": [ctypes.POINTER(Pointer), ctypes.c_uint32, Rectangle, ctypes.c_int32, ctypes.c_int32],
            "orca_ui_release": [ctypes.POINTER(Pointer), ctypes.c_uint32, Rectangle, ctypes.c_int32, ctypes.c_int32],
            "orca_ui_cancel": [ctypes.POINTER(Pointer)],
            "calculator_init": [ctypes.POINTER(Calculator)],
            "calculator_key": [ctypes.POINTER(Calculator), ctypes.c_char_p],
        }
        for name, arguments in definitions.items():
            function = getattr(cls.lib, name)
            function.argtypes = arguments
            function.restype = None if name in ("orca_ui_cancel", "calculator_init") else ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def surface(self, width=64, height=32, padding=8):
        stride = width * 4 + padding
        storage = (ctypes.c_uint8 * (32 + stride * height))(*([0xA5] * (32 + stride * height)))
        surface = Surface(1, ctypes.addressof(storage) + 16, stride * height, width, height, stride)
        context = Context()
        self.assertEqual(self.lib.orca_ui_init(ctypes.byref(context), ctypes.byref(surface)), 0)
        return storage, context

    def pixel(self, storage, context, x, y):
        offset = 16 + y * context.surface.stride_bytes + x * 4
        return bytes(storage[offset:offset + 4])

    def test_surface_clear_preserves_canaries_padding_and_metadata(self):
        storage, context = self.surface()
        metadata = bytes(context)
        self.assertEqual(self.lib.orca_ui_clear(ctypes.byref(context), Color(1, 2, 3, 255)), 0)
        self.assertEqual(bytes(context), metadata)
        self.assertEqual(bytes(storage[:16]) + bytes(storage[-16:]), b"\xA5" * 32)
        for y in range(32):
            self.assertEqual(self.pixel(storage, context, 63, y), bytes((1, 2, 3, 255)))
            offset = 16 + y * context.surface.stride_bytes + 64 * 4
            self.assertEqual(bytes(storage[offset:offset + 8]), b"\xA5" * 8)

    def test_invalid_context_and_failed_init_leave_storage_unchanged(self):
        storage, context = self.surface()
        before, metadata = bytes(storage), bytes(context)
        malformed = Surface(99, context.surface.pixels, 1, 100, 100, 400)
        self.assertEqual(self.lib.orca_ui_init(ctypes.byref(context), ctypes.byref(malformed)), -errno.EINVAL)
        self.assertEqual(bytes(context), metadata)
        context.api_version = 99
        self.assertEqual(self.lib.orca_ui_clear(ctypes.byref(context), Color(0, 0, 0, 255)), -errno.EINVAL)
        self.assertEqual(bytes(storage), before)

    def test_text_validation_is_atomic_and_widths_are_bounded(self):
        storage, context = self.surface()
        before = bytes(storage)
        for label, scale, expected in ((b"A\nB", 1, -errno.EILSEQ), ("é".encode(), 1, -errno.EILSEQ),
                                       (b"A" * 257, 1, -errno.E2BIG), (b"A", 0, -errno.EINVAL),
                                       (b"A", 9, -errno.EINVAL)):
            with self.subTest(label=label[:10], scale=scale):
                self.assertEqual(self.lib.orca_ui_text(ctypes.byref(context), 0, 0, label, scale,
                                                      Color(255, 255, 255, 255)), expected)
                self.assertEqual(bytes(storage), before)
        width = ctypes.c_uint32(42)
        self.assertEqual(self.lib.orca_ui_text_width(b"", 8, ctypes.byref(width)), 0)
        self.assertEqual(width.value, 0)
        self.assertEqual(self.lib.orca_ui_text_width(b"A" * 256, 8, ctypes.byref(width)), 0)
        self.assertEqual(width.value, 12288)

    def test_original_glyphs_preserve_case_and_clip(self):
        first, a = self.surface()
        second, b = self.surface()
        white = Color(255, 255, 255, 255)
        a.clip = b.clip = Rectangle(4, 3, 20, 12)
        self.assertEqual(self.lib.orca_ui_text(ctypes.byref(a), -1, -2, b"Orca", 2, white), 0)
        self.assertEqual(self.lib.orca_ui_text(ctypes.byref(b), -1, -2, b"ORCA", 2, white), 0)
        self.assertNotEqual(bytes(first), bytes(second))
        changed = 0
        for y in range(32):
            for x in range(64):
                if self.pixel(first, a, x, y) != b"\xA5" * 4:
                    self.assertTrue(4 <= x < 24 and 3 <= y < 15)
                    changed += 1
        self.assertGreater(changed, 0)

    def test_panels_are_symmetric_clipped_and_reject_invalid_premultiplication(self):
        storage, context = self.surface(20, 20, 0)
        black, white = Color(0, 0, 0, 255), Color(255, 255, 255, 255)
        self.lib.orca_ui_clear(ctypes.byref(context), black)
        self.assertEqual(self.lib.orca_ui_panel(ctypes.byref(context), Rectangle(2, 2, 16, 16), 6, white), 0)
        for y in range(20):
            for x in range(20):
                self.assertEqual(self.pixel(storage, context, x, y), self.pixel(storage, context, 19 - x, y))
                self.assertEqual(self.pixel(storage, context, x, y), self.pixel(storage, context, x, 19 - y))
        before = bytes(storage)
        invalid = Color(101, 0, 0, 100)
        self.assertEqual(self.lib.orca_ui_button(ctypes.byref(context), Rectangle(1, 1, 18, 18), b"A",
                                                1, 1, invalid, white), -errno.EINVAL)
        self.assertEqual(self.lib.orca_ui_panel(ctypes.byref(context), Rectangle(0, 0, 20, 20), 65, white), -errno.EINVAL)
        self.assertEqual(bytes(storage), before)

    def test_coordinate_overflow_and_invalid_label_do_not_partially_draw_buttons(self):
        storage, context = self.surface()
        before = bytes(storage)
        white = Color(255, 255, 255, 255)
        self.assertEqual(self.lib.orca_ui_text(ctypes.byref(context), 2147483647, 0, b"A", 1, white), -errno.EOVERFLOW)
        self.assertEqual(self.lib.orca_ui_panel(ctypes.byref(context), Rectangle(0, 2147483640, 16, 20),
                                               4, white), -errno.EOVERFLOW)
        self.assertEqual(self.lib.orca_ui_button(ctypes.byref(context), Rectangle(0, 0, 50, 20), b"Bad\n",
                                                1, 0, white, white), -errno.EILSEQ)
        self.assertEqual(bytes(storage), before)

    def test_pointer_capture_release_and_cancel_use_half_open_bounds(self):
        pointer, bounds = Pointer(), Rectangle(10, 10, 20, 20)
        self.assertEqual(self.lib.orca_ui_contains(bounds, 10, 10), 1)
        self.assertEqual(self.lib.orca_ui_contains(bounds, 30, 10), 0)
        self.assertEqual(self.lib.orca_ui_press(ctypes.byref(pointer), 1, bounds, 15, 15), 1)
        self.assertEqual(self.lib.orca_ui_press(ctypes.byref(pointer), 2, bounds, 15, 15), 0)
        self.assertEqual(self.lib.orca_ui_release(ctypes.byref(pointer), 2, bounds, 15, 15), 0)
        self.assertEqual(self.lib.orca_ui_release(ctypes.byref(pointer), 1, bounds, 30, 15), 0)
        self.assertEqual(pointer.active_id, 0)
        self.lib.orca_ui_press(ctypes.byref(pointer), 1, bounds, 15, 15)
        self.lib.orca_ui_cancel(ctypes.byref(pointer))
        self.assertEqual(self.lib.orca_ui_release(ctypes.byref(pointer), 1, bounds, 15, 15), 0)
        self.lib.orca_ui_press(ctypes.byref(pointer), 1, bounds, 15, 15)
        self.assertEqual(self.lib.orca_ui_release(ctypes.byref(pointer), 1, bounds, 15, 15), 1)
        self.assertEqual(bytes(pointer), bytes(Pointer()))

    def calculator(self, *keys):
        calculator = Calculator()
        self.lib.calculator_init(ctypes.byref(calculator))
        for key in keys:
            self.lib.calculator_key(ctypes.byref(calculator), key.encode())
        return calculator

    def test_calculator_arithmetic_is_real_immediate_sequential_evaluation(self):
        for keys, expected in ((("1", "+", "2", "="), b"3"),
                               (("8", "/", "2", "="), b"4"),
                               (("2", "+", "3", "*", "4", "="), b"20"),
                               (("1", "2", ".", "5", "+/-"), b"-12.5"),
                               (("5", "0", "%"), b"0.5"),
                               (("1", "2", "DEL"), b"1")):
            with self.subTest(keys=keys):
                self.assertEqual(self.calculator(*keys).display, expected)

    def test_calculator_errors_and_bounds_are_explicit_and_clear_recovers(self):
        calculator = self.calculator("9", "/", "0", "=")
        self.assertEqual(calculator.display, b"ERROR")
        self.assertEqual(self.lib.calculator_key(ctypes.byref(calculator), b"2"), -errno.ERANGE)
        self.assertEqual(self.lib.calculator_key(ctypes.byref(calculator), b"AC"), 0)
        self.assertEqual(calculator.display, b"0")
        for _ in range(15):
            self.lib.calculator_key(ctypes.byref(calculator), b"8")
        before = bytes(calculator)
        self.assertEqual(self.lib.calculator_key(ctypes.byref(calculator), b"8"), -errno.E2BIG)
        self.assertEqual(bytes(calculator), before)
        self.assertEqual(self.lib.calculator_key(ctypes.byref(calculator), b"invalid"), -errno.EINVAL)
        self.assertEqual(self.lib.calculator_key(None, None), -errno.EINVAL)

    def test_public_header_is_cxx_compatible_and_programs_have_no_qt_dependency(self):
        source = self.build / "ui-consumer.cpp"
        source.write_text('#include <orca/ui.h>\nint main() { orca_ui_pointer p{}; orca_ui_cancel(&p); return p.down; }\n')
        subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-I", ROOT / "framework/include",
                        source, self.build / "ui/liborca-ui.a", self.build / "graphics/liborca-graphics.a",
                        "-o", self.build / "ui-consumer"], check=True, capture_output=True, timeout=30)
        subprocess.run([self.build / "ui-consumer"], check=True, timeout=3)
        for relative in ("ui/orca-system-ui", "applications/org.orca.calculator/orca-calculator"):
            dynamic = subprocess.check_output(["readelf", "-dW", self.build / relative], text=True, timeout=5)
            self.assertNotIn("libQt", dynamic)
            self.assertNotIn("libwayland", dynamic)
            self.assertNotIn("libapk", dynamic)

    def test_system_ui_and_app_require_a_real_display_session(self):
        environment = {"PATH": os.environ["PATH"]}
        for relative in ("ui/orca-system-ui", "applications/org.orca.calculator/orca-calculator"):
            result = subprocess.run([self.build / relative], env=environment, capture_output=True, timeout=3)
            self.assertEqual(result.returncode, 2)

    def test_raster_and_calculator_stress_fixture_preserves_buffer_boundaries(self):
        program = self.build / "native-ui-stress"
        subprocess.run(["gcc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "-I", ROOT / "framework/include", ROOT / "tests/unit/native_ui_stress.c",
                        ROOT / "applications/native/calculator_engine.c", self.build / "ui/liborca-ui.a",
                        self.build / "graphics/liborca-graphics.a", "-lstdc++", "-o", program],
                       check=True, capture_output=True, timeout=30)
        result = subprocess.run([program], capture_output=True, check=True, text=True, timeout=5)
        self.assertIn("Native UI raster and calculator sanitizer stress passed", result.stdout)

    def start_session(self, battery=True, allow_root=True):
        temporary = tempfile.TemporaryDirectory(prefix="orca-ui-session-")
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        self.power = self.directory / "power"
        self.power.mkdir()
        if battery:
            pack = self.power / "battery"
            pack.mkdir()
            for key, value in {"type": "Battery", "capacity": "67", "voltage_now": "4100000",
                               "cycle_count": "42", "status": "Discharging"}.items():
                (pack / key).write_text(value + "\n")
        self.input_read, self.input_write = os.pipe()
        self.output = self.directory / "frame.rgba"
        command = [self.build / "surface/orca-compositor", "--socket", self.directory / "display",
                   "--width", "720", "--height", "1600", "--output", self.output,
                   "--test-input-fd", str(self.input_read), "--shell", self.build / "ui/orca-system-ui",
                   "--shell-arg", "--applications", "--shell-arg", self.build / "applications",
                   "--shell-arg", "--power-sysfs", "--shell-arg", self.power]
        if allow_root and os.geteuid() == 0:
            command += ["--shell-arg", "--lab-allow-root"]
        self.server = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                       pass_fds=(self.input_read,))
        self.pending = bytearray()
        self.lines = []
        self.history = []
        self.addCleanup(self.stop_session)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=locked")

    def stop_session(self):
        self.server.terminate()
        try:
            output = self.server.communicate(timeout=4)[0]
        except subprocess.TimeoutExpired:
            self.server.kill()
            output = self.server.communicate(timeout=2)[0]
        self.history.append(output.decode(errors="replace"))
        evidence = os.environ.get("ORCA_NATIVE_UI_EVIDENCE")
        if evidence:
            (Path(evidence) / (self.id().rsplit(".", 1)[-1] + ".log")).write_text("\n".join(self.history))
        for descriptor in (self.input_read, self.input_write):
            os.close(descriptor)

    def expect(self, prefix, timeout=5):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            for index, line in enumerate(self.lines):
                if line.startswith(prefix):
                    return self.lines.pop(index)
            readable, _, _ = select.select([self.server.stdout], [], [], 0.05)
            if readable:
                data = os.read(self.server.stdout.fileno(), 65536)
                if not data:
                    break
                self.pending.extend(data)
                while b"\n" in self.pending:
                    line, _, self.pending = self.pending.partition(b"\n")
                    self.lines.append(line.decode(errors="replace"))
                    self.history.append(self.lines[-1])
        self.fail(f"Missing {prefix!r}. Actual process log {self.history!r}")

    def inject(self, kind, x=0, y=0, code=0, value=1):
        os.write(self.input_write, struct.pack("<IIIIiiIi", kind, 0, 0, 0, x, y, code, value))

    def tap(self, x, y):
        self.inject(4, x=x, y=y, value=1)
        self.inject(4, x=x, y=y, value=0)

    def frame_pixel(self, x, y):
        frame = self.output.read_bytes()
        self.assertEqual(len(frame), 720 * 1600 * 4)
        offset = (y * 720 + x) * 4
        return frame[offset:offset + 4]

    def check_capture(self, name):
        # Exercise the VM pixel checks on real host-rendered process output.
        # This covers their contract with the renderer, without claiming a VM.
        rgba = self.output.read_bytes()
        self.assertEqual(len(rgba), 720 * 1600 * 4)
        rgb = bytearray(720 * 1600 * 3)
        for channel in range(3):
            rgb[channel::3] = rgba[channel::4]
        path = self.directory / name
        path.write_bytes(b"P6\n720 1600\n255\n" + rgb)
        native_ui_boot.check_screen(path, name in ("calculator.ppm", "result.ppm"), scene=name)

    def expect_background(self, rgba):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            if self.frame_pixel(0, 0) == bytes(rgba):
                return
            time.sleep(0.01)
        self.assertEqual(self.frame_pixel(0, 0), bytes(rgba))

    def test_actual_compositor_shell_runtime_app_and_home_round_trip(self):
        self.start_session()
        shell = self.expect("ORCA_NATIVE_SYSTEM_UI_PROCESS pid=")
        shell_pid = int(shell.rsplit("=", 1)[-1])
        self.assertNotEqual(shell_pid, self.server.pid)
        self.assertEqual(self.frame_pixel(0, 0), bytes((8, 20, 38, 255)))
        self.check_capture("locked.ppm")
        self.tap(360, 1118)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.check_capture("home.ppm")
        self.tap(360, 721)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=settings")
        self.check_capture("settings.ppm")
        self.assertEqual(self.expect("ORCA_NATIVE_POWER "),
                         "ORCA_NATIVE_POWER valid=15 capacity=67 status=3 voltage_mv=4100 cycles=42")
        self.tap(360, 1468)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.tap(360, 585)
        ready = self.expect("ORCA_NATIVE_APP_READY id=org.orca.calculator")
        application_pid = int(re.search(r"pid=(\d+)", ready).group(1))
        self.assertNotIn(application_pid, (shell_pid, self.server.pid))
        self.assertEqual(self.frame_pixel(0, 0), bytes((11, 16, 28, 255)))
        self.check_capture("calculator.ppm")
        result_before = self.output.read_bytes()
        # Pointer input goes through the real four-column app keypad.
        for x, y in ((99, 1257), (621, 1257), (273, 1257), (621, 1465)):
            self.tap(x, y)
        self.expect("ORCA_NATIVE_CALCULATOR value=3")
        self.assertNotEqual(self.output.read_bytes(), result_before)
        # Result digit 3 is the real toolkit 5x7 glyph at scale 5.
        # Its leftmost pixel in row zero is foreground, row one is background.
        self.assertEqual(self.frame_pixel(674, 493), bytes((239, 244, 255, 255)))
        self.assertEqual(self.frame_pixel(674, 498), bytes((11, 16, 28, 255)))
        self.check_capture("result.ppm")
        # Real Linux key codes are delivered to the focused app as well.
        for key in (46, 9, 12, 4, 28):  # C, 8, minus, 3, Enter.
            self.inject(5, code=key)
        self.expect("ORCA_NATIVE_CALCULATOR value=5")
        self.tap(360, 1595)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.assertEqual(self.frame_pixel(0, 0), bytes((8, 20, 38, 255)))
        self.tap(360, 1468)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=locked")
        self.inject(5, code=116)
        time.sleep(0.1)
        self.tap(360, 585)  # Calculator remains inaccessible while locked.
        time.sleep(0.1)
        self.assertEqual(self.frame_pixel(0, 0), bytes((8, 20, 38, 255)))
        self.tap(360, 1118)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.tap(360, 585)
        self.expect_background((11, 16, 28, 255))
        self.inject(5, code=1)  # Escape exits the app, runtime reaps and returns home.
        self.expect("ORCA_NATIVE_APP_EXIT state=1 code=0 signal=0")
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")

    def test_touch_release_does_not_unlock_without_a_matching_button_press(self):
        self.start_session()
        self.inject(4, x=20, y=50, value=1)
        self.inject(4, x=360, y=1118, value=0)
        time.sleep(0.1)
        self.tap(360, 585)
        time.sleep(0.1)
        self.assertEqual(self.frame_pixel(0, 0), bytes((8, 20, 38, 255)))
        self.tap(360, 1118)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")

    def test_missing_battery_is_unavailable_in_actual_settings(self):
        self.start_session(battery=False)
        self.tap(360, 1118)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.tap(360, 721)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=settings")
        self.assertEqual(self.expect("ORCA_NATIVE_POWER "),
                         "ORCA_NATIVE_POWER valid=0 capacity=-1 status=0 voltage_mv=-1 cycles=-1")

    @unittest.skipUnless(os.geteuid() == 0, "Only root needs the explicit VM lab opt-in")
    def test_root_app_launch_is_rejected_without_the_explicit_lab_option(self):
        self.start_session(allow_root=False)
        self.tap(360, 1118)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.tap(360, 585)
        self.expect("ORCA_NATIVE_APP_LAUNCH_FAILED errno=1")
        self.assertEqual(self.frame_pixel(0, 0), bytes((8, 20, 38, 255)))

    @unittest.skipIf(os.geteuid() == 0, "Terminal always requires a regular user")
    def test_actual_system_ui_launches_terminal_and_switches_separate_app_processes(self):
        self.start_session()
        self.tap(360, 1118)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.tap(360, 585)
        first = self.expect("ORCA_NATIVE_APP_READY id=org.orca.calculator")
        calculator_pid = int(re.search(r"pid=(\d+)", first).group(1))
        self.tap(360, 1595)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.tap(360, 857)
        terminal = self.expect("ORCA_NATIVE_APP_READY id=org.orca.terminal")
        terminal_pid = int(re.search(r"pid=(\d+)", terminal).group(1))
        self.assertNotEqual(terminal_pid, calculator_pid)
        self.assertFalse(Path(f"/proc/{calculator_pid}").exists())
        self.expect_background((9, 17, 27, 255))
        self.tap(360, 1595)
        self.expect("ORCA_NATIVE_SYSTEM_UI frame=home")
        self.tap(360, 585)
        replacement = self.expect("ORCA_NATIVE_APP_READY id=org.orca.calculator")
        self.assertNotEqual(int(re.search(r"pid=(\d+)", replacement).group(1)), calculator_pid)
        self.assertFalse(Path(f"/proc/{terminal_pid}").exists())
        self.expect_background((11, 16, 28, 255))
