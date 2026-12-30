"""Use ORCA's bounded diagnostic protocol over a CDC ACM serial connection."""

import argparse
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

from topaz_usb_log import ports, sanitize

PROTOCOL = b"ORCA_DEBUG/1"
LIMIT = 49152
COMMANDS = {"status": "STATUS", "snapshot": "SNAPSHOT", "logs": "KERNEL",
            "frames": "FRAMES", "input": "INPUT", "hello": "HELLO"}


class DebugConnection:
    """One synchronous request stream with deadlines and exclusive host access."""

    def __init__(self, device, timeout=4):
        if not 0 < timeout <= 30:
            raise ValueError("timeout must be between zero and 30 seconds")
        self.timeout = timeout
        self.sequence = 0
        self.buffer = bytearray()
        self.fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK | os.O_CLOEXEC | os.O_NOFOLLOW)
        self.previous = None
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
        self.sequence = self.sequence % (2 ** 31 - 1) + 1
        request = PROTOCOL + f" {self.sequence} {command}\n".encode("ascii")
        deadline = time.monotonic() + self.timeout
        while request:
            self._wait(deadline, write=True)
            try:
                written = os.write(self.fd, request)
            except BlockingIOError:
                continue
            if written <= 0:
                raise ConnectionError("ORCA request could not be sent")
            request = request[written:]
        while b"\n" not in self.buffer:
            if len(self.buffer) > 95:
                raise ValueError("invalid ORCA response header")
            self._receive(deadline)
        header, _, remaining = self.buffer.partition(b"\n")
        self.buffer = remaining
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
        if match[2] != b"OK":
            raise RuntimeError(text or "ORCA diagnostic unavailable")
        return text

    def hello(self):
        info = json.loads(self.query("HELLO"))
        if (not isinstance(info, dict) or info.get("project") != "ORCA" or info.get("protocol") != 1
                or type(info.get("protocol")) is not int or info.get("read_only") is not True
                or not isinstance(info.get("commands"), list) or len(info["commands"]) != len(COMMANDS)
                or any(not isinstance(command, str) for command in info["commands"])
                or set(info["commands"]) != set(COMMANDS.values())):
            raise ValueError("peer is not a supported ORCA debug service")
        return info


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("devices", *COMMANDS))
    parser.add_argument("--port", type=Path, help="one detected ORCA CDC ACM terminal")
    parser.add_argument("--wait", type=float, default=10, help="seconds to wait for the USB interface")
    parser.add_argument("--timeout", type=float, default=4, help="deadline for each protocol request")
    parser.add_argument("--follow", type=int, default=0, metavar="SECONDS", help="repeat diagnostics for up to one hour")
    parser.add_argument("--output", type=Path, help="new file for sanitized diagnostic output")
    args = parser.parse_args()
    if not 0 <= args.wait <= 300 or not 0 <= args.follow <= 3600 or not 0 < args.timeout <= 30:
        parser.error("invalid wait, follow or request deadline")
    if args.command == "devices":
        found = ports()
        for device in found:
            print(device)
        if not found:
            print("No ORCA debug USB interface detected")
        return 0
    deadline = time.monotonic() + args.wait
    while True:
        found = ports()
        if args.port is not None:
            found = [p for p in found if p.resolve() == args.port.resolve()]
        if len(found) == 1:
            break
        if len(found) > 1:
            parser.error("multiple ORCA USB interfaces detected, select --port")
        if time.monotonic() >= deadline:
            parser.error("ORCA debug USB interface unavailable")
        time.sleep(min(0.25, max(0, deadline - time.monotonic())))
    output = None
    try:
        if args.output:
            descriptor = os.open(args.output, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_CLOEXEC, 0o600)
            output = os.fdopen(descriptor, "w", encoding="utf-8")
        with DebugConnection(found[0], args.timeout) as connection:
            info = connection.hello()
            until = time.monotonic() + args.follow
            while True:
                text = json.dumps(info, ensure_ascii=False) if args.command == "hello" else connection.query(COMMANDS[args.command])
                print(text, flush=True)
                if output:
                    output.write(text + "\n")
                    output.flush()
                if time.monotonic() >= until:
                    break
                time.sleep(min(5, max(0, until - time.monotonic())))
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
