"""Check descriptor parsing and Linux usbfs transfers without device access."""

from contextlib import ExitStack
from contextlib import redirect_stderr, redirect_stdout
import ctypes
import errno
import io
import json
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/validation"))
import orca_usbfs as usbfs
import topaz_usb_debug as debug


def descriptors(configuration=2, *, vendor=0x0525, product=0xa4a7, bulk_in=0x82, union_data=1):
    device = struct.pack("<BBHBBBBHHHBBBB", 18, 1, 0x0200, 2, 0, 0, 64,
                         vendor, product, 0x0404, 0, 0, 0, 1)
    body = bytes((8, 11, 0, 2, 2, 2, 1, 0,
                  9, 4, 0, 0, 1, 2, 2, 1, 0,
                  5, 0x24, 0, 0x10, 0x01,
                  5, 0x24, 1, 0, 1,
                  4, 0x24, 2, 2,
                  5, 0x24, 6, 0, union_data,
                  7, 5, 0x81, 3, 16, 0, 9,
                  9, 4, 1, 0, 2, 10, 0, 0, 0,
                  7, 5, bulk_in, 2, 0, 2, 0,
                  7, 5, 0x02, 2, 0, 2, 0))
    config = struct.pack("<BBHBBBBB", 9, 2, 9 + len(body), 2, configuration, 0, 0x80, 1)
    return device + config + body


def frame(sequence, payload):
    return b"ORCA_DEBUG/1 " + str(sequence).encode() + b" OK " + str(len(payload)).encode() + b"\n" + payload


def report_transport(*replies):
    hello = json.dumps({"project": "ORCA", "protocol": 1, "read_only": True,
                        "commands": list(debug.COMMANDS.values())}).encode()
    transport = Mock()
    transport.write.side_effect = lambda data, deadline: len(data)
    transport.read.side_effect = [frame(1, hello)] + [
        frame(seq, reply) if isinstance(reply, bytes) else reply
        for seq, reply in enumerate(replies, 2)
    ]
    return transport


class FakeIoctl:
    def __init__(self):
        self.calls = []
        self.chunks = []
        self.written = bytearray()
        self.write_limit = 4096
        self.configuration = 2
        self.failure = None
        self.short_control = False
        self.alternate = 0
        self.reject_data_claim = False
        self.claimed = []
        self.released = []

    def __call__(self, fd, request, argument, mutate):
        self.calls.append(request)
        if self.failure is not None:
            raise OSError(self.failure, "fixture")
        if request in (usbfs.CLAIM, usbfs.RELEASE):
            interface = struct.unpack("@I", argument)[0]
            if request == usbfs.CLAIM:
                if interface == 1 and self.reject_data_claim:
                    raise OSError(errno.EBUSY, "fixture")
                self.claimed.append(interface)
            else:
                self.released.append(interface)
            return 0
        if request == usbfs.CONTROL:
            transfer = usbfs.ControlTransfer.from_buffer_copy(argument)
            if (transfer.request_type, transfer.request) == (0x80, 8):
                ctypes.memmove(transfer.data, bytes((self.configuration,)), 1)
                return 0 if self.short_control else 1
            if (transfer.request_type, transfer.request) == (0x81, 10):
                ctypes.memmove(transfer.data, bytes((self.alternate,)), 1)
                return 1
            if (transfer.request_type, transfer.request) != (0x21, 0x22):
                raise AssertionError("unexpected control request")
            if transfer.length != 0 or transfer.value not in (0, 3) or transfer.index != 0:
                raise AssertionError("unexpected CDC control arguments")
            return 0
        if request != usbfs.BULK:
            raise AssertionError("unexpected usbfs ioctl")
        transfer = usbfs.BulkTransfer.from_buffer_copy(argument)
        if not 0 < transfer.timeout <= 30000:
            raise AssertionError("bulk transfer has no finite deadline")
        if transfer.endpoint & 0x80:
            chunk = self.chunks.pop(0)
            ctypes.memmove(transfer.data, chunk, len(chunk))
            return len(chunk)
        size = min(transfer.length, self.write_limit)
        self.written.extend(ctypes.string_at(transfer.data, size))
        return size


class UsbfsTests(unittest.TestCase):
    def test_structures_and_requests_match_linux_headers(self):
        compiler = shutil.which("cc")
        if compiler is None or not Path("/usr/include/linux/usbdevice_fs.h").is_file():
            self.skipTest("a native C compiler and Linux USB headers are required")
        code = ("#include <stdio.h>\n#include <sys/ioctl.h>\n#include <linux/usbdevice_fs.h>\n"
                "int main(void) { printf(\"%zu %zu %lu %lu %lu %lu\\n\", "
                "sizeof(struct usbdevfs_ctrltransfer), sizeof(struct usbdevfs_bulktransfer), "
                "(unsigned long)USBDEVFS_CONTROL, (unsigned long)USBDEVFS_BULK, "
                "(unsigned long)USBDEVFS_CLAIMINTERFACE, (unsigned long)USBDEVFS_RELEASEINTERFACE); }")
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / "usb-uapi"
            subprocess.run([compiler, "-x", "c", "-o", str(binary), "-"],
                           input=code, text=True, capture_output=True, check=True, timeout=20)
            result = subprocess.run([binary], capture_output=True, text=True, check=True, timeout=5)
        self.assertEqual([int(value) for value in result.stdout.split()],
                         [ctypes.sizeof(usbfs.ControlTransfer), ctypes.sizeof(usbfs.BulkTransfer),
                          usbfs.CONTROL, usbfs.BULK, usbfs.CLAIM, usbfs.RELEASE])

    def open_transport(self, fake=None, *, raw=None, layout=None):
        fake = fake or FakeIoctl()
        raw = descriptors() if raw is None else raw
        layout = layout or usbfs.parse_descriptors(descriptors(), 2)
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch.object(usbfs.os, "open", return_value=33))
        stack.enter_context(patch.object(usbfs.os, "fstat", return_value=SimpleNamespace(
            st_mode=stat.S_IFCHR | 0o660, st_rdev=os.makedev(189, 1))))
        stack.enter_context(patch.object(usbfs.os, "read", return_value=raw))
        self.close_fd = stack.enter_context(patch.object(usbfs.os, "close"))
        stack.enter_context(patch.object(usbfs.fcntl, "flock"))
        stack.enter_context(patch.object(usbfs.fcntl, "ioctl", side_effect=fake))
        transport = usbfs.UsbfsTransport(usbfs.UsbfsDevice(Path("/not-exposed"), layout))
        self.addCleanup(transport.close)
        return transport, fake

    def test_cdc_acm_fixture(self):
        self.assertEqual(usbfs.parse_descriptors(descriptors(), 2),
                         usbfs.CdcLayout(2, 0, 1, 0x82, 0x02))

    def test_descriptor_bounds_identity_and_configuration(self):
        for raw in (b"", descriptors()[:-1], b"\0" * 18, descriptors() + b"\0",
                    b"\0" + descriptors()[1:],
                    descriptors(vendor=0x18d1), descriptors(product=0xd00d),
                    descriptors() + b"x" * usbfs.DESCRIPTOR_LIMIT):
            with self.subTest(size=len(raw)), self.assertRaises(ValueError):
                usbfs.parse_descriptors(raw, 2)
        with self.assertRaises(ValueError):
            usbfs.parse_descriptors(descriptors(), 1)

    def test_active_configuration_can_follow_an_inactive_configuration(self):
        device = bytearray(descriptors()[:18])
        device[17] = 2
        raw = bytes(device) + descriptors(configuration=1)[18:] + descriptors()[18:]
        self.assertEqual(usbfs.parse_descriptors(raw, 2).configuration, 2)
        duplicate = bytes(device) + descriptors()[18:] * 2
        with self.assertRaisesRegex(ValueError, "configuration count"):
            usbfs.parse_descriptors(duplicate, 2)

    def test_union_endpoint_and_capability_mismatches(self):
        for raw in (descriptors(union_data=2), descriptors(bulk_in=0x81),
                    descriptors(bulk_in=0x02), descriptors(bulk_in=0x80),
                    descriptors().replace(bytes((4, 0x24, 2, 2)), bytes((4, 0x24, 2, 0))),
                    descriptors().replace(bytes((5, 0x24, 6, 0, 1)), bytes((5, 0x24, 6, 1, 1))),
                    descriptors().replace(bytes((7, 5, 0x82, 2)), bytes((7, 5, 0x82, 3)))):
            with self.subTest(raw=raw[-16:]), self.assertRaises(ValueError):
                usbfs.parse_descriptors(raw, 2)

    def test_discovery_uses_ids_and_active_interfaces_without_serial(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            device = root / "1-3"
            device.mkdir()
            for name, value in {"idVendor": "0525", "idProduct": "a4a7",
                                "bConfigurationValue": "2", "busnum": "1", "devnum": "7"}.items():
                (device / name).write_text(value)
            (device / "descriptors").write_bytes(descriptors())
            for number in (0, 1):
                interface = device / f"1-3:2.{number}"
                interface.mkdir()
                (interface / "bAlternateSetting").write_text("0")
            (device / "serial").symlink_to("/must-not-be-read")
            found = usbfs.devices(root, Path("/dev/bus/usb"))
            self.assertEqual(len(found), 1)
            self.assertEqual(found[0].node, Path("/dev/bus/usb/001/007"))
            self.assertNotIn("001", repr(found[0]))
            (device / "1-3:2.1/bAlternateSetting").write_text("1")
            with self.assertRaisesRegex(ValueError, "alternate"):
                usbfs.devices(root)
            for unconfigured in ("", "0"):
                (device / "bConfigurationValue").write_text(unconfigured)
                self.assertEqual(usbfs.devices(root), [])

    def test_claim_control_and_release_without_detach_or_reset(self):
        transport, fake = self.open_transport()
        self.assertEqual(transport.claimed, [0, 1])
        transport.close()
        transport.close()
        self.assertEqual(fake.calls.count(usbfs.CLAIM), 2)
        self.assertEqual(fake.calls.count(usbfs.RELEASE), 2)
        self.assertEqual(set(fake.calls), {usbfs.CLAIM, usbfs.RELEASE, usbfs.CONTROL})
        self.close_fd.assert_called_once_with(33)

    def test_revalidation_rejects_changed_device_before_claiming(self):
        with self.assertRaisesRegex(ValueError, "identifiers"):
            self.open_transport(raw=descriptors(vendor=0x18d1))
        self.close_fd.assert_called_once_with(33)

    def test_short_control_read_releases_file(self):
        fake = FakeIoctl()
        fake.short_control = True
        with self.assertRaisesRegex(ConnectionError, "short"):
            self.open_transport(fake)
        self.assertNotIn(usbfs.CLAIM, fake.calls)
        self.close_fd.assert_called_once_with(33)

    def test_permission_error_does_not_expose_bus_address(self):
        device = usbfs.UsbfsDevice(Path("/dev/bus/usb/001/007"), usbfs.parse_descriptors(descriptors(), 2))
        with patch.object(usbfs.os, "open", side_effect=PermissionError(errno.EACCES, "fixture")):
            with self.assertRaisesRegex(PermissionError, "read/write USB device access") as error:
                usbfs.UsbfsTransport(device)
        self.assertNotIn("001/007", str(error.exception))

    def test_claim_busy_does_not_detach(self):
        fake = FakeIoctl()
        original = fake.__call__
        def fail_claim(fd, request, argument, mutate):
            if request == usbfs.CLAIM:
                raise OSError(errno.EBUSY, "fixture")
            return original(fd, request, argument, mutate)
        with patch.object(usbfs.fcntl, "ioctl", side_effect=fail_claim):
            with self.assertRaisesRegex(RuntimeError, "owned"):
                usbfs._ioctl(33, usbfs.CLAIM, bytearray(4))
        self.assertNotIn(usbfs.RELEASE, fake.calls)

    def test_failed_second_claim_releases_only_first_interface(self):
        fake = FakeIoctl()
        fake.reject_data_claim = True
        with self.assertRaisesRegex(RuntimeError, "owned"):
            self.open_transport(fake)
        self.assertEqual(fake.claimed, [0])
        self.assertEqual(fake.released, [0])
        self.close_fd.assert_called_once_with(33)

    def test_changed_alternate_setting_is_not_overwritten(self):
        fake = FakeIoctl()
        fake.alternate = 1
        with self.assertRaisesRegex(ValueError, "alternate setting changed"):
            self.open_transport(fake)
        self.assertEqual(fake.released, [0])
        self.assertNotIn(usbfs.BULK, fake.calls)

    def test_bulk_short_read_short_write_and_zero_packet(self):
        transport, fake = self.open_transport()
        fake.chunks = [b"abc", b""]
        fake.write_limit = 2
        deadline = time.monotonic() + 1
        self.assertEqual(transport.write(b"abcd", deadline), 2)
        self.assertEqual(transport.read(4096, deadline), b"abc")
        self.assertEqual(transport.read(4096, deadline), b"")

    def test_bulk_timeouts_disconnect_and_permission_failures(self):
        transport, fake = self.open_transport()
        for number, expected in ((errno.ETIMEDOUT, TimeoutError), (errno.ENODEV, ConnectionError),
                                 (errno.ESHUTDOWN, ConnectionError), (errno.EACCES, PermissionError)):
            fake.failure = number
            with self.subTest(number=number), self.assertRaises(expected):
                transport.read(4096, time.monotonic() + 1)
        fake.failure = None
        count = len(fake.calls)
        with self.assertRaises(TimeoutError):
            transport.write(b"HELLO", time.monotonic() - 1)
        self.assertEqual(len(fake.calls), count)

    def test_control_and_bulk_retry_eagain_with_the_original_deadline(self):
        transport, fake = self.open_transport()
        calls = []
        failures = iter((errno.EAGAIN, None, errno.EAGAIN, None))

        def temporarily_unavailable(fd, request, argument, mutate):
            transfer = (usbfs.ControlTransfer if request == usbfs.CONTROL else
                        usbfs.BulkTransfer).from_buffer_copy(argument)
            calls.append((request, transfer.timeout))
            failure = next(failures)
            if failure is not None:
                raise OSError(failure, "temporary transfer failure")
            return fake(fd, request, argument, mutate)

        fake.chunks = [b"complete"]
        with patch.object(usbfs.fcntl, "ioctl", side_effect=temporarily_unavailable), \
                patch.object(time, "monotonic", side_effect=[10, 10.01, 10.02, 10.03, 10.04, 10.05]), \
                patch.object(time, "sleep"):
            self.assertEqual(transport._control(0x80, 8, 0, 0, 1, 11), b"\x02")
            self.assertEqual(transport.read(4096, 11), b"complete")
        self.assertEqual([request for request, _ in calls],
                         [usbfs.CONTROL, usbfs.CONTROL, usbfs.BULK, usbfs.BULK])
        self.assertGreater(calls[0][1], calls[1][1])
        self.assertGreater(calls[2][1], calls[3][1])

    def test_eagain_retries_expire_without_resetting_the_deadline(self):
        transport, fake = self.open_transport()
        fake.failure = errno.EAGAIN
        with patch.object(time, "monotonic", side_effect=[10, 10.01, 11]), \
                patch.object(time, "sleep") as sleep:
            with self.assertRaises(TimeoutError):
                transport.write(b"HELLO", 11)
        sleep.assert_called_once()
        fake.failure = None

    def test_fragmented_usbfs_handshake_and_status(self):
        transport, fake = self.open_transport()
        hello = json.dumps({"project": "ORCA", "protocol": 1, "read_only": True,
                            "commands": list(debug.COMMANDS.values())}).encode()
        hello_frame = frame(1, hello)
        fake.chunks = [b"", hello_frame[:9], hello_frame[9:33], hello_frame[33:],
                       frame(2, b"ORCA diagnostic fixture\n")]
        fake.write_limit = 3
        with debug.DebugConnection(transport=transport) as connection:
            with self.assertRaisesRegex(ValueError, "HELLO required"):
                connection.query("STATUS")
            self.assertEqual(connection.hello()["protocol"], 1)
            self.assertEqual(connection.query("STATUS"), "ORCA diagnostic fixture")
        self.assertEqual(fake.written, b"ORCA_DEBUG/1 1 HELLO\nORCA_DEBUG/1 2 STATUS\n")

    def test_hello_mismatch_never_sends_diagnostics(self):
        transport, fake = self.open_transport()
        fake.chunks = [frame(1, b'{"project":"other"}')]
        with debug.DebugConnection(transport=transport) as connection:
            with self.assertRaisesRegex(ValueError, "not a supported"):
                connection.hello()
            with self.assertRaisesRegex(ValueError, "HELLO required"):
                connection.query("KERNEL")
        self.assertEqual(fake.written, b"ORCA_DEBUG/1 1 HELLO\n")

    def test_zero_write_does_not_wait_forever(self):
        transport, fake = self.open_transport()
        fake.write_limit = 0
        with debug.DebugConnection(transport=transport) as connection:
            with self.assertRaisesRegex(ConnectionError, "could not be sent"):
                connection.hello()

    def test_invalid_response_headers_fail_before_payload_reads(self):
        transport, fake = self.open_transport()
        with debug.DebugConnection(transport=transport) as connection:
            for header in (b"ORCA_DEBUG/2 1 OK 3\n", b"x" * 96 + b"\n",
                           b"ORCA_DEBUG/1 3 OK 49153\n"):
                fake.chunks = [header]
                connection.buffer.clear()
                with self.assertRaises(ValueError):
                    connection.hello()

    def test_automatic_fallback_only_when_terminal_is_absent(self):
        device = usbfs.UsbfsDevice(Path("/not-exposed"), usbfs.parse_descriptors(descriptors(), 2))
        with patch.object(debug, "ports", return_value=[Path("/dev/ttyACM0")]), \
                patch.object(usbfs, "devices", return_value=[device]) as find:
            self.assertEqual(debug.candidates("auto"), [("tty", Path("/dev/ttyACM0"))])
            find.assert_not_called()
        with patch.object(debug, "ports", return_value=[]), \
                patch.object(usbfs, "devices", return_value=[device]):
            self.assertEqual(debug.candidates("auto"), [("usbfs", device)])
            self.assertEqual(debug.candidates("tty"), [])
            self.assertEqual(debug.candidates("auto", Path("/dev/ttyACM0")), [])

    def test_cli_uses_usbfs_handshake_and_diagnostic(self):
        transport, fake = self.open_transport()
        hello = json.dumps({"project": "ORCA", "protocol": 1, "read_only": True,
                            "commands": list(debug.COMMANDS.values())}).encode()
        fake.chunks = [frame(1, hello), frame(2, b"ORCA CLI fixture")]
        device = usbfs.UsbfsDevice(Path("/not-exposed"), transport.layout)
        output = io.StringIO()
        with patch.object(sys, "argv", ["orca-debug", "status", "--transport", "usbfs"]), \
                patch.object(debug, "candidates", return_value=[("usbfs", device)]), \
                patch.object(usbfs, "UsbfsTransport", return_value=transport), redirect_stdout(output):
            self.assertEqual(debug.main(), 0)
        self.assertEqual(output.getvalue(), "ORCA CLI fixture\n")
        self.assertEqual(fake.written, b"ORCA_DEBUG/1 1 HELLO\nORCA_DEBUG/1 2 STATUS\n")

    def test_no_argument_defaults_to_complete_report(self):
        complete = report_transport(b"status", b"ORCA_USB_LOG_BEGIN\nORCA_USB_LOG_END\n",
                                    b"kernel", b"frames", b"input")
        output = io.StringIO()
        with patch.object(sys, "argv", ["orca-debug"]), \
                patch.object(debug, "candidates", return_value=[("usbfs", object())]), \
                patch.object(usbfs, "UsbfsTransport", return_value=complete), redirect_stdout(output):
            self.assertEqual(debug.main(), 0)
        self.assertIn("[SNAPSHOT]\nORCA_USB_LOG_BEGIN", output.getvalue())
        self.assertIn("[INPUT]\ninput", output.getvalue())

    def test_diagnostic_restarts_after_transient_timeout(self):
        interrupted = report_transport(TimeoutError("request deadline"))
        complete = report_transport(b"fresh kernel")
        output = io.StringIO()
        with patch.object(sys, "argv", ["orca-debug", "logs"]), \
                patch.object(debug, "candidates", return_value=[("usbfs", object())]), \
                patch.object(usbfs, "UsbfsTransport", side_effect=[interrupted, complete]), \
                patch.object(time, "sleep"), redirect_stdout(output), redirect_stderr(io.StringIO()):
            self.assertEqual(debug.main(), 0)
        self.assertEqual(output.getvalue(), "fresh kernel\n")
        interrupted.close.assert_called_once()
        complete.close.assert_called_once()

    def test_initial_lock_contention_is_retried_without_publishing_partial_data(self):
        complete = report_transport(b"fresh kernel")
        output = io.StringIO()
        with patch.object(sys, "argv", ["orca-debug", "logs"]), \
                patch.object(debug, "candidates", return_value=[("usbfs", object())]), \
                patch.object(usbfs, "UsbfsTransport", side_effect=[
                    BlockingIOError(errno.EAGAIN, "fixture lock busy"), complete]), \
                patch.object(time, "sleep"), redirect_stdout(output), redirect_stderr(io.StringIO()):
            self.assertEqual(debug.main(), 0)
        self.assertEqual(output.getvalue(), "fresh kernel\n")
        complete.close.assert_called_once()

    def test_early_boot_diagnostic_unavailable_is_retried_before_first_report(self):
        early = report_transport(b"early status", b"unused")
        early.read.side_effect = [*early.read.side_effect][:2] + [
            b"ORCA_DEBUG/1 3 UNAVAILABLE 23\nDiagnostic unavailable\n"]
        complete = report_transport(b"ready", b"ORCA_USB_LOG_BEGIN\ncomplete\nORCA_USB_LOG_END\n",
                                    b"kernel", b"frames", b"input")
        output = io.StringIO()
        with patch.object(sys, "argv", ["orca-debug", "report"]), \
                patch.object(debug, "candidates", return_value=[("usbfs", object())]), \
                patch.object(usbfs, "UsbfsTransport", side_effect=[early, complete]), \
                patch.object(time, "sleep"), redirect_stdout(output), redirect_stderr(io.StringIO()):
            self.assertEqual(debug.main(), 0)
        self.assertNotIn("early status", output.getvalue())
        self.assertIn("[STATUS]\nready", output.getvalue())
        early.close.assert_called_once()
        complete.close.assert_called_once()

    def test_protocol_error_stops_without_retrying_as_early_boot(self):
        denied = report_transport(b"unused")
        denied.read.side_effect = [next(denied.read.side_effect), b"ORCA_DEBUG/1 2 ERROR 7\nDenied\n"]
        with patch.object(sys, "argv", ["orca-debug", "logs"]), \
                patch.object(debug, "candidates", return_value=[("usbfs", object())]), \
                patch.object(usbfs, "UsbfsTransport", return_value=denied) as opened:
            with self.assertRaisesRegex(RuntimeError, "Denied"):
                debug.main()
        opened.assert_called_once()
        denied.close.assert_called_once()

    def test_discovery_eagain_is_retried_and_deadline_is_enforced(self):
        output = io.StringIO()
        complete = report_transport(b"fresh kernel")
        with patch.object(sys, "argv", ["orca-debug", "logs"]), \
                patch.object(debug, "candidates", side_effect=[
                    BlockingIOError(errno.EAGAIN, "fixture sysfs race"), [("usbfs", object())]]), \
                patch.object(usbfs, "UsbfsTransport", return_value=complete), \
                patch.object(time, "sleep"), redirect_stdout(output), redirect_stderr(io.StringIO()):
            self.assertEqual(debug.main(), 0)
        self.assertEqual(output.getvalue(), "fresh kernel\n")
        with patch.object(sys, "argv", ["orca-debug", "logs", "--wait", "0"]), \
                patch.object(debug, "candidates", side_effect=BlockingIOError(errno.EAGAIN, "busy")) as find:
            with self.assertRaisesRegex(ConnectionError, "busy"):
                debug.main()
        find.assert_called_once()

    def test_missing_interface_has_no_argument_usage_error(self):
        output, errors = io.StringIO(), io.StringIO()
        with patch.object(sys, "argv", ["orca-debug", "--wait", "0"]), \
                patch.object(debug, "candidates", return_value=[]), \
                redirect_stdout(output), redirect_stderr(errors):
            with self.assertRaisesRegex(ConnectionError, "interface unavailable"):
                debug.main()
        self.assertEqual(output.getvalue() + errors.getvalue(), "")

    def test_report_restarts_after_udev_race_and_link_failure(self):
        interrupted = report_transport(b"discarded status", OSError(errno.EPROTO, "transfer failed"))
        complete = report_transport(b"fresh status", b"ORCA_USB_LOG_BEGIN\nok\nORCA_USB_LOG_END\n",
                                    b"kernel", b"", b"input")
        output, errors = io.StringIO(), io.StringIO()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "report.log"
            with patch.object(sys, "argv", ["orca-debug", "report", "--output", str(path)]), \
                    patch.object(debug, "candidates", return_value=[("usbfs", object())]) as find, \
                    patch.object(usbfs, "UsbfsTransport", side_effect=[PermissionError(), interrupted, complete]), \
                    patch.object(time, "sleep"), redirect_stdout(output), redirect_stderr(errors):
                self.assertEqual(debug.main(), 0)
            self.assertEqual(find.call_count, 3)
            self.assertIn("Retrying", errors.getvalue())
            self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o600)
            self.assertEqual(output.getvalue(), path.read_text())
        self.assertEqual(output.getvalue(), "[STATUS]\nfresh status\n\n[SNAPSHOT]\nORCA_USB_LOG_BEGIN\nok\n"
                         "ORCA_USB_LOG_END\n\n[KERNEL]\nkernel\n\n[FRAMES]\n\n\n[INPUT]\ninput\n")
        for transport in (interrupted, complete):
            transport.close.assert_called_once()
            self.assertEqual(transport.write.call_args_list[0].args[0], b"ORCA_DEBUG/1 1 HELLO\n")
        self.assertEqual([call.args[0].split()[-1] for call in complete.write.call_args_list],
                         [b"HELLO", b"STATUS", b"SNAPSHOT", b"KERNEL", b"FRAMES", b"INPUT"])

    def test_incomplete_report_does_not_publish_or_retry_protocol_errors(self):
        transport = report_transport(b"status", b"ORCA_USB_LOG_BEGIN\ntruncated")
        output = io.StringIO()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "report.log"
            with patch.object(sys, "argv", ["orca-debug", "report", "--output", str(path)]), \
                    patch.object(debug, "candidates", return_value=[("usbfs", object())]) as find, \
                    patch.object(usbfs, "UsbfsTransport", return_value=transport), redirect_stdout(output):
                with self.assertRaisesRegex(ValueError, "incomplete ORCA snapshot"):
                    debug.main()
            self.assertFalse(path.exists())
        self.assertEqual(output.getvalue(), "")
        find.assert_called_once()
        transport.close.assert_called_once()

    def test_report_zero_wait_propagates_transfer_error_immediately(self):
        transport = report_transport(ConnectionError("disconnected"))
        with patch.object(sys, "argv", ["orca-debug", "report", "--wait", "0"]), \
                patch.object(debug, "candidates", return_value=[("usbfs", object())]) as find, \
                patch.object(usbfs, "UsbfsTransport", return_value=transport):
            with self.assertRaisesRegex(ConnectionError, "disconnected"):
                debug.main()
        find.assert_called_once()
        transport.close.assert_called_once()

    def test_report_distinguishes_lost_interface_from_stale_access_error(self):
        with patch.object(sys, "argv", ["orca-debug", "report", "--wait", "1"]), \
                patch.object(debug, "candidates", side_effect=[[('usbfs', object())], []]), \
                patch.object(usbfs, "UsbfsTransport", side_effect=PermissionError("access denied")), \
                patch.object(time, "monotonic", side_effect=[0, 0, 0, 1]), \
                patch.object(time, "sleep"), redirect_stderr(io.StringIO()):
            with self.assertRaisesRegex(ConnectionError, "interface disappeared.*access denied"):
                debug.main()

    def test_cli_rejects_usbfs_with_a_terminal_port(self):
        with patch.object(sys, "argv", ["orca-debug", "status", "--transport", "usbfs",
                                        "--port", "/dev/ttyACM0"]), redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as error:
                debug.main()
        self.assertEqual(error.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
