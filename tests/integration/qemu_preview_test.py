"""Check the graphics console and inject pointer events in a disposable ORCA VM."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import qemu_preview


BOOT_STEPS = ("ORCA OpenRC default", "ORCA boot: OpenRC: default", "ORCA boot: Layar: 360,640",
              "ORCA boot: Input: QEMU Virtio Tablet", "ORCA boot: SquashFS Qt terpasang",
              "ORCA framebuffer 360,640", "ORCA input QEMU Virtio Tablet",
              "ORCA boot: Memulai antarmuka Qt Quick", "ORCA starting Qt Quick on linuxfb (tty1)",
              "ORCA Qt shell loaded")


def check_serial(log):
    for message in ("Failed to open tty", "ORCA preview stopped", "Kernel panic", "Out of memory",
                    "Segmentation fault", "Permission denied", "Failed to open framebuffer",
                    "Cannot create delegate", "during incubation", "QQmlApplicationEngine failed"):
        if message in log:
            raise ValueError(message)
    if "ORCA framebuffer " in log and "ORCA framebuffer 360,640" not in log:
        raise ValueError("unexpected framebuffer dimensions")
    start = 0
    for step in BOOT_STEPS:
        pos = log.find(step, start)
        if pos < 0:
            return False
        start = pos + len(step)
    return True


def request(vm, name, **args):
    vm.stdin.write(json.dumps({"execute": name, "arguments": args}) + "\n")
    vm.stdin.flush()
    for line in vm.stdout:
        result = json.loads(line)
        if "error" in result:
            raise RuntimeError(result["error"])
        if "return" in result:
            return result["return"]
    raise RuntimeError("QEMU monitor disconnected")


def gesture(vm, x, y, end):
    def move(y):
        request(vm, "input-send-event", events=[{"type": "abs", "data": {"axis": k, "value": round(v * 32767 / n)}}
                                               for k, v, n in (("x", x, 359), ("y", y, 639))])

    def button(down):
        request(vm, "input-send-event", events=[{"type": "btn", "data": {"button": "left", "down": down}}])

    move(y)
    time.sleep(0.3)
    button(True)
    time.sleep(0.3)
    if y != end:
        for step in range(1, 7):
            time.sleep(0.12)
            move(y + (end - y) * step / 6)
    # Release immediately at the destination. A pause here requests Recents on a slow guest.
    button(False)


VIEWS = ("boot", "home", "controls", "notifications-empty", "notifications", "settings", "about", "return")


def matches(name, rgb):
    def pixels(top, bottom):
        region = rgb[360*3*top:360*3*bottom]
        return zip(region[::3], region[1::3], region[2::3])

    if name in ("home", "return"):
        # Orange Alpine package icon in the dock.
        return sum(r > 225 and 65 < g < 195 and b < 125 for r, g, b in pixels(490, 605)) > 350
    if name == "boot":
        # Check the kernel line too. A desktop-sized first frame cuts off the bottom of the log.
        return (sum((r, g, b) == (6, 24, 49) for r, g, b in pixels(15, 90)) > 21000
                and sum(min(pixel) > 235 for pixel in pixels(85, 230)) > 750
                and sum(g > 196 and b > 206 and r < 155 for r, g, b in pixels(380, 445)) > 100
                and sum(b > 180 for r, g, b in pixels(475, 598)) > 400)
    if name == "controls":
        # Wait for the bottom shortcuts to replace the dock as well as the slider to appear.
        return (sum(min(pixel) > 245 for pixel in pixels(260, 289)) > 390
                and sum(abs(r - 96) < 5 and abs(g - 124) < 5 and abs(b - 152) < 5
                        for r, g, b in pixels(260, 289)) > 1700
                and sum(min(pixel) > 226 for pixel in pixels(475, 524)) > 400
                and not matches("home", rgb))
    if name in ("settings", "about"):
        light = sum(r == 237 and g == 243 and b == 251 for r, g, b in pixels(0, 92)) > 18000
        if name == "settings":
            # Teal switch for the enabled 24-hour clock.
            return light and sum(r < 14 and 118 < g < 132 and 114 < b < 129 for r, g, b in pixels(285, 430)) > 200
        return light and sum(r < 35 and g < 102 and b > 70 for r, g, b in pixels(115, 190)) > 15000
    if name in ("notifications-empty", "notifications"):
        # The centered empty message is replaced by a white notification card.
        card = sum(min(pixel) > 247 for pixel in pixels(175, 265))
        title = sum(min(pixel) > 245 for pixel in pixels(326, 377))
        return (title > 420 and card < 150) if name == "notifications-empty" else (title < 100 and card > 15000)
    raise ValueError("unknown view " + name)


def capture(vm, output, name, deadline):
    serial = output / "serial.log"
    while time.monotonic() < deadline:
        time.sleep(0.25 if name == "boot" else 1)
        if vm.poll() is not None:
            raise RuntimeError("QEMU exited before " + name)
        if not check_serial(serial.read_text(errors="replace")):
            continue
        file = output / "frame.ppm"
        request(vm, "screendump", filename=str(file), format="ppm")
        header, size, peak, rgb = file.read_bytes().split(b"\n", 3)
        if (header, size, peak) != (b"P6", b"360 640", b"255") or len(rgb) != 360 * 640 * 3:
            raise ValueError("unexpected QEMU scanout")
        if matches(name, rgb):
            request(vm, "screendump", filename=str(output / (name + ".png")), format="png")
            print(name, "OK", flush=True)
            return
    raise TimeoutError("No matching frame for " + name)


def test(bundle, output, gtk):
    env = qemu_preview.checked_environment(bundle)
    output.mkdir(parents=True)
    serial = "file:" + str(output / "serial.log")
    cmd = qemu_preview.command(serial=serial) if gtk else qemu_preview.command(display="none", serial=serial)
    started = time.monotonic()
    with subprocess.Popen([*cmd, "-qmp", "stdio"], cwd=bundle, env=env, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as vm:
        try:
            request(vm, "qmp_capabilities")
            capture(vm, output, "boot", started + 900)
            capture(vm, output, "home", time.monotonic() + 90)
            actions = ((325, 29, 29), (57, 24, 168), (180, 451, 451), (132, 210, 210),
                       (135, 191, 191), (180, 625, 470))
            for view, path in zip(VIEWS[2:], actions, strict=True):
                gesture(vm, *path)
                capture(vm, output, view, time.monotonic() + 90)
            request(vm, "quit")
            if vm.wait(timeout=15) != 0:
                raise RuntimeError("QEMU shutdown failed")
        finally:
            if vm.poll() is None:
                vm.terminate()
    if not check_serial((output / "serial.log").read_text(errors="replace")):
        raise ValueError("incomplete serial log")
    manifest = json.loads((bundle / "manifest.json").read_text())
    release = manifest["inputs"]["kernel"]["release"]
    if (output / "serial.log").read_text(errors="replace").count("Linux version " + release + " ") != 1:
        raise ValueError("unexpected kernel release or frontend restart")
    report = dict(build_id=manifest["build_id"], release=release,
                  bundle_sha256=hashlib.sha256((bundle / "SHA256SUMS").read_bytes()).hexdigest(),
                  elapsed_seconds=round(time.monotonic() - started), gtk=gtk, verification="EMULATOR_TESTED",
                  implementation="IMPLEMENTED", device="NOT_TESTED", gpu="NOT_TESTED")
    (output / "result.json").write_text(json.dumps(report, indent=2) + "\n")
    (output / "SHA256SUMS").write_text(qemu_preview.sums(output))


def verify(bundle, output, gtk):
    qemu_preview.checked_environment(bundle)
    if (output / "SHA256SUMS").read_text() != qemu_preview.sums(output):
        raise ValueError("wrong capture checksums")
    report = json.loads((output / "result.json").read_text())
    manifest = json.loads((bundle / "manifest.json").read_text())
    release = manifest["inputs"]["kernel"]["release"]
    log = (output / "serial.log").read_text(errors="replace")
    if not check_serial(log) or log.count("Linux version " + release + " ") != 1:
        raise ValueError("incomplete boot evidence")
    if (report["bundle_sha256"] != hashlib.sha256((bundle / "SHA256SUMS").read_bytes()).hexdigest() or
            report["build_id"] != manifest["build_id"] or report["release"] != release or report["gtk"] is not gtk or
            report["verification"] != "EMULATOR_TESTED" or report["gpu"] != "NOT_TESTED" or
            report["device"] != "NOT_TESTED"):
        raise ValueError("capture belongs to a different preview")
    for name in VIEWS:
        with (output / (name + ".png")).open("rb") as file:
            header = file.read(24)
        if header != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" + (360).to_bytes(4, "big") + (640).to_bytes(4, "big"):
            raise ValueError(f"wrong {name} dimensions")
    print(report["build_id"], "verified preview and", len(VIEWS), "captures")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--gtk", action="store_true")
    parser.add_argument("--verify", action="store_true", help="check earlier results without starting another VM")
    args = parser.parse_args()
    if not args.verify:
        test(args.bundle.resolve(), args.output.resolve(), args.gtk)
    verify(args.bundle.resolve(), args.output.resolve(), args.gtk)
