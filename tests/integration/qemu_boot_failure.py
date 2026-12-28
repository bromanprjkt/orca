"""Boot with an empty temporary Qt disk and require a visible failure before Qt starts."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile
import time

from qemu_preview_test import check_serial, qemu_preview, request


def test(bundle, output):
    env = qemu_preview.checked_environment(bundle)
    output.mkdir(parents=True)
    serial = output / "serial.log"
    with tempfile.TemporaryDirectory(prefix="orca-empty-qt-") as tmp:
        disk = Path(tmp).resolve() / "empty.sfs"
        with disk.open("xb") as file:
            file.truncate(1024 * 1024)
        cmd = qemu_preview.command(display="none", serial="file:" + str(serial))
        drive = cmd.index("-drive") + 1
        options, filename = cmd[drive].rsplit("file=", 1)
        if filename != "qt.sfs" or "readonly=on" not in options:
            raise ValueError("expected a read-only Qt disk")
        cmd[drive] = options + "file=" + str(disk).replace(",", ",,")
        with subprocess.Popen([*cmd, "-qmp", "stdio"], cwd=bundle, env=env, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True) as vm:
            try:
                request(vm, "qmp_capabilities")
                deadline = time.monotonic() + 900
                while time.monotonic() < deadline:
                    if vm.poll() is not None:
                        raise RuntimeError("QEMU exited before reporting a boot failure")
                    log = serial.read_text(errors="replace") if serial.exists() else ""
                    if "ORCA preview stopped" in log or "ORCA Qt shell loaded" in log:
                        break
                    time.sleep(1)
                else:
                    raise TimeoutError("No boot failure reported")
                time.sleep(2)  # The console write follows the serial message.
                frame = output / "failure.ppm"
                request(vm, "screendump", filename=str(frame), format="ppm")
                request(vm, "screendump", filename=str(output / "failure.png"), format="png")
                request(vm, "quit")
                if vm.wait(timeout=15) != 0:
                    raise RuntimeError("QEMU shutdown failed")
            finally:
                if vm.poll() is None:
                    vm.terminate()
    log = serial.read_text(errors="replace")
    failure = re.search(r"ORCA preview stopped: Memasang SquashFS Qt \(exit [1-9][0-9]*\)", log)
    if not failure or "ORCA boot: OpenRC: default" not in log or "ORCA Qt shell loaded" in log:
        raise ValueError("the empty disk did not fail at the expected step")
    try:
        check_serial(log)
    except ValueError as exc:
        if str(exc) != "ORCA preview stopped":
            raise
    else:
        raise ValueError("normal preview accepted a failed boot")
    header, size, peak, rgb = frame.read_bytes().split(b"\n", 3)
    if (header, size, peak) != (b"P6", b"360 640", b"255") or len(rgb) != 360 * 640 * 3:
        raise ValueError("unexpected failure screen dimensions")
    if sum(r > 150 and g < 120 and b < 120 for r, g, b in zip(rgb[::3], rgb[1::3], rgb[2::3])) < 100:
        raise ValueError("missing red failure message")
    (output / "SHA256SUMS").write_text(qemu_preview.sums(output))
    print(failure.group(), "— failure test passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    test(args.bundle.resolve(), args.output.resolve())
