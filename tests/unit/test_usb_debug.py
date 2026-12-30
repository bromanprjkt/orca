"""Exercise the real diagnostic service and host protocol with local fixtures."""

import json
import os
from pathlib import Path
import select
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/validation"))
import topaz_usb_debug as debug


class UsbDebugTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = shutil.which("cc")
        if compiler is None:
            raise unittest.SkipTest("a native C compiler is required")
        cls.work = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.work.cleanup)
        cls.binary = Path(cls.work.name) / "orca-usb-debug"
        subprocess.run([compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wpedantic", "-O2",
                        "-D_FORTIFY_SOURCE=2", "-fstack-protector-strong",
                        ROOT / "system/debug/usb-debug.c", "-o", cls.binary], check=True, timeout=30)

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.state = Path(directory.name)
        for command in ("status", "snapshot", "kernel", "frames", "input"):
            (self.state / command).write_text("fixture " + command + "\n")

    def stop(self, process):
        if process.poll() is None:
            process.terminate()
        try:
            process.wait(timeout=4)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=4)
        for stream in (process.stdin, process.stdout, process.stderr):
            if stream:
                stream.close()

    def server(self):
        process = subprocess.Popen([self.binary, "--stdio", "--state", self.state],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, bufsize=0)
        self.addCleanup(self.stop, process)
        return process

    def read(self, process):
        deadline = time.monotonic() + 4

        def byte():
            remaining = deadline - time.monotonic()
            self.assertGreater(remaining, 0, "debug response deadline exceeded")
            self.assertTrue(select.select([process.stdout], [], [], remaining)[0], "no debug response")
            data = os.read(process.stdout.fileno(), 1)
            self.assertTrue(data, "debug service closed its output")
            return data

        header = bytearray()
        while not header.endswith(b"\n"):
            self.assertLess(len(header), 96)
            header.extend(byte())
        version, sequence, status, length = bytes(header).split()
        self.assertEqual(version, debug.PROTOCOL)
        size = int(length)
        self.assertLessEqual(size, debug.LIMIT)
        body = bytearray()
        while len(body) < size:
            remaining = deadline - time.monotonic()
            self.assertGreater(remaining, 0, "debug response deadline exceeded")
            self.assertTrue(select.select([process.stdout], [], [], remaining)[0])
            chunk = os.read(process.stdout.fileno(), min(4096, size - len(body)))
            self.assertTrue(chunk, "debug service closed its payload")
            body.extend(chunk)
        return int(sequence), status.decode(), bytes(body)

    def send(self, process, command, sequence=1):
        process.stdin.write(f"ORCA_DEBUG/1 {sequence} {command}\n".encode())
        return self.read(process)

    def test_handshake_and_every_diagnostic(self):
        process = self.server()
        sequence, status, body = self.send(process, "HELLO")
        self.assertEqual((sequence, status), (1, "OK"))
        hello = json.loads(body)
        self.assertEqual(hello["project"], "ORCA")
        self.assertTrue(hello["read_only"])
        self.assertEqual(set(hello["commands"]), set(debug.COMMANDS.values()))
        for number, command in enumerate(("STATUS", "SNAPSHOT", "KERNEL", "FRAMES", "INPUT"), 2):
            sequence, status, body = self.send(process, command, number)
            self.assertEqual((sequence, status), (number, "OK"))
            self.assertIn(b"fixture", body)

    def test_requires_hello_and_rejects_commands_and_arguments(self):
        process = self.server()
        self.assertEqual(self.send(process, "STATUS")[1:], ("ERROR", b"HELLO required\n"))
        self.send(process, "HELLO")
        for command in ("SHELL", "REBOOT", "FLASH", "READ /etc/shadow", "STATUS;reboot", "STATUS extra"):
            self.assertEqual(self.send(process, command)[1], "ERROR")
        self.assertEqual(self.send(process, "STATUS")[1], "OK")

    def test_fragmented_oversized_binary_and_wrong_version_requests(self):
        process = self.server()
        process.stdin.write(b"ORCA_DE")
        process.stdin.write(b"BUG/1 3 HE")
        process.stdin.write(b"LLO\n")
        self.assertEqual(self.read(process)[:2], (3, "OK"))
        for payload in (b"x" * 4096 + b"\n", b"ORCA_DEBUG/2 1 HELLO\n",
                        b"ORCA_DEBUG/1 0 HELLO\n", b"ORCA_DEBUG/1 -1 HELLO\n",
                        b"ORCA_DEBUG/1 2147483648 HELLO\n", b"ORCA_DEBUG/1 1 HE\0LLO\n"):
            process.stdin.write(payload)
            self.assertEqual(self.read(process)[1], "ERROR")
        self.assertEqual(self.send(process, "STATUS")[1], "OK")

    def test_sensitive_and_oversized_lines_are_not_transmitted(self):
        (self.state / "kernel").write_text("serialnumber=private\nimei=private\n"
                                         "MAC 01:23:45:67:89:ab\ntoken=private\n"
                                         + "x" * 4096 + "serial=hidden\n"
                                         + "ORCA Topaz USB probe error -517\n")
        process = self.server()
        self.send(process, "HELLO")
        sequence, status, body = self.send(process, "KERNEL")
        self.assertEqual(status, "OK")
        self.assertEqual(body, b"ORCA Topaz USB probe error -517\n")

    def test_filesystem_paths_and_special_files_are_rejected(self):
        process = self.server()
        self.send(process, "HELLO")
        status = self.state / "status"
        status.unlink()
        status.symlink_to("/etc/passwd")
        self.assertEqual(self.send(process, "STATUS")[1], "UNAVAILABLE")
        status.unlink()
        os.mkfifo(status)
        self.assertEqual(self.send(process, "STATUS")[1], "UNAVAILABLE")
        status.unlink()
        status.write_bytes(b"x" * (512 * 1024 + 1))
        self.assertEqual(self.send(process, "STATUS")[1], "UNAVAILABLE")

    def test_response_size_is_bounded_and_disconnect_exits(self):
        (self.state / "snapshot").write_bytes(b"valid diagnostic line\n" * 10000)
        process = self.server()
        self.send(process, "HELLO")
        sequence, status, body = self.send(process, "SNAPSHOT")
        self.assertEqual(status, "OK")
        self.assertLessEqual(len(body), debug.LIMIT)
        process.stdin.close()
        self.assertEqual(process.wait(timeout=4), 0)

    def test_real_host_client_over_a_pseudoterminal(self):
        master, slave = os.openpty()
        self.addCleanup(os.close, slave)
        device = os.ttyname(slave)
        process = subprocess.Popen([self.binary, "--stdio", "--state", self.state],
                                   stdin=master, stdout=master, stderr=subprocess.PIPE)
        os.close(master)
        self.addCleanup(self.stop, process)
        with debug.DebugConnection(device) as connection:
            self.assertEqual(connection.hello()["protocol"], 1)
            for command in ("STATUS", "SNAPSHOT", "KERNEL", "FRAMES", "INPUT"):
                self.assertTrue(connection.query(command).startswith("fixture "))
            with self.assertRaises(ValueError):
                connection.query("SHELL")
            (self.state / "snapshot").write_text("ORCA_USB_LOG_BEGIN\nfixture snapshot\nORCA_USB_LOG_END\n")
            report = connection.report()
            self.assertEqual(report.split("\n\n"), [
                "[STATUS]\nfixture status", "[SNAPSHOT]\nORCA_USB_LOG_BEGIN\nfixture snapshot\nORCA_USB_LOG_END",
                "[KERNEL]\nfixture kernel", "[FRAMES]\nfixture frames", "[INPUT]\nfixture input",
            ])

    def test_host_rejects_nonterminal_and_times_out(self):
        with self.assertRaises(ValueError):
            debug.DebugConnection(self.state / "status")
        master, slave = os.openpty()
        self.addCleanup(os.close, master)
        self.addCleanup(os.close, slave)
        with debug.DebugConnection(os.ttyname(slave), timeout=0.05) as connection:
            with self.assertRaises(TimeoutError):
                connection.query("HELLO")

    def test_build_and_session_include_the_service_without_a_usb_console(self):
        sys.path.insert(0, str(ROOT / "scripts/build"))
        import topaz_debug
        import topaz_userdebug
        import kernel
        self.assertIn(topaz_debug.SOURCE, topaz_userdebug.SOURCES)
        self.assertIn(Path(topaz_debug.__file__), topaz_userdebug.SOURCES)
        values = kernel.parse_config(topaz_userdebug.CONFIG.read_text())
        self.assertEqual(values["U_SERIAL_CONSOLE"], "n")
        self.assertNotIn("console=ttyGS0", values["CMDLINE"])
        patch = (ROOT / "build/kernel/topaz-usb.patch").read_text()
        self.assertIn("depends on USB_G_SERIAL=y\n", patch)
        self.assertNotIn("U_SERIAL_CONSOLE", patch)
        script = topaz_userdebug.USB_LOG.read_text()
        self.assertIn("/sbin/orca-usb-debug", script)
        self.assertNotIn("cat /run/orca/usb-debug.log >/dev/ttyGS0", script)
        self.assertNotIn("adb", (ROOT / "orca-debug").read_text())


if __name__ == "__main__":
    unittest.main()
