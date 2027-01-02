import array
import errno
import os
from pathlib import Path
import select
import socket
import struct
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
MAGIC = 0x4F524341


class ClientProcess:
    def __init__(self, process):
        self.process = process
        self.buffer = bytearray()
        self.lines = []

    def pump(self, timeout=0):
        ready, _, _ = select.select([self.process.stdout], [], [], timeout)
        if ready:
            data = os.read(self.process.stdout.fileno(), 65536)
            self.buffer.extend(data)
            while b"\n" in self.buffer:
                line, _, remainder = self.buffer.partition(b"\n")
                self.buffer = bytearray(remainder)
                self.lines.append(line.decode())
        return bool(ready)

    def expect(self, prefix, timeout=3):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            for index, line in enumerate(self.lines):
                if line.startswith(prefix):
                    return self.lines.pop(index)
            self.pump(0.05)
        raise AssertionError(f"Missing {prefix!r}, received {self.lines!r}")

    def command(self, value):
        self.process.stdin.write((value + "\n").encode())
        self.process.stdin.flush()
        return self.expect("RESULT " + value.split()[0] + " ")

    def discard(self):
        while self.pump(0.02):
            pass
        self.lines.clear()

    def input_events(self, duration=0.15):
        deadline = time.monotonic() + duration
        while time.monotonic() < deadline:
            self.pump(0.01)
        return [line for line in self.lines if line.startswith(("EVENT 3 ", "EVENT 4 ", "EVENT 5 "))]


class NativeCompositorTests(unittest.TestCase):
    def test_evdev_requests_compile_with_musl_integer_ioctl_prototype(self):
        with tempfile.TemporaryDirectory(prefix="orca-ioctl-prototype-") as temporary:
            directory = Path(temporary)
            header = directory / "ioctl-prototype.h"
            header.write_text("#ifndef _GNU_SOURCE\n#define _GNU_SOURCE\n#endif\n#include <sys/ioctl.h>\n"
                              "int orca_test_ioctl(int descriptor, int request, ...);\n"
                              "#define ioctl orca_test_ioctl\n")
            # Compile the production input path against musl's signed request
            # prototype while retaining the host Linux evdev constants.
            result = subprocess.run(
                ["g++", "-std=c++20", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Werror",
                 "-pedantic", "-include", header,
                 "-I", ROOT / "framework/include", "-fsyntax-only",
                 ROOT / "graphics/native/compositor.cpp"],
                capture_output=True, text=True, timeout=20)
            self.assertEqual(result.returncode, 0, result.stderr)

    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="orca-native-compositor-build-")
        cls.build = Path(cls.temporary.name)
        cls.compiler = "clang" if os.environ.get("ORCA_NATIVE_SANITIZERS") == "1" else "gcc"
        cls.cxx = "clang++" if cls.compiler == "clang" else "g++"
        cls.flags = (["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
                     if cls.compiler == "clang" else [])
        subprocess.run(["make", "-C", ROOT / "graphics/native", "BUILD_DIR=" + str(cls.build),
                        "CXX=" + cls.cxx, "CXXFLAGS=" + " ".join(cls.flags or ["-O2", "-g"]),
                        "LDFLAGS=" + " ".join(cls.flags)],
                       capture_output=True, check=True, timeout=120)
        cls.client = cls.build / "fixture-client"
        subprocess.run([cls.compiler, *cls.flags, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "-I", ROOT / "framework/include", ROOT / "tests/unit/native_compositor_client.c",
                        cls.build / "liborca-surface.a", cls.build / "raster.o", "-lstdc++", "-o", cls.client],
                       capture_output=True, check=True, timeout=30)

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def setUp(self):
        self.work = tempfile.TemporaryDirectory(prefix="orca-native-compositor-")
        self.addCleanup(self.work.cleanup)
        self.directory = Path(self.work.name)
        self.socket_path = self.directory / "display"
        self.output = self.directory / "frame.rgba"
        self.processes = []
        self.read_fd, self.write_fd = os.pipe()
        self.addCleanup(self.cleanup)

    def cleanup(self):
        for process in reversed(self.processes):
            if process.poll() is None:
                process.terminate()
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=2)
            for stream in (process.stdin, process.stdout, process.stderr):
                if stream:
                    stream.close()
        for descriptor in (self.read_fd, self.write_fd):
            try:
                os.close(descriptor)
            except OSError:
                pass

    def start(self, width=8, height=6, shell=True, shell_arguments=()):
        command = [self.build / "orca-compositor", "--socket", self.socket_path,
                   "--width", str(width), "--height", str(height),
                   "--output", self.output, "--test-input-fd", str(self.read_fd)]
        if shell:
            command += ["--shell", self.client]
        for argument in shell_arguments:
            command += ["--shell-arg", argument]
        process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, pass_fds=(self.read_fd,))
        self.processes.append(process)
        self.server = ClientProcess(process)
        self.server.expect("ORCA compositor ready")
        if shell:
            ready = self.server.expect("READY ").split()
            self.shell_id = int(ready[1])
            self.assertEqual(ready[2:], ["1", str(width), str(height)])
            self.assertEqual(self.server.expect("RESULT present ", timeout=4), "RESULT present 0")
        return self.server

    def app(self):
        process = subprocess.Popen([self.client, self.socket_path], stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.processes.append(process)
        client = ClientProcess(process)
        ready = client.expect("READY ").split()
        client.id = int(ready[1])
        self.assertEqual(ready[2], "0")
        self.assertEqual(client.expect("RESULT present "), "RESULT present 0")
        return client

    def inject(self, kind, x=1, y=1, code=0, value=1):
        os.write(self.write_fd, struct.pack("<IIIIiiIi", kind, 0, 0, 0, x, y, code, value))

    def frame(self, rgba, width=8, height=6):
        expected = bytes(rgba) * (width * height)
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            if self.output.read_bytes() == expected:
                return
            time.sleep(0.01)
        self.assertEqual(self.output.read_bytes(), expected)

    def test_cross_process_frames_lock_focus_home_and_hidden_input(self):
        shell = self.start()
        app = self.app()
        self.frame((0, 0, 180, 255))
        self.assertEqual(app.command("unlock"), "RESULT unlock -1")
        self.assertEqual(shell.command(f"activate {app.id}"), "RESULT activate -13")
        shell.discard()
        app.discard()
        self.inject(5, code=30)
        self.assertTrue(shell.input_events())
        self.assertEqual(app.input_events(), [])
        self.assertEqual(shell.command("unlock"), "RESULT unlock 0")
        self.assertEqual(shell.command(f"activate {app.id}"), "RESULT activate 0")
        self.frame((180, 0, 0, 255))
        shell.discard()
        app.discard()
        self.inject(3, x=2, y=3, code=272)
        self.inject(4, x=4, y=2)
        self.inject(5, code=31)
        self.assertEqual(len(app.input_events()), 3)
        self.assertEqual(shell.input_events(), [])
        self.inject(5, code=102)
        shell.expect("EVENT 6 ")
        self.frame((0, 0, 180, 255))
        shell.discard()
        app.discard()
        self.inject(5, code=32)
        self.assertTrue(shell.input_events())
        self.assertEqual(app.input_events(), [])
        self.assertEqual(shell.command(f"activate {app.id}"), "RESULT activate 0")
        self.assertEqual(shell.command("lock"), "RESULT lock 0")
        self.frame((0, 0, 180, 255))

    def test_first_app_frame_activates_only_after_unlock_and_present_is_a_snapshot(self):
        shell = self.start()
        self.assertEqual(shell.command("unlock"), "RESULT unlock 0")
        app = self.app()
        self.frame((180, 0, 0, 255))
        self.assertEqual(app.command("invalid"), "RESULT invalid -22")
        self.frame((180, 0, 0, 255))
        self.assertEqual(app.command("fill 0 90 0 255"), "RESULT fill 0")
        self.frame((0, 90, 0, 255))
        self.assertEqual(shell.command("home"), "RESULT home 0")
        self.assertEqual(app.command("fill 1 2 3 255"), "RESULT fill 0")
        self.frame((0, 0, 180, 255))

    def test_shell_failure_hides_applications_and_disconnect_has_no_stale_frame(self):
        shell = self.start()
        shell.command("unlock")
        app = self.app()
        self.frame((180, 0, 0, 255))
        shell.process.stdin.write(b"quit\n")
        shell.process.stdin.flush()
        self.frame((0, 0, 0, 255))
        self.assertIsNone(shell.process.poll())
        self.assertEqual(app.command("unlock"), "RESULT unlock -1")
        app.discard()
        self.inject(5, code=30)
        self.assertEqual(app.input_events(), [])
        shell.process.terminate()
        shell.process.wait(timeout=2)
        self.frame((0, 0, 0, 255))
        app.expect("DISCONNECTED ")

    def test_application_disconnect_returns_to_system_ui(self):
        shell = self.start()
        shell.command("unlock")
        app = self.app()
        self.frame((180, 0, 0, 255))
        app.process.kill()
        app.process.wait(timeout=2)
        self.frame((0, 0, 180, 255))
        shell.expect(f"EVENT 7 {app.id} ")
        replacement = self.app()
        self.assertNotEqual(replacement.id, app.id)
        self.frame((180, 0, 0, 255))

    def raw(self):
        peer = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        peer.settimeout(2)
        peer.connect(str(self.socket_path))
        content, ancillary, flags, address = peer.recvmsg(48, socket.CMSG_SPACE(4))
        descriptors = array.array("i")
        for level, kind, data in ancillary:
            if level == socket.SOL_SOCKET and kind == socket.SCM_RIGHTS:
                descriptors.frombytes(data)
        return peer, content, descriptors

    def test_descriptor_seals_malformed_packets_and_client_limit(self):
        self.start(shell=False)
        peer, content, descriptors = self.raw()
        self.assertEqual(len(content), 48)
        self.assertEqual(len(descriptors), 1)
        descriptor = descriptors[0]
        self.assertEqual(os.fstat(descriptor).st_size, 8 * 6 * 4)
        with self.assertRaises(OSError) as failure:
            os.ftruncate(descriptor, 0)
        self.assertEqual(failure.exception.errno, errno.EPERM)
        os.close(descriptor)
        peer.send(b"bad")
        self.assertEqual(peer.recv(48), b"")
        peer.close()
        peers = []
        try:
            for _ in range(8):
                peer, content, descriptors = self.raw()
                self.assertEqual(len(content), 48)
                for descriptor in descriptors:
                    os.close(descriptor)
                peers.append(peer)
            extra, content, descriptors = self.raw()
            self.assertEqual(content, b"")
            self.assertEqual(list(descriptors), [])
            extra.close()
        finally:
            for peer in peers:
                peer.close()

    def test_existing_files_and_public_directories_are_rejected(self):
        self.socket_path.write_text("keep")
        command = [self.build / "orca-compositor", "--socket", self.socket_path,
                   "--width", "8", "--height", "6"]
        result = subprocess.run(command, capture_output=True, timeout=3)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.socket_path.read_text(), "keep")
        self.socket_path.unlink()
        self.directory.chmod(0o755)
        result = subprocess.run(command, capture_output=True, timeout=3)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.socket_path.exists())

    def test_canvas_limits_and_shell_arguments(self):
        for width, height in ((0, 6), (8, 0), (4097, 1), (4096, 4096)):
            result = subprocess.run([self.build / "orca-compositor", "--socket", self.socket_path,
                                     "--width", str(width), "--height", str(height)],
                                    capture_output=True, timeout=3)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(self.socket_path.exists())
        shell = self.start(shell_arguments=("argument with spaces", "second"))
        self.assertEqual(shell.expect("ARG argument"), "ARG argument with spaces")
        self.assertEqual(shell.expect("ARG second"), "ARG second")

    def test_client_rejects_missing_unsealed_and_wrong_sized_descriptor(self):
        for mutation in ("missing", "unsealed", "oversized", "short"):
            with self.subTest(mutation=mutation):
                peer, endpoint = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
                self.addCleanup(peer.close)
                self.addCleanup(endpoint.close)
                environment = dict(os.environ, ORCA_SURFACE_FD=str(endpoint.fileno()))
                process = subprocess.Popen([self.client], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                           stderr=subprocess.PIPE, pass_fds=(endpoint.fileno(),), env=environment)
                self.processes.append(process)
                descriptor = os.memfd_create("orca-invalid-fixture", os.MFD_ALLOW_SEALING)
                try:
                    os.ftruncate(descriptor, 188 if mutation == "short" else 192)
                    if mutation != "unsealed":
                        import fcntl
                        fcntl.fcntl(descriptor, fcntl.F_ADD_SEALS,
                                    fcntl.F_SEAL_SEAL | fcntl.F_SEAL_GROW | fcntl.F_SEAL_SHRINK)
                    packet = struct.pack("<12I", MAGIC, 1, 1, 0, 1,
                                         4097 if mutation == "oversized" else 8, 6, 32, 192, 0, 1, 0)
                    ancillary = [] if mutation == "missing" else [
                        (socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", [descriptor]))]
                    peer.sendmsg([packet], ancillary)
                    stdout, stderr = process.communicate(timeout=3)
                    self.assertEqual(process.returncode, 2, stderr.decode())
                    self.assertEqual(stdout, b"CONNECT -71\n")
                finally:
                    os.close(descriptor)

    def test_bottom_navigation_returns_to_shell_without_app_pointer_input(self):
        shell = self.start(width=40, height=100)
        shell.command("unlock")
        app = self.app()
        shell.discard()
        app.discard()
        self.inject(4, x=20, y=99, value=1)
        self.inject(4, x=20, y=80, value=2)
        self.inject(4, x=20, y=80, value=0)
        shell.expect("EVENT 6 ")
        self.frame((0, 0, 180, 255), 40, 100)
        self.assertEqual(app.input_events(), [])

    def test_virtio_absolute_touch_mt_and_relative_input_translation(self):
        executable = self.directory / "input-fixture"
        subprocess.run([self.cxx, *self.flags, "-std=c++20", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Werror",
                        "-pedantic", "-I", ROOT / "framework/include",
                        ROOT / "tests/unit/native_compositor_input.cpp", self.build / "transport.o",
                        self.build / "output.o", self.build / "raster.o", "-o", executable],
                       capture_output=True, check=True, timeout=30)
        result = subprocess.run([executable], capture_output=True, check=True, text=True, timeout=5)
        self.assertEqual(result.stdout, "ORCA evdev translation passed\n")

    def test_evdev_discovery_checks_capabilities_before_reading_absolute_ranges(self):
        executable = self.directory / "input-open-fixture"
        result = subprocess.run(
            [self.cxx, *self.flags, "-std=c++20", "-fno-exceptions", "-fno-rtti",
             "-Wall", "-Wextra", "-Werror", "-pedantic", "-I", ROOT / "framework/include",
             ROOT / "tests/unit/native_compositor_input_open.cpp", self.build / "transport.o",
             self.build / "output.o", self.build / "raster.o",
             "-Wl,--wrap=open,--wrap=fstat,--wrap=ioctl", "-o", executable],
            capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)
        result = subprocess.run([executable], capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "ORCA evdev capability discovery passed\n")

    def test_framebuffer_layout_and_pixel_conversion_preserve_padding(self):
        executable = self.directory / "output-fixture"
        subprocess.run([self.compiler, *self.flags, "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-pedantic", ROOT / "tests/unit/native_compositor_output.c",
                        self.build / "output.o", "-lstdc++", "-o", executable],
                       capture_output=True, check=True, timeout=20)
        result = subprocess.run([executable], capture_output=True, check=True, text=True, timeout=5)
        self.assertEqual(result.stdout, "ORCA framebuffer layout passed\n")

    def test_framebuffer_console_mode_is_scoped_validated_and_restored(self):
        executable = self.directory / "console-fixture"
        subprocess.run([self.compiler, *self.flags, "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-pedantic", ROOT / "tests/unit/native_compositor_console.c",
                        self.build / "output.o", "-lstdc++", "-Wl,--wrap=open,--wrap=fstat,--wrap=ioctl,--wrap=close",
                        "-o", executable], capture_output=True, check=True, timeout=20)
        result = subprocess.run([executable], capture_output=True, check=True, text=True, timeout=5)
        self.assertEqual(result.stdout, "ORCA virtual console ownership passed\n")

    def test_console_option_is_rejected_for_headless_output(self):
        result = subprocess.run([self.build / "orca-compositor", "--socket", self.socket_path,
                                 "--width", "8", "--height", "6", "--output", self.output,
                                 "--tty", "/dev/tty0"], capture_output=True, timeout=5)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.output.exists())
        self.assertFalse(self.socket_path.exists())

    def test_client_timeout_and_pending_event_overflow_disconnect(self):
        import fcntl
        for mutation, expected in (("timeout", -errno.ETIMEDOUT), ("overflow", -errno.EOVERFLOW)):
            with self.subTest(mutation=mutation):
                peer, endpoint = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
                self.addCleanup(peer.close)
                self.addCleanup(endpoint.close)
                peer.settimeout(3)
                process = subprocess.Popen([self.client], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                           stderr=subprocess.PIPE, pass_fds=(endpoint.fileno(),),
                                           env=dict(os.environ, ORCA_SURFACE_FD=str(endpoint.fileno())))
                self.processes.append(process)
                descriptor = os.memfd_create("orca-client-deadline-fixture", os.MFD_ALLOW_SEALING)
                try:
                    os.ftruncate(descriptor, 192)
                    fcntl.fcntl(descriptor, fcntl.F_ADD_SEALS,
                                fcntl.F_SEAL_SEAL | fcntl.F_SEAL_GROW | fcntl.F_SEAL_SHRINK)
                    peer.sendmsg([struct.pack("<12I", MAGIC, 1, 1, 0, 1, 8, 6, 32, 192, 0, 1, 0)],
                                 [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", [descriptor]))])
                    request = peer.recv(48)
                    self.assertEqual(struct.unpack("<12I", request)[2], 10)
                    if mutation == "overflow":
                        for serial in range(64):
                            peer.send(struct.pack("<12I", MAGIC, 1, 3, 0, 5, serial + 1, 1, 0, 0, 0, 30, 1))
                    client = ClientProcess(process)
                    self.assertEqual(client.expect("RESULT present ", timeout=4),
                                     f"RESULT present {expected}")
                    self.assertEqual(client.expect("DISCONNECTED "), "DISCONNECTED -107")
                    process.wait(timeout=2)
                    self.assertEqual(process.returncode, 0)
                finally:
                    os.close(descriptor)

    def test_malformed_oversized_fd_and_replayed_messages_disconnect_only_sender(self):
        self.start(shell=False)
        for mutation in ("oversized", "descriptor", "replay", "reserved"):
            peer, content, descriptors = self.raw()
            for descriptor in descriptors:
                os.close(descriptor)
            command = struct.pack("<12I", MAGIC, 1, 10, 1, *([0] * 8))
            if mutation == "oversized":
                peer.send(command + b"too long")
            elif mutation == "descriptor":
                peer.sendmsg([command], [(socket.SOL_SOCKET, socket.SCM_RIGHTS,
                                         array.array("i", [self.read_fd, self.write_fd]))])
            elif mutation == "replay":
                peer.send(command)
                self.assertEqual(struct.unpack("<12I", peer.recv(48))[2], 2)
                peer.send(command)
            else:
                peer.send(struct.pack("<12I", MAGIC, 1, 10, 1, 0, 1, *([0] * 6)))
            with self.subTest(mutation=mutation):
                self.assertEqual(peer.recv(48), b"")
                self.assertIsNone(self.server.process.poll())
            peer.close()

    def test_public_header_is_usable_from_cpp(self):
        source = self.directory / "consumer.cpp"
        source.write_text('#include <orca/surface.h>\nint main() { orca_surface_close(nullptr); return orca_surface_id(nullptr); }\n')
        subprocess.run([self.cxx, *self.flags, "-std=c++20", "-fno-exceptions", "-fno-rtti",
                        "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "-I", ROOT / "framework/include", source, self.build / "liborca-surface.a",
                        self.build / "raster.o", "-o", self.directory / "consumer"],
                       capture_output=True, check=True, timeout=20)
        subprocess.run([self.directory / "consumer"], check=True, timeout=3)
