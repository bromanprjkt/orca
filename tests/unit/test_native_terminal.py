import ctypes
import errno
import fcntl
import os
from pathlib import Path
import random
import re
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import termios
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]


class Screen(ctypes.Structure):
    _fields_ = [("columns", ctypes.c_uint32), ("rows", ctypes.c_uint32),
                ("cursor_x", ctypes.c_uint32), ("cursor_y", ctypes.c_uint32),
                ("wrap_pending", ctypes.c_uint32), ("cells", (ctypes.c_char * 129) * 64),
                ("escape", ctypes.c_uint32), ("escape_bytes", ctypes.c_uint32),
                ("parameters", ctypes.c_char * 32), ("parameter_count", ctypes.c_size_t),
                ("generation", ctypes.c_uint64)]


class Exit(ctypes.Structure):
    _fields_ = [("exited", ctypes.c_int), ("exit_code", ctypes.c_int), ("signal_number", ctypes.c_int)]


class Lines:
    def __init__(self, process):
        self.process = process
        self.pending = bytearray()
        self.lines = []
        self.history = []

    def expect(self, prefix, timeout=4):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            for index, line in enumerate(self.lines):
                if line.startswith(prefix):
                    return self.lines.pop(index)
            ready, _, _ = select.select([self.process.stdout], [], [], 0.02)
            if ready:
                data = os.read(self.process.stdout.fileno(), 65536)
                if not data:
                    break
                self.pending.extend(data)
                while b"\n" in self.pending:
                    line, _, self.pending = self.pending.partition(b"\n")
                    self.lines.append(line.decode(errors="replace"))
                    self.history.append(self.lines[-1])
        raise AssertionError(f"Missing {prefix!r}. Actual process log {self.history!r}")


class NativeTerminalTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="orca-terminal-build-")
        evidence = os.environ.get("ORCA_NATIVE_TERMINAL_EVIDENCE")
        cls.build = Path(tempfile.mkdtemp(prefix="build-", dir=evidence)) if evidence else Path(cls.temporary.name)
        commands = []
        for component, name in (("graphics", "graphics"), ("graphics/native", "surface")):
            commands.append(["make", "-C", ROOT / component, "BUILD_DIR=" + str(cls.build / name)])
        commands.append(["g++", "-std=c++20", "-fno-exceptions", "-fno-rtti", "-O2", "-g", "-Wall", "-Wextra", "-Werror", "-pedantic",
                         "-I", ROOT / "framework/include", "-fPIC", "-c", ROOT / "ui/native/toolkit.cpp",
                         "-o", cls.build / "toolkit.o"])
        cls.binary = cls.build / "orca-terminal"
        common = ["gcc", "-std=c11", "-O2", "-g", "-Wall", "-Wextra", "-Werror", "-pedantic"]
        sources = [ROOT / "applications/native/terminal_model.c", ROOT / "applications/native/terminal_pty.c"]
        commands.append([*common, "-fPIC", "-shared", *sources, "-o", cls.build / "libterminal-test.so"])
        commands.append([*common, "-I", ROOT / "framework/include", ROOT / "applications/native/terminal.c",
                         *sources, cls.build / "toolkit.o", cls.build / "surface/liborca-surface.a",
                         cls.build / "graphics/liborca-graphics.a", "-lstdc++", "-o", cls.binary])
        commands.append([*common, "-I", ROOT / "framework/include",
                         ROOT / "tests/unit/native_compositor_client.c", cls.build / "surface/liborca-surface.a",
                         cls.build / "graphics/liborca-graphics.a", "-lstdc++", "-o", cls.build / "fixture-shell"])
        with (cls.build / "build.log").open("wb") as log:
            for command in commands:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=120)
        cls.library_path = cls.build / "libterminal-test.so"
        cls.lib = ctypes.CDLL(str(cls.library_path))
        signatures = {
            "terminal_screen_init": [ctypes.POINTER(Screen), ctypes.c_uint, ctypes.c_uint],
            "terminal_screen_clear": [ctypes.POINTER(Screen)],
            "terminal_screen_feed": [ctypes.POINTER(Screen), ctypes.c_void_p, ctypes.c_size_t],
            "terminal_pty_open": [ctypes.c_uint, ctypes.c_uint, ctypes.POINTER(ctypes.c_void_p)],
            "terminal_pty_descriptor": [ctypes.c_void_p],
            "terminal_pty_child": [ctypes.c_void_p],
            "terminal_pty_read": [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t],
            "terminal_pty_send": [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t],
            "terminal_pty_flush": [ctypes.c_void_p],
            "terminal_pty_interrupt": [ctypes.c_void_p],
            "terminal_pty_poll": [ctypes.c_void_p, ctypes.POINTER(Exit)],
            "terminal_pty_close": [ctypes.c_void_p],
        }
        for name, arguments in signatures.items():
            function = getattr(cls.lib, name)
            function.argtypes = arguments
            function.restype = ctypes.c_ssize_t if name == "terminal_pty_read" else ctypes.c_int
        cls.lib.terminal_screen_clear.restype = None

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def screen(self, columns=16, rows=4):
        screen = Screen()
        self.assertEqual(self.lib.terminal_screen_init(ctypes.byref(screen), columns, rows), 0)
        return screen

    def feed(self, screen, data):
        self.assertEqual(self.lib.terminal_screen_feed(ctypes.byref(screen), data, len(data)), 0)

    def row(self, screen, index):
        return bytes(screen.cells[index])[:screen.columns]

    def test_ascii_newline_carriage_return_backspace_tab_and_wrap(self):
        screen = self.screen(8, 4)
        self.feed(screen, b"abcdefgh\r\nnext\bT\t!")
        self.assertEqual(self.row(screen, 0), b"abcdefgh")
        self.assertEqual(self.row(screen, 1), b"nexT   !")
        self.feed(screen, b"X")
        self.assertEqual(self.row(screen, 2), b"X       ")

    def test_scrolling_is_bounded_and_line_terminators_are_preserved(self):
        screen = self.screen(8, 3)
        self.feed(screen, b"one\r\ntwo\r\nthree\r\nfour")
        self.assertEqual([self.row(screen, i) for i in range(3)], [b"two     ", b"three   ", b"four    "])
        self.assertTrue(all(bytes(screen.cells[i])[8] == 0 for i in range(3)))

    def test_csi_cursor_and_erase_use_actual_buffer(self):
        screen = self.screen()
        self.feed(screen, b"original\x1b[2;3HX\x1b[1DZ\x1b[2K")
        self.assertEqual(self.row(screen, 0), b"original        ")
        self.assertEqual(self.row(screen, 1), b" " * 16)
        self.feed(screen, b"\x1b[2Jclean")
        self.assertEqual(self.row(screen, 0), b"clean           ")

    def test_control_strings_queries_and_non_ascii_cannot_escape_the_model(self):
        screen = self.screen(32, 2)
        self.feed(screen, b"a\x1b]52;clipboard-secret\x07b\x1bPpayload\x1b\\c\x1b[31md\x1b[6ne\xff")
        self.assertEqual(self.row(screen, 0)[:6], b"abcde?")
        self.assertNotIn(b"secret", bytes(screen))
        self.assertNotIn(b"payload", bytes(screen))

    def test_invalid_dimensions_and_oversized_output_fail_without_writes(self):
        screen = self.screen()
        before = bytes(screen)
        self.assertEqual(self.lib.terminal_screen_init(ctypes.byref(screen), 129, 64), -errno.EINVAL)
        self.assertEqual(bytes(screen), before)
        self.assertEqual(self.lib.terminal_screen_feed(ctypes.byref(screen), b"x" * 4097, 4097), -errno.E2BIG)
        self.assertEqual(bytes(screen), before)
        self.assertEqual(self.lib.terminal_screen_feed(ctypes.byref(screen), None, 1), -errno.EINVAL)

    def test_random_output_and_long_escape_sequences_preserve_model_bounds(self):
        screen = self.screen(128, 64)
        generator = random.Random(0x4F524341)
        for _ in range(128):
            data = generator.randbytes(4096)
            self.feed(screen, data)
            self.assertLess(screen.cursor_x, screen.columns)
            self.assertLess(screen.cursor_y, screen.rows)
            self.assertLess(screen.parameter_count, 32)
            self.assertTrue(all(bytes(screen.cells[i])[128] == 0 for i in range(64)))
        self.feed(screen, b"\x1b]" + b"x" * 2048)
        self.feed(screen, b"\x07\r\nRECOVERED")
        self.assertTrue(any(b"RECOVERED" in self.row(screen, i) for i in range(64)))

    def open_pty(self):
        if os.geteuid() == 0:
            self.skipTest("Terminal always refuses root. Positive PTY tests require a normal account.")
        self.pty = ctypes.c_void_p()
        self.assertEqual(self.lib.terminal_pty_open(60, 24, ctypes.byref(self.pty)), 0)
        self.child = self.lib.terminal_pty_child(self.pty)
        self.master = self.lib.terminal_pty_descriptor(self.pty)
        self.addCleanup(self.close_pty)
        self.send(b"stty -echo\r")
        deadline = time.monotonic() + 3
        while termios.tcgetattr(self.master)[3] & termios.ECHO:
            self.assertLess(time.monotonic(), deadline)
            self.lib.terminal_pty_flush(self.pty)
            time.sleep(0.01)
        self.collect(0.05)

    def close_pty(self):
        if self.pty:
            result = self.lib.terminal_pty_close(self.pty)
            if result == -errno.ETIMEDOUT:
                result = self.lib.terminal_pty_close(self.pty)
            self.pty = None
            self.assertEqual(result, 0)

    def send(self, data):
        self.assertLessEqual(len(data), 256)
        self.assertEqual(self.lib.terminal_pty_send(self.pty, data, len(data)), 0)

    def collect(self, seconds=0.1, contains=None):
        data = bytearray()
        buffer = ctypes.create_string_buffer(4096)
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            self.lib.terminal_pty_flush(self.pty)
            count = self.lib.terminal_pty_read(self.pty, buffer, len(buffer))
            if count > 0:
                data.extend(buffer.raw[:count])
                if contains is not None and contains in data:
                    return bytes(data)
            elif count not in (0, -errno.EAGAIN, -errno.EWOULDBLOCK, -errno.EINTR):
                self.fail(f"PTY read failed {count}")
            time.sleep(0.005)
        if contains is not None:
            self.fail(f"Actual PTY did not emit {contains!r}, received {bytes(data)!r}")
        return bytes(data)

    def test_real_pty_has_tty_dimensions_same_identity_and_a_fixed_environment(self):
        os.environ["ORCA_TERMINAL_TEST_SECRET"] = "must-not-inherit"
        self.addCleanup(os.environ.pop, "ORCA_TERMINAL_TEST_SECRET", None)
        self.open_pty()
        self.send(b"test -t 0 && test -t 1 && printf 'REAL_TTY\\n'; stty size; printf 'UID=%s TERM=%s SECRET=%s\\n' \
                  \"$(id -u)\" \"$TERM\" \"${ORCA_TERMINAL_TEST_SECRET-unset}\"\r")
        result = self.collect(3, b"SECRET=unset")
        self.assertIn(b"REAL_TTY\r\n", result)
        self.assertIn(b"24 60\r\n", result)
        self.assertIn(f"UID={os.geteuid()} TERM=dumb SECRET=unset".encode(), result)

    def test_exec_closes_inherited_application_descriptors(self):
        with tempfile.TemporaryFile() as file:
            descriptor = fcntl.fcntl(file.fileno(), fcntl.F_DUPFD, 100)
            os.set_inheritable(descriptor, True)
            try:
                self.open_pty()
                self.send(f"test ! -e /proc/$$/fd/{descriptor} && printf 'NO_LEAK\\n'\r".encode())
                self.collect(3, b"NO_LEAK\r\n")
            finally:
                os.close(descriptor)

    def test_ctrl_c_interrupts_foreground_job_and_shell_remains_usable(self):
        self.open_pty()
        self.send(b"sleep 30\r")
        deadline = time.monotonic() + 3
        while os.tcgetpgrp(self.master) == self.child:
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.01)
        foreground = os.tcgetpgrp(self.master)
        self.assertNotEqual(foreground, os.getpgrp())
        self.assertEqual(self.lib.terminal_pty_interrupt(self.pty), 0)
        while os.tcgetpgrp(self.master) != self.child:
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.01)
        self.send(b"printf 'AFTER_INTERRUPT\\n'\r")
        self.collect(3, b"AFTER_INTERRUPT\r\n")

    def state(self, pid):
        try:
            return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0]
        except FileNotFoundError:
            return None

    def test_close_kills_session_jobs_reaps_shell_and_preserves_unrelated_group(self):
        sentinel = subprocess.Popen(["/bin/sleep", "30"], start_new_session=True)
        def stop_sentinel():
            if sentinel.poll() is None:
                sentinel.kill()
            sentinel.wait(timeout=3)
        self.addCleanup(stop_sentinel)
        self.open_pty()
        self.send(b"sleep 30 & printf '__BACKGROUND__%s\\n' \"$!\"; sleep 30\r")
        output = self.collect(3, b"__BACKGROUND__")
        if re.search(rb"__BACKGROUND__(\d+)", output) is None:
            output += self.collect(1)
        background = int(re.search(rb"__BACKGROUND__(\d+)", output).group(1))
        deadline = time.monotonic() + 3
        while os.tcgetpgrp(self.master) == self.child:
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.01)
        foreground = os.tcgetpgrp(self.master)
        self.close_pty()
        for pid in (background, foreground):
            self.assertIn(self.state(pid), (None, "Z"))
        with self.assertRaises(ChildProcessError):
            os.waitpid(self.child, os.WNOHANG)
        self.assertIsNone(sentinel.poll())
        sentinel.terminate()
        sentinel.wait(timeout=3)

    def test_exit_status_is_observed_before_close_reaps_the_child(self):
        self.open_pty()
        self.send(b"exit 7\r")
        result = Exit()
        deadline = time.monotonic() + 3
        while not result.exited:
            self.assertLess(time.monotonic(), deadline)
            self.assertEqual(self.lib.terminal_pty_poll(self.pty, ctypes.byref(result)), 0)
            time.sleep(0.01)
        self.assertEqual((result.exit_code, result.signal_number), (7, 0))
        self.assertEqual(self.state(self.child), "Z")
        self.close_pty()
        with self.assertRaises(ChildProcessError):
            os.waitpid(self.child, os.WNOHANG)

    def test_input_and_read_limits_reject_binary_and_oversized_data(self):
        self.open_pty()
        for value, expected in ((b"x" * 257, -errno.E2BIG), (b"x\x00y", -errno.EILSEQ),
                                (b"\xff", -errno.EILSEQ)):
            self.assertEqual(self.lib.terminal_pty_send(self.pty, value, len(value)), expected)
        output = ctypes.create_string_buffer(4097)
        self.assertEqual(self.lib.terminal_pty_read(self.pty, output, len(output)), -errno.EINVAL)
        self.send(b"printf 'LIMITS_OK\\n'\r")
        self.collect(3, b"LIMITS_OK\r\n")

    def test_repeated_open_close_has_no_descriptor_or_direct_child_leak(self):
        if os.geteuid() == 0:
            self.skipTest("Positive lifecycle tests require a nonroot account")
        before = len(list(Path("/proc/self/fd").iterdir()))
        for _ in range(3):
            handle = ctypes.c_void_p()
            self.assertEqual(self.lib.terminal_pty_open(80, 24, ctypes.byref(handle)), 0)
            child = self.lib.terminal_pty_child(handle)
            self.assertEqual(self.lib.terminal_pty_close(handle), 0)
            with self.assertRaises(ChildProcessError):
                os.waitpid(child, os.WNOHANG)
        self.assertEqual(len(list(Path("/proc/self/fd").iterdir())), before)

    def test_root_is_rejected_by_application_and_backend_in_a_real_user_namespace(self):
        prefix = []
        if os.geteuid() != 0:
            if shutil.which("unshare") is None:
                self.skipTest("Root-refusal namespace test requires unshare")
            check = subprocess.run(["unshare", "--user", "--map-root-user", "--", "true"], capture_output=True)
            if check.returncode != 0:
                self.skipTest("Kernel or host policy disables unprivileged user namespaces")
            prefix = ["unshare", "--user", "--map-root-user", "--"]
        result = subprocess.run([*prefix, self.binary], capture_output=True, timeout=4)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"refuses root", result.stderr)
        probe = ("import ctypes,os; assert os.geteuid()==0; "
                 f"l=ctypes.CDLL({str(self.library_path)!r}); h=ctypes.c_void_p(); "
                 "r=l.terminal_pty_open(60,24,ctypes.byref(h)); assert r==-1 and not h.value")
        subprocess.run([*prefix, sys.executable, "-B", "-c", probe], check=True, capture_output=True, timeout=4)

    def test_application_metadata_help_dependencies_and_no_command_or_remote_options(self):
        metadata = (ROOT / "applications/native/org.orca.terminal/application.conf").read_text()
        self.assertEqual(metadata, "id=org.orca.terminal\nname=Terminal\nexecutable=orca-terminal\n")
        dynamic = subprocess.check_output(["readelf", "-dW", self.binary], text=True, timeout=3)
        for forbidden in ("libQt", "libwayland", "libapk", "libutil"):
            self.assertNotIn(forbidden, dynamic)
        if os.geteuid() != 0:
            help_output = subprocess.check_output([self.binary, "--help"], timeout=3)
            self.assertIn(b"No sandbox", help_output)
            for arguments in (("-c", "id"), ("--listen", "1234"), ("--lab-allow-root",)):
                result = subprocess.run([self.binary, *arguments], capture_output=True, timeout=3)
                self.assertEqual(result.returncode, 2)

    def test_actual_terminal_ui_touch_keyboard_output_and_shell_exit(self):
        if os.geteuid() == 0:
            self.skipTest("The actual Terminal UI always refuses root")
        with tempfile.TemporaryDirectory(prefix="orca-terminal-ui-") as temporary:
            work = Path(temporary)
            read_fd, write_fd = os.pipe()
            server = subprocess.Popen([self.build / "surface/orca-compositor", "--socket", work / "display",
                                       "--width", "720", "--height", "1600", "--output", work / "frame.rgba",
                                       "--test-input-fd", str(read_fd), "--shell", self.build / "fixture-shell"],
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                      pass_fds=(read_fd,))
            app = None
            try:
                shell = Lines(server)
                shell.expect("ORCA compositor ready")
                shell.expect("RESULT present 0")
                server.stdin.write(b"unlock\n")
                server.stdin.flush()
                shell.expect("RESULT unlock 0")
                environment = dict(os.environ, ORCA_DISPLAY=str(work / "display"))
                app = subprocess.Popen([self.binary], env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                terminal = Lines(app)
                terminal.expect("ORCA_NATIVE_APP_READY id=org.orca.terminal")
                output = work / "frame.rgba"
                before = output.read_bytes()
                self.assertEqual(before[:4], bytes((9, 17, 27, 255)))
                # 720x1600 uses 60px keys, 4px gaps, top=1216, width=66.
                for index in (12, 33, 25, 18, 43, 6, 39):  # echo 7, Enter.
                    x, y = 12 + index % 10 * 70 + 33, 1216 + index // 10 * 64 + 30
                    for value in (1, 0):
                        os.write(write_fd, struct.pack("<IIIIiiIi", 4, 0, 0, 0, x, y, 0, value))
                    time.sleep(0.025)
                deadline = time.monotonic() + 3
                while True:
                    frame = output.read_bytes()
                    def pixel(x, y):
                        offset = (y * 720 + x) * 4
                        return frame[offset:offset + 4]
                    # Echoed command starts with the prompt. A solitary 7 at
                    # column zero on an output row proves the shell result is
                    # visible through PTY -> model -> toolkit -> compositor.
                    drawn = any(pixel(12, 64 + row * 18) == bytes((226, 239, 227, 255)) and
                                pixel(12, 66 + row * 18) == bytes((9, 17, 27, 255)) and
                                pixel(20, 66 + row * 18) == bytes((226, 239, 227, 255))
                                for row in range(63))
                    if drawn:
                        self.assertNotEqual(frame, before)
                        break
                    self.assertLess(time.monotonic(), deadline)
                    time.sleep(0.02)
                # Ctrl-D at an empty shell prompt exercises PTY EOF and reaping.
                index = 46
                for value in (1, 0):
                    os.write(write_fd, struct.pack("<IIIIiiIi", 4, 0, 0, 0, 465, 1502, 0, value))
                terminal.expect("ORCA_NATIVE_TERMINAL_EXIT code=0 signal=0")
                # Close uses a real touch control outside the Home gesture strip.
                for value in (1, 0):
                    os.write(write_fd, struct.pack("<IIIIiiIi", 4, 0, 0, 0, 605, 1502, 0, value))
                self.assertEqual(app.wait(timeout=4), 0)
            finally:
                for process in (app, server):
                    if process is not None:
                        if process.poll() is None:
                            process.terminate()
                        try:
                            process.wait(timeout=4)
                        except subprocess.TimeoutExpired:
                            process.kill()
                            process.wait(timeout=2)
                        for stream in (process.stdin, process.stdout, process.stderr):
                            if stream:
                                stream.close()
                os.close(read_fd)
                os.close(write_fd)
