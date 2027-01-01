import ctypes
import errno
import fcntl
import os
import resource
from pathlib import Path
import select
import shutil
import signal
import socket
import subprocess
import tempfile
import time
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]


class Metadata(ctypes.Structure):
    _fields_ = [("api_version", ctypes.c_uint32), ("id", ctypes.c_char * 64),
                ("name", ctypes.c_char * 64), ("executable", ctypes.c_char * 64)]


class Options(ctypes.Structure):
    _fields_ = [("api_version", ctypes.c_uint32), ("flags", ctypes.c_uint32),
                ("argument_count", ctypes.c_size_t), ("arguments", ctypes.POINTER(ctypes.c_char_p)),
                ("environment_count", ctypes.c_size_t), ("environment", ctypes.POINTER(ctypes.c_char_p)),
                ("stdin_fd", ctypes.c_int), ("stdout_fd", ctypes.c_int),
                ("stderr_fd", ctypes.c_int), ("ipc_fd", ctypes.c_int)]


class Result(ctypes.Structure):
    _fields_ = [("api_version", ctypes.c_uint32), ("state", ctypes.c_uint32),
                ("exit_code", ctypes.c_int32), ("term_signal", ctypes.c_int32)]


class NativeRuntimeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory(prefix="orca-native-runtime-")
        cls.output = Path(cls.build.name)
        try:
            subprocess.run(["make", "-C", ROOT / "runtime", "BUILD_DIR=" + str(cls.output / "build"),
                            cls.output / "build/liborca-runtime.so"],
                           check=True, capture_output=True, timeout=120)
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as failure:
            output = (failure.stdout or b"") + (failure.stderr or b"")
            raise RuntimeError(type(failure).__name__ + "\n"
                               + output[-16384:].decode("utf-8", errors="replace")) from failure
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        ROOT / "tests/unit/native_runtime_app.c", "-o", cls.output / "fixture"],
                       check=True, capture_output=True, timeout=30)
        cls.library = ctypes.CDLL(str(cls.output / "build/liborca-runtime.so"))
        cls.library.orca_application_read_metadata.argtypes = [ctypes.c_int, ctypes.POINTER(Metadata)]
        cls.library.orca_application_launch.argtypes = [ctypes.c_int, ctypes.POINTER(Options),
                                                        ctypes.POINTER(ctypes.c_void_p)]
        for name in ("poll", "wait", "signal", "terminate", "destroy"):
            function = getattr(cls.library, "orca_application_" + name)
            function.restype = ctypes.c_int
        cls.library.orca_application_poll.argtypes = [ctypes.c_void_p, ctypes.POINTER(Result)]
        cls.library.orca_application_wait.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.POINTER(Result)]
        cls.library.orca_application_signal.argtypes = [ctypes.c_void_p, ctypes.c_int]
        cls.library.orca_application_terminate.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.POINTER(Result)]
        cls.library.orca_application_destroy.argtypes = [ctypes.c_void_p]

    @classmethod
    def tearDownClass(cls):
        cls.build.cleanup()

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="orca-app-bundle-")
        self.addCleanup(self.temporary.cleanup)
        self.bundle = Path(self.temporary.name)
        self.manifest = self.bundle / "application.conf"
        self.manifest.write_text("id=org.orca.fixture\nname=Runtime Fixture\nexecutable=app\n")
        self.binary = self.bundle / "app"
        shutil.copyfile(self.output / "fixture", self.binary)
        self.binary.chmod(0o755)
        self.directory = os.open(self.bundle, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
        self.addCleanup(os.close, self.directory)

    def options(self, arguments=(), environment=(), **descriptors):
        argument_vector = (ctypes.c_char_p * len(arguments))(*(item.encode() for item in arguments))
        environment_vector = (ctypes.c_char_p * len(environment))(*(item.encode() for item in environment))
        options = Options(1, 1 if os.geteuid() == 0 else 0, len(arguments), argument_vector,
                          len(environment), environment_vector, -1, -1, -1, -1)
        options._keepalive = (argument_vector, environment_vector)
        for name, value in descriptors.items():
            setattr(options, name, value)
        return options

    def launch(self, options=None, expected=0):
        process = ctypes.c_void_p()
        result = self.library.orca_application_launch(self.directory, ctypes.byref(options) if options else None,
                                                       ctypes.byref(process))
        self.assertEqual(result, expected)
        if result == 0:
            self.assertTrue(process.value)
            self.addCleanup(self.dispose, process)
        else:
            self.assertFalse(process.value)
        return process

    def dispose(self, process):
        if process.value:
            result = Result()
            self.library.orca_application_terminate(process, 50, ctypes.byref(result))
            self.library.orca_application_destroy(process)
            process.value = None

    def wait(self, process):
        result = Result()
        self.assertEqual(self.library.orca_application_wait(process, 3000, ctypes.byref(result)), 0)
        self.assertEqual(result.api_version, 1)
        return result

    def report(self, arguments=(), environment=(), **descriptors):
        with tempfile.TemporaryFile() as output:
            options = self.options(arguments, environment, stdout_fd=output.fileno(), **descriptors)
            process = self.launch(options)
            result = self.wait(process)
            output.seek(0)
            return result, output.read().decode()

    def waiting_process(self, mode="wait"):
        reader, writer = os.pipe()
        self.addCleanup(os.close, reader)
        process = self.launch(self.options((mode,), stdout_fd=writer))
        os.close(writer)
        self.assertTrue(select.select([reader], [], [], 3)[0])
        text = b""
        deadline = time.monotonic() + 3
        while b"ready=1\n" not in text:
            self.assertLess(time.monotonic(), deadline)
            self.assertTrue(select.select([reader], [], [], max(0, deadline - time.monotonic()))[0])
            chunk = os.read(reader, 256)
            self.assertTrue(chunk, "application exited before readiness")
            text += chunk
        return process, int(text.splitlines()[0].split(b"=", 1)[1])

    def test_metadata_requires_exact_bounded_fields(self):
        metadata = Metadata()
        self.assertEqual(self.library.orca_application_read_metadata(self.directory, ctypes.byref(metadata)), 0)
        self.assertEqual((metadata.api_version, metadata.id, metadata.name, metadata.executable),
                         (1, b"org.orca.fixture", b"Runtime Fixture", b"app"))
        cases = (b"", b"id=org.orca.fixture\nname=Fixture\n", b"x" * 1025,
                 b"id=org.orca.fixture\nname=Fixture\nexecutable=app\nflags=1\n",
                 b"id=org.orca.fixture\nname=Fixture\nexecutable=app\nname=Duplicate\n",
                 b"id=org.orca.fixture\nname=Fixture\x00hidden\nexecutable=app\n",
                 b"id=org..fixture\nname=Fixture\nexecutable=app\n",
                 b"id=org.orca.fixture\nname=Fixture\nexecutable=../app\n",
                 b"id=org.orca.fixture\nname=Fixture\nexecutable=app;touch\n")
        for value in cases:
            with self.subTest(metadata=value):
                self.manifest.write_bytes(value)
                ctypes.memset(ctypes.byref(metadata), 0xA5, ctypes.sizeof(metadata))
                before = bytes(metadata)
                self.assertEqual(self.library.orca_application_read_metadata(self.directory, ctypes.byref(metadata)),
                                 -errno.EINVAL)
                self.assertEqual(bytes(metadata), before)

    def test_metadata_rejects_symlinks_fifo_and_writable_bundle(self):
        outside = self.bundle / "outside"
        self.manifest.rename(outside)
        self.manifest.symlink_to(outside)
        self.assertEqual(self.library.orca_application_read_metadata(self.directory, ctypes.byref(Metadata())),
                         -errno.ELOOP)
        self.manifest.unlink()
        os.mkfifo(self.manifest)
        self.assertEqual(self.library.orca_application_read_metadata(self.directory, ctypes.byref(Metadata())),
                         -errno.EINVAL)
        self.manifest.unlink()
        outside.rename(self.manifest)
        self.bundle.chmod(0o777)
        self.assertEqual(self.library.orca_application_read_metadata(self.directory, ctypes.byref(Metadata())),
                         -errno.EACCES)

    def test_metadata_preserves_line_and_ascii_boundaries(self):
        metadata = Metadata()
        for suffix in (b"", b"\n"):
            self.manifest.write_bytes(b"name=" + b"n" * 63 + b"\nid=org.orca.fixture\nexecutable=app" + suffix)
            self.assertEqual(self.library.orca_application_read_metadata(self.directory, ctypes.byref(metadata)), 0)
            self.assertEqual(metadata.name, b"n" * 63)
        invalid = (b"name=" + b"n" * 64 + b"\nid=org.orca.fixture\nexecutable=app\n",
                   b"id=org.orca.fixture\nname=Fixture\nexecutable=app\n\n",
                   b"id=org.orca.fixture\nname=Fixture\r\nexecutable=app\n",
                   b"id=org.orca.fixture\nname=\x7f\nexecutable=app\n",
                   b"id=org.orca.fixture\nname=\x80\nexecutable=app\n")
        for value in invalid:
            with self.subTest(metadata=value):
                self.manifest.write_bytes(value)
                before = bytes(metadata)
                self.assertEqual(self.library.orca_application_read_metadata(self.directory, ctypes.byref(metadata)),
                                 -errno.EINVAL)
                self.assertEqual(bytes(metadata), before)

    def test_launch_uses_literal_arguments_bundle_cwd_and_new_session(self):
        payload = "$(touch should-not-exist);* 'a b'"
        result, report = self.report(("report", payload, "", "--literal=value"))
        self.assertEqual((result.state, result.exit_code), (1, 0))
        self.assertIn("argv.0=app\n", report)
        self.assertIn("argv.2=" + payload + "\nargv.3=\nargv.4=--literal=value\n", report)
        self.assertIn("cwd=" + str(self.bundle) + "\n", report)
        values = dict(line.split("=", 1) for line in report.splitlines() if "=" in line)
        self.assertEqual(values["pid"], values["sid"])
        self.assertEqual(values["ppid"], str(os.getpid()))
        self.assertFalse((self.bundle / "should-not-exist").exists())

    def test_environment_is_explicit_allowlist_and_shell_authority_is_removed(self):
        parent = {"LD_PRELOAD": "/invalid.so", "ORCA_SURFACE_FD": "88", "HOME": "/secret", "TOKEN": "secret"}
        with patch.dict(os.environ, parent):
            result, report = self.report(environment=("LANG=C.UTF-8", "LC_ALL=C", "ORCA_DISPLAY=/tmp/orca.sock",
                                                      "TERM=linux", "TZ=UTC"))
        self.assertEqual(result.exit_code, 0)
        environment = {line[4:] for line in report.splitlines() if line.startswith("env.")}
        self.assertEqual(environment, {"PATH=/usr/bin:/bin", "LANG=C.UTF-8", "LC_ALL=C", "TERM=linux",
                                       "TZ=UTC", "ORCA_DISPLAY=/tmp/orca.sock", "ORCA_APPLICATION_ID=org.orca.fixture"})
        for invalid in (("LD_PRELOAD=x",), ("ORCA_SURFACE_FD=4",), ("PATH=/tmp",),
                        ("LANG=C", "LANG=POSIX"), ("TZ=UTC\nPATH=/tmp",)):
            with self.subTest(environment=invalid):
                self.launch(self.options(environment=invalid), -errno.EINVAL)

    def test_no_new_privileges_umask_and_resource_limits(self):
        result, report = self.report()
        self.assertEqual(result.exit_code, 0)
        values = dict(line.split("=", 1) for line in report.splitlines() if "=" in line)
        self.assertEqual(values["no_new_privs"], "1")
        self.assertEqual(values["umask"], "077")
        for name, maximum in (("as", 256 * 1024 * 1024), ("cpu", 30), ("fsize", 16 * 1024 * 1024),
                              ("nofile", 32), ("core", 0)):
            self.assertLessEqual(int(values["limit." + name]), maximum)
        inherited = resource.getrlimit(resource.RLIMIT_NPROC)[0]
        self.assertEqual(int(values["limit.nproc"]),
                         (1 << 64) - 1 if inherited == resource.RLIM_INFINITY else inherited)

    def test_inherited_descriptors_are_closed(self):
        with tempfile.TemporaryFile() as inherited:
            high = fcntl.fcntl(inherited.fileno(), fcntl.F_DUPFD, 200)
            self.addCleanup(os.close, high)
            os.set_inheritable(high, True)
            result, report = self.report()
        self.assertEqual(result.exit_code, 0)
        self.assertEqual([line for line in report.splitlines() if line.startswith("fd=")], ["fd=0", "fd=1", "fd=2"])

    def test_stdio_sources_are_duplicated_and_remain_caller_owned(self):
        with tempfile.TemporaryFile() as input_file, tempfile.TemporaryFile() as output, tempfile.TemporaryFile() as errors:
            input_file.write(b"hello runtime\n")
            input_file.seek(0)
            process = self.launch(self.options(("stdin",), stdin_fd=input_file.fileno(),
                                               stdout_fd=output.fileno(), stderr_fd=errors.fileno()))
            self.assertEqual(self.wait(process).exit_code, 0)
            output.seek(0)
            errors.seek(0)
            self.assertIn(b"input=hello runtime\n", output.read())
            self.assertEqual(errors.read(), b"stderr=separate\n")
            os.fstat(input_file.fileno())
            os.fstat(output.fileno())
            os.fstat(errors.fileno())

    def test_optional_ipc_socket_is_mapped_only_to_descriptor_three(self):
        parent, child = socket.socketpair()
        self.addCleanup(parent.close)
        self.addCleanup(child.close)
        parent.settimeout(3)
        with tempfile.TemporaryFile() as output:
            process = self.launch(self.options(("ipc",), stdout_fd=output.fileno(), ipc_fd=child.fileno()))
            os.fstat(child.fileno())
            child.close()
            self.assertEqual(parent.recv(32), b"from-app")
            parent.sendall(b"from-launcher")
            self.assertEqual(self.wait(process).exit_code, 0)
            output.seek(0)
            report = output.read().decode()
        self.assertIn("reply=from-launcher\n", report)
        self.assertIn("env.ORCA_UI_FD=3\n", report)
        self.assertEqual([line for line in report.splitlines() if line.startswith("fd=")],
                         ["fd=0", "fd=1", "fd=2", "fd=3"])
        with tempfile.TemporaryFile() as file, socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as unconnected:
            self.launch(self.options(ipc_fd=file.fileno()), -errno.ENOTSOCK)
            self.launch(self.options(ipc_fd=unconnected.fileno()), -errno.ENOTCONN)

    def test_lifecycle_tracks_exit_and_reaps_exact_child(self):
        result, report = self.report()
        pid = int(next(line[4:] for line in report.splitlines() if line.startswith("pid=")))
        self.assertEqual((result.state, result.exit_code, result.term_signal), (1, 0, 0))
        with self.assertRaises(ChildProcessError):
            os.waitpid(pid, os.WNOHANG)
        process = self.launch(self.options(("exit", "23")))
        self.assertEqual(self.wait(process).exit_code, 23)
        cached = Result()
        self.assertEqual(self.library.orca_application_poll(process, ctypes.byref(cached)), 0)
        self.assertEqual(cached.exit_code, 23)
        self.assertEqual(self.library.orca_application_signal(process, signal.SIGTERM), -errno.ESRCH)

    def test_wait_timeout_busy_handle_and_signal_termination(self):
        process, pid = self.waiting_process()
        result = Result()
        self.assertEqual(self.library.orca_application_poll(process, ctypes.byref(result)), 0)
        self.assertEqual(result.state, 0)
        self.assertEqual(self.library.orca_application_destroy(process), -errno.EBUSY)
        self.assertEqual(self.library.orca_application_wait(process, 0, ctypes.byref(result)), -errno.ETIMEDOUT)
        self.assertEqual(self.library.orca_application_wait(process, 5001, ctypes.byref(result)), -errno.EINVAL)
        self.assertEqual(self.library.orca_application_signal(process, 0), -errno.EINVAL)
        self.assertEqual(self.library.orca_application_signal(process, signal.SIGTERM), 0)
        result = self.wait(process)
        self.assertEqual((result.state, result.term_signal), (2, signal.SIGTERM))
        with self.assertRaises(ChildProcessError):
            os.waitpid(pid, os.WNOHANG)

    def test_terminate_escalates_to_kill_and_reaps(self):
        process, pid = self.waiting_process("ignore-term")
        result = Result()
        self.assertEqual(self.library.orca_application_terminate(process, 30, ctypes.byref(result)), 0)
        self.assertEqual((result.state, result.term_signal), (2, signal.SIGKILL))
        with self.assertRaises(ChildProcessError):
            os.waitpid(pid, os.WNOHANG)

    def test_inherited_signal_mask_and_dispositions_are_reset(self):
        previous = signal.signal(signal.SIGTERM, signal.SIG_IGN)
        blocked = signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGTERM})
        try:
            process, _ = self.waiting_process()
        finally:
            signal.pthread_sigmask(signal.SIG_SETMASK, blocked)
            signal.signal(signal.SIGTERM, previous)
        self.assertEqual(self.library.orca_application_signal(process, signal.SIGTERM), 0)
        self.assertEqual(self.wait(process).term_signal, signal.SIGTERM)

    def test_failed_exec_is_reported_and_child_is_reaped(self):
        self.binary.write_bytes(b"\x7fELF" + b"\x00" * 64)
        before = len(os.listdir("/proc/self/fd"))
        for _ in range(12):
            self.launch(self.options(), -errno.ENOEXEC)
        self.assertEqual(len(os.listdir("/proc/self/fd")), before)
        with self.assertRaises(ChildProcessError):
            os.waitpid(-1, os.WNOHANG)

    def test_bad_executables_descriptors_and_bounds_are_rejected(self):
        self.binary.unlink()
        self.binary.symlink_to(self.output / "fixture")
        self.launch(self.options(), -errno.ELOOP)
        self.binary.unlink()
        self.binary.write_bytes(b"#!/bin/sh\nexit 0\n")
        self.binary.chmod(0o755)
        self.launch(self.options(), -errno.ENOEXEC)
        shutil.copyfile(self.output / "fixture", self.binary)
        self.binary.chmod(0o4755)
        self.launch(self.options(), -errno.EACCES)
        self.binary.chmod(0o755)
        self.launch(self.options(stdout_fd=-2), -errno.EINVAL)
        self.launch(self.options(stdout_fd=999999), -errno.EBADF)
        self.launch(self.options(arguments=("x" * 256,)), -errno.E2BIG)
        self.launch(self.options(arguments=("x",) * 17), -errno.E2BIG)
        self.launch(self.options(environment=("LANG=" + "x" * 256,)), -errno.E2BIG)

    def test_argument_and_environment_vectors_reject_null_entries(self):
        arguments = self.options(arguments=("argument",))
        arguments.arguments = None
        self.launch(arguments, -errno.EINVAL)
        arguments = self.options(arguments=("argument",))
        arguments.arguments[0] = None
        self.launch(arguments, -errno.EINVAL)
        environment = self.options(environment=("LANG=C",))
        environment.environment = None
        self.launch(environment, -errno.EINVAL)
        environment = self.options(environment=("LANG=C",))
        environment.environment[0] = None
        self.launch(environment, -errno.EINVAL)

    def test_failed_setup_closes_pinned_descriptors(self):
        before = len(os.listdir("/proc/self/fd"))
        for _ in range(12):
            self.launch(self.options(stdout_fd=999999), -errno.EBADF)
        self.assertEqual(len(os.listdir("/proc/self/fd")), before)

    def test_invalid_api_and_automatic_reaping_are_rejected(self):
        self.launch(self.options(api_version=2), -errno.EINVAL)
        self.launch(self.options(flags=2), -errno.EINVAL)
        previous = signal.signal(signal.SIGCHLD, signal.SIG_IGN)
        try:
            self.launch(self.options(), -errno.EINVAL)
        finally:
            signal.signal(signal.SIGCHLD, previous)
        self.assertEqual(self.library.orca_application_poll(None, ctypes.byref(Result())), -errno.EINVAL)
        self.assertEqual(self.library.orca_application_destroy(None), -errno.EINVAL)
        if os.geteuid() == 0:
            self.launch(self.options(flags=0), -errno.EPERM)

    def test_public_header_and_library_work_from_cpp_without_qt(self):
        source = self.output / "consumer.cpp"
        source.write_text('#include <orca/application.h>\n#include <cerrno>\n'
                          'int main() { orca_application_result r{}; '
                          'return orca_application_poll(nullptr, &r) == -EINVAL ? 0 : 1; }\n')
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Werror", "-I", ROOT / "framework/include",
                        source, self.output / "build/liborca-runtime.a", "-ldl", "-lpthread", "-lm",
                        "-o", self.output / "consumer"],
                       check=True, capture_output=True, timeout=30)
        subprocess.run([self.output / "consumer"], check=True, timeout=5)
        dependencies = subprocess.check_output(["readelf", "-dW", self.output / "consumer"], text=True)
        self.assertNotIn("libQt", dependencies)
        self.assertNotIn("libapk", dependencies)
