"""Read an ORCA CDC ACM log port without sending commands to the device."""

import argparse
import errno
import os
from pathlib import Path
import re
import select
import stat
import sys
import termios
import time

USB_ID = ("0525", "a4a7")  # Linux g_serial CDC ACM development identifiers.
LIMIT = 8 * 1024 * 1024


def ports(sysfs=Path("/sys"), dev=Path("/dev")):
    result = []
    for tty in sorted((sysfs / "class/tty").glob("ttyACM*")):
        for parent in tty.resolve().parents:
            try:
                identity = tuple((parent / key).read_text().strip().lower()
                                 for key in ("idVendor", "idProduct"))
            except OSError:
                continue
            if identity == USB_ID:
                result.append(dev / tty.name)
            break
    return result


def sanitize(line):
    line = re.sub(r"\x1b\[[0-?]*[ -/]*[@-~]", "", line)
    line = "".join(char for char in line if char == "\t" or ord(char) >= 32)
    line = re.sub(r"(?i)(serial(?:number|no|num)?|imei|password|token|private_key)"
                  r"(\s*[:=]\s*)\S+", r"\1\2[redacted]", line)
    return re.sub(r"(?i)\b(?:[0-9a-f]{2}:){5}[0-9a-f]{2}\b", "[redacted-mac]", line)


def capture(device, output, duration, *, limit=LIMIT):
    """Receive line-oriented logs through a read-only terminal descriptor."""
    if not 0 < duration <= 3600 or not 0 < limit <= LIMIT:
        raise ValueError("invalid capture bounds")
    descriptor = os.open(device, os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
    previous = None
    received = 0
    lines = 0
    pending = bytearray()
    try:
        if not stat.S_ISCHR(os.fstat(descriptor).st_mode) or not os.isatty(descriptor):
            raise ValueError("expected a character terminal")
        previous = termios.tcgetattr(descriptor)
        settings = list(previous)
        settings[6] = list(previous[6])
        settings[0] = 0
        settings[1] = 0
        settings[3] = 0
        settings[6][termios.VMIN] = 0
        settings[6][termios.VTIME] = 0
        termios.tcsetattr(descriptor, termios.TCSANOW, settings)
        output.parent.mkdir(parents=True, exist_ok=True)
        target = os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(target, "w", encoding="utf-8") as log:
            deadline = time.monotonic() + duration
            while time.monotonic() < deadline and received < limit:
                readable, _, _ = select.select([descriptor], [], [], min(1, max(0, deadline - time.monotonic())))
                if not readable:
                    continue
                try:
                    data = os.read(descriptor, min(4096, limit - received))
                except BlockingIOError:
                    continue
                except OSError as error:
                    if error.errno in (errno.EIO, errno.ENODEV):
                        break
                    raise
                if not data:
                    break
                received += len(data)
                pending.extend(data)
                while b"\n" in pending:
                    raw, _, pending = pending.partition(b"\n")
                    log.write(sanitize(raw[:4096].decode("utf-8", errors="replace")) + "\n")
                    lines += 1
                if len(pending) > 4096:
                    log.write(sanitize(pending[:4096].decode("utf-8", errors="replace")) + " [truncated]\n")
                    pending.clear()
                    lines += 1
                log.flush()
            if pending:
                log.write(sanitize(pending.decode("utf-8", errors="replace")) + "\n")
                lines += 1
        return dict(received_bytes=received, lines=lines, reached_limit=received == limit)
    finally:
        if previous is not None:
            try:
                termios.tcsetattr(descriptor, termios.TCSANOW, previous)
            except (OSError, termios.error):
                pass
        os.close(descriptor)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", type=Path, help="one detected ORCA CDC ACM terminal")
    parser.add_argument("--wait", type=float, default=120, help="seconds to wait for the USB port")
    parser.add_argument("--seconds", type=float, default=45, help="capture duration, at most 3600 seconds")
    parser.add_argument("--output", type=Path, required=True, help="new sanitized log file")
    args = parser.parse_args()
    if not 0 <= args.wait <= 3600 or not 0 < args.seconds <= 3600:
        parser.error("wait and capture durations must be bounded to one hour")
    deadline = time.monotonic() + args.wait
    while True:
        found = ports()
        if args.device is not None:
            found = [path for path in found if path.resolve() == args.device.resolve()]
        if len(found) == 1:
            break
        if len(found) > 1:
            parser.error("multiple CDC ACM ports detected, specify --device")
        if time.monotonic() >= deadline:
            parser.error("ORCA CDC ACM port unavailable, no device commands were sent")
        time.sleep(min(1, max(0, deadline - time.monotonic())))
    result = capture(found[0], args.output, args.seconds)
    print(f"Saved {result['lines']} sanitized lines to {args.output}")
    return 0 if result["lines"] else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as error:
        sys.exit(str(error))
