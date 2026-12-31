"""Use ORCA's bounded diagnostic protocol over a terminal or Linux usbfs."""

import argparse
from contextlib import closing
import errno
import fcntl
import json
import os
from pathlib import Path
import re
import select
import stat
import sys
import termios
import time

import orca_usbfs
from topaz_usb_log import ports, sanitize

PROTOCOL = b"ORCA_DEBUG/1"
LIMIT = 49152
COMMANDS = {"status": "STATUS", "snapshot": "SNAPSHOT", "logs": "KERNEL",
            "frames": "FRAMES", "input": "INPUT", "hello": "HELLO"}


class DiagnosticUnavailableError(RuntimeError):
    """The device is responding, but its diagnostic files are not ready."""


class DebugConnection:
    """One synchronous request stream with deadlines and exclusive host access."""

    def __init__(self, device=None, timeout=4, *, transport=None):
        if not 0 < timeout <= 30:
            raise ValueError("timeout must be between zero and 30 seconds")
        self.timeout = timeout
        self.sequence = 0
        self.buffer = bytearray()
        self.hello_complete = False
        self.transport = transport
        self.fd = -1
        self.previous = None
        if transport is not None:
            return
        self.fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK | os.O_CLOEXEC | os.O_NOFOLLOW)
        try:
            if not stat.S_ISCHR(os.fstat(self.fd).st_mode) or not os.isatty(self.fd):
                raise ValueError("expected a character terminal")
            fcntl.flock(self.fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            self.previous = termios.tcgetattr(self.fd)
            settings = list(self.previous)
            settings[6] = list(self.previous[6])
            settings[0] = settings[1] = settings[3] = 0
            settings[2] |= termios.CLOCAL | termios.CREAD
            settings[6][termios.VMIN] = settings[6][termios.VTIME] = 0
            termios.tcsetattr(self.fd, termios.TCSANOW, settings)
        except BaseException:
            self.close()
            raise

    def close(self):
        if self.transport is not None:
            self.transport.close()
            self.transport = None
        if self.fd < 0:
            return
        if self.previous is not None:
            try:
                termios.tcsetattr(self.fd, termios.TCSANOW, self.previous)
            except (OSError, termios.error):
                pass
        os.close(self.fd)
        self.fd = -1

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def _wait(self, deadline, write=False):
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("ORCA debug response timed out")
        ready = select.select([] if write else [self.fd], [self.fd] if write else [], [], remaining)
        if not ready[1 if write else 0]:
            raise TimeoutError("ORCA debug response timed out")

    def _receive(self, deadline):
        if self.transport is not None:
            chunk = self.transport.read(4096, deadline)
        else:
            self._wait(deadline)
            try:
                chunk = os.read(self.fd, 4096)
            except BlockingIOError:
                return
            if not chunk:
                raise ConnectionError("ORCA USB connection closed")
        self.buffer.extend(chunk)
        if len(self.buffer) > LIMIT + 4096:
            raise ValueError("ORCA response exceeds its size limit")

    def query(self, command):
        if command not in COMMANDS.values():
            raise ValueError("unknown diagnostic command")
        if command != "HELLO" and not self.hello_complete:
            raise ValueError("HELLO required before diagnostic requests")
        self.sequence = self.sequence % (2 ** 31 - 1) + 1
        request = PROTOCOL + f" {self.sequence} {command}\n".encode("ascii")
        deadline = time.monotonic() + self.timeout
        while request:
            if self.transport is not None:
                written = self.transport.write(request, deadline)
            else:
                self._wait(deadline, write=True)
                try:
                    written = os.write(self.fd, request)
                except BlockingIOError:
                    continue
            if not 0 < written <= len(request):
                raise ConnectionError("ORCA request could not be sent")
            request = request[written:]
        while b"\n" not in self.buffer:
            if len(self.buffer) > 95:
                raise ValueError("invalid ORCA response header")
            self._receive(deadline)
        header, _, remaining = self.buffer.partition(b"\n")
        self.buffer = remaining
        if len(header) > 95:
            raise ValueError("invalid ORCA response header")
        match = re.fullmatch(rb"ORCA_DEBUG/1 ([1-9][0-9]{0,9}) (OK|ERROR|UNAVAILABLE) ([0-9]{1,5})", header)
        if not match or int(match[1]) != self.sequence:
            raise ValueError("invalid ORCA protocol version or request sequence")
        length = int(match[3])
        if length > LIMIT:
            raise ValueError("ORCA response exceeds its size limit")
        while len(self.buffer) < length:
            self._receive(deadline)
        payload = bytes(self.buffer[:length])
        del self.buffer[:length]
        text = "\n".join(sanitize(line) for line in payload.decode("utf-8", errors="replace").splitlines())
        if match[2] == b"UNAVAILABLE":
            raise DiagnosticUnavailableError(text or "ORCA diagnostic unavailable")
        if match[2] != b"OK":
            raise RuntimeError(text or "ORCA diagnostic unavailable")
        return text

    def hello(self):
        self.hello_complete = False
        info = json.loads(self.query("HELLO"))
        if (not isinstance(info, dict) or info.get("project") != "ORCA" or info.get("protocol") != 1
                or type(info.get("protocol")) is not int or info.get("read_only") is not True
                or not isinstance(info.get("commands"), list) or len(info["commands"]) != len(COMMANDS)
                or any(not isinstance(command, str) for command in info["commands"])
                or set(info["commands"]) != set(COMMANDS.values())):
            raise ValueError("peer is not a supported ORCA debug service")
        self.hello_complete = True
        return info

    def report(self):
        """Return all five diagnostics from a single negotiated connection."""
        sections = []
        for command in ("STATUS", "SNAPSHOT", "KERNEL", "FRAMES", "INPUT"):
            body = self.query(command)
            if command == "SNAPSHOT":
                lines = body.splitlines()
                if not lines or lines[0] != "ORCA_USB_LOG_BEGIN" or lines[-1] != "ORCA_USB_LOG_END":
                    raise ValueError("incomplete ORCA snapshot")
            sections.append(f"[{command}]\n{body}")
        return "\n\n".join(sections)


def candidates(transport, port=None):
    if transport != "usbfs":
        found = ports()
        if port is not None:
            found = [path for path in found if path.resolve() == port.resolve()]
        if found or transport == "tty" or port is not None:
            return [("tty", path) for path in found]
    return [("usbfs", device) for device in orca_usbfs.devices()]


def read_session(args, kind, device):
    transport = orca_usbfs.UsbfsTransport(device, args.timeout) if kind == "usbfs" else None
    port = device if kind == "tty" else None
    with DebugConnection(port, args.timeout, transport=transport) as connection:
        info = connection.hello()
        until = time.monotonic() + args.follow
        while True:
            if args.command == "report":
                yield connection.report()
            elif args.command == "hello":
                yield json.dumps(info, ensure_ascii=False)
            else:
                yield connection.query(COMMANDS[args.command])
            if time.monotonic() >= until:
                return
            time.sleep(min(5, max(0, until - time.monotonic())))


def diagnostics(args, parser):
    deadline = time.monotonic() + args.wait
    last_error = None
    waiting = False
    while True:
        try:
            found = candidates(args.transport, args.port)
        except OSError as error:
            if error.errno not in (errno.EAGAIN, errno.EWOULDBLOCK, errno.ENOENT, errno.ENODEV):
                raise
            last_error = error.with_traceback(None)
            found = []
        if len(found) > 1:
            parser.error("multiple ORCA USB interfaces detected. Select --port for a terminal or connect one device")
        if found:
            kind, device = found[0]
            with closing(read_session(args, kind, device)) as stream:
                try:
                    first = next(stream)
                except (OSError, DiagnosticUnavailableError) as error:
                    # A new node can appear before udev grants access. Discard
                    # incomplete reports and renegotiate after a link failure.
                    transient = (isinstance(error, (ConnectionError, PermissionError, TimeoutError,
                                                   DiagnosticUnavailableError)) or
                                 getattr(error, "errno", None) in (errno.ENOENT, errno.ENODEV, errno.ESHUTDOWN, errno.EPROTO,
                                                 errno.EIO, errno.EPIPE, errno.ETIMEDOUT, errno.ECONNRESET,
                                                 errno.EAGAIN, errno.EWOULDBLOCK))
                    if not transient:
                        raise
                    if last_error is None and time.monotonic() < deadline:
                        print(f"{error}. Retrying ORCA USB {args.command}", file=sys.stderr)
                    last_error = error.with_traceback(None)
                else:
                    yield first
                    yield from stream
                    return
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            if last_error is not None:
                if not found:
                    raise ConnectionError(f"ORCA debug USB interface disappeared. Last error: {last_error}")
                raise last_error
            raise ConnectionError("ORCA debug USB interface unavailable after discovery deadline")
        if not found and not waiting:
            print("Waiting for ORCA USB interface", file=sys.stderr)
            waiting = True
        time.sleep(min(0.25, remaining))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", nargs="?", default="report", choices=("devices", "report", *COMMANDS),
                        help="report (default) reads all five diagnostics on one connection")
    parser.add_argument("--port", type=Path, help="one detected ORCA CDC ACM terminal")
    parser.add_argument("--transport", choices=("auto", "tty", "usbfs"), default="auto",
                        help="use usbfs automatically when the CDC ACM terminal is unavailable")
    parser.add_argument("--wait", type=float, default=30, help="seconds for discovery and initial connection retries")
    parser.add_argument("--timeout", type=float, default=4, help="deadline for each protocol request")
    parser.add_argument("--follow", type=int, default=0, metavar="SECONDS", help="repeat diagnostics for up to one hour")
    parser.add_argument("--output", type=Path, help="new file for sanitized diagnostic output")
    args = parser.parse_args()
    if not 0 <= args.wait <= 300 or not 0 <= args.follow <= 3600 or not 0 < args.timeout <= 30:
        parser.error("invalid wait, follow or request deadline")
    if args.port is not None and args.transport == "usbfs":
        parser.error("--port selects a terminal and cannot be combined with --transport usbfs")
    if args.command == "devices":
        found = candidates(args.transport, args.port)
        for kind, device in found:
            print(device if kind == "tty" else "USBFS CDC ACM candidate (0525:a4a7)")
        if not found:
            print("No ORCA debug USB interface detected")
        return 0
    output = None
    try:
        with closing(diagnostics(args, parser)) as results:
            for text in results:
                if args.output and output is None:
                    descriptor = os.open(args.output, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_CLOEXEC, 0o600)
                    output = os.fdopen(descriptor, "w", encoding="utf-8")
                print(text, flush=True)
                if output:
                    output.write(text + "\n")
                    output.flush()
    finally:
        if output:
            output.close()
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError, termios.error) as error:
        sys.exit(str(error))
    except KeyboardInterrupt:
        sys.exit(130)
