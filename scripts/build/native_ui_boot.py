"""Exercise the source-built native UI in a diskless ARM64 virt machine."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import select
import shutil
import signal
import socket
import subprocess
import tempfile
import time

import native_boot as boot

ROOT = boot.ROOT
WIDTH, HEIGHT = 720, 1600
SCREEN_NAMES = ("locked.ppm", "home.ppm", "calculator.ppm", "result.ppm", "settings.ppm")
TIMEOUT = 300
CAPTURE_TIMEOUT = 10


class ScreenPending(ValueError):
    """A valid screenshot does not yet show the expected guest frame."""


def require(condition, message):
    if not condition:
        raise ValueError(message)


def source_digest():
    records = {str(Path(__file__).resolve().relative_to(ROOT)): boot.digest(Path(__file__)),
               "native_boot": boot.source_digest()}
    return hashlib.sha256(json.dumps(records, sort_keys=True).encode()).hexdigest()


def arguments(config, qmp_path):
    args = boot.arguments(config)
    args[-1] = "console=ttyAMA0 rdinit=/sbin/init panic=-1 orca.native_ui_lab=1"
    # The virt kernel provides VIRTIO_MMIO and does not enable PCI. Let QEMU
    # attach these devices to the virtio-mmio transports described by its DT.
    # virtio-input requires VERSION_1, which the legacy MMIO mode omits.
    return args + ["-global", "virtio-mmio.force-legacy=false",
                   "-device", f"virtio-gpu-device,xres={WIDTH},yres={HEIGHT}",
                   "-device", "virtio-tablet-device", "-qmp", f"unix:{qmp_path},server=on,wait=off"]


def check_screen(path, application=False, *, scene=None):
    require(scene is None or scene in SCREEN_NAMES, "unknown native UI scene")
    require(path.is_file() and not path.is_symlink()
            and path.stat().st_size <= WIDTH * HEIGHT * 3 + 128, "unsafe native UI screen")
    data = path.read_bytes()
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    require(header and tuple(map(int, header.groups())) == (WIDTH, HEIGHT), "different screen geometry")
    pixels = data[header.end():]
    require(len(pixels) == WIDTH * HEIGHT * 3, "different screen byte count")
    # The corner is an opaque color from the real rendered UI. Kernel console
    # text, a blank scanout or an unrelated desktop cannot satisfy this check.
    corner = bytes((11, 16, 28) if application else (8, 20, 38))
    if pixels[:3] != corner or pixels[-3:] != corner:
        raise ScreenPending("native UI background missing (first=" + pixels[:3].hex()
                            + ", last=" + pixels[-3:].hex() + ")")
    colors = {pixels[index:index + 3] for index in range(0, len(pixels), 3 * 17)}
    if len(colors) < 3:
        raise ScreenPending("native UI screen contains no rendered controls")
    if scene is not None:
        # Lock, Home and Settings share the background. Check their different
        # control locations so a previous page cannot satisfy a later capture.
        background, blue, panel = (8, 20, 38), (40, 107, 226), (27, 43, 67)
        anchors = {
            "locked.ppm": ((48, 1074, blue), (48, 541, background)),
            "home.ppm": ((48, 541, blue), (48, 677, panel), (48, 1424, panel)),
            "settings.ppm": ((48, 541, background), (48, 1424, panel), (48, 1074, background)),
            "calculator.ppm": ((24, 541, (35, 45, 65)), (600, 541, (45, 104, 218))),
            "result.ppm": ((24, 541, (35, 45, 65)), (600, 541, (45, 104, 218))),
        }
        for x, y, expected in anchors[scene]:
            offset = (y * WIDTH + x) * 3
            if pixels[offset:offset + 3] != bytes(expected):
                raise ScreenPending("native UI controls differ for " + scene)
        if scene == "result.ppm":
            check_calculator_result(path)
    return {"sha256": boot.digest(path), "bytes": len(data), "width": WIDTH, "height": HEIGHT}


def check_calculator_result(path):
    data = path.read_bytes()
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    require(header, "missing calculator screen header")
    pixels = data[header.end():]
    scale, x, y = 5, WIDTH - 16 - 30, HEIGHT // 3 - 40
    # Expected digit 3 from the original 5x7 native font. Compare the rendered
    # result pixels as well as logs, independently of the calculator state.
    rows = (30, 1, 1, 14, 1, 1, 30)
    for row, bits in enumerate(rows):
        for column in range(5):
            expected = bytes((239, 244, 255) if bits & (1 << (4 - column)) else (11, 16, 28))
            for dy in range(scale):
                for dx in range(scale):
                    offset = ((y + row * scale + dy) * WIDTH + x + column * scale + dx) * 3
                    if pixels[offset:offset + 3] != expected:
                        raise ScreenPending("native calculator result pixels differ")


def check_transitions(screens):
    require(len({screens[name]["sha256"] for name in ("locked.ppm", "home.ppm", "settings.ppm")}) == 3,
            "native UI transition screenshots did not change")
    require(screens["calculator.ppm"]["sha256"] != screens["result.ppm"]["sha256"],
            "native calculator result frame did not change")


class VirtualMachine:
    def __init__(self, command, work, log_path, qmp_path):
        self.console = bytearray()
        self.log = log_path.open("xb")
        self.deadline = time.monotonic() + TIMEOUT
        self.vm = subprocess.Popen(command, cwd=work, stdin=subprocess.DEVNULL,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
        self.qmp_path, self.qmp, self.stream = qmp_path, None, None
        self.serial = 0

    def pump(self, seconds=0.05):
        require(time.monotonic() < self.deadline, "native graphical boot timed out")
        if select.select([self.vm.stdout], [], [], seconds)[0]:
            data = os.read(self.vm.stdout.fileno(), 16384)
            if data:
                remaining = boot.MAXIMUM_LOG - len(self.console)
                retained = data[:remaining]
                self.console.extend(retained)
                self.log.write(retained)
                self.log.flush()
                require(len(retained) == len(data), "native graphical console exceeds limit")
        require(self.vm.poll() is None, "native graphical VM exited unexpectedly")
        text = self.console.decode("utf-8", errors="replace")
        failure = re.search(r"Kernel panic|Oops:|BUG:|ORCA_NATIVE_\w+_FAILED"
                            r"(?: stage=[a-z][a-z0-9_-]{0,31}\b)?", text)
        if failure is not None:
            raise ValueError("native graphical guest reported failure (" + failure[0] + ")")

    def wait(self, marker, after=0):
        while marker.encode() not in self.console[after:].replace(b"\r", b""):
            try:
                self.pump()
            except ValueError as error:
                if str(error) == "native graphical boot timed out":
                    raise ValueError("native graphical boot timed out waiting for " + marker[:160]) from error
                raise
        return len(self.console)

    def connect(self):
        while not self.qmp_path.exists():
            self.pump()
        self.qmp = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.qmp.settimeout(10)
        self.qmp.connect(str(self.qmp_path))
        self.stream = self.qmp.makefile("rb")
        require("QMP" in self.message(), "different QMP greeting")
        self.command("qmp_capabilities")

    def message(self):
        data = self.stream.readline(65537)
        require(data.endswith(b"\n") and len(data) <= 65536, "invalid QMP record")
        return json.loads(data)

    def command(self, name, arguments=None):
        self.serial += 1
        request = {"execute": name, "id": self.serial}
        if arguments is not None:
            request["arguments"] = arguments
        self.qmp.sendall(json.dumps(request).encode() + b"\n")
        for _ in range(64):
            response = self.message()
            if response.get("id") == self.serial:
                require("return" in response, "QMP command rejected " + name)
                return response["return"]
        raise ValueError("excessive QMP events")

    def tap(self, x, y):
        require(0 <= x < WIDTH and 0 <= y < HEIGHT, "touch outside screen")
        position = [{"type": "abs", "data": {"axis": axis, "value": value}}
                    for axis, value in (("x", x * 32767 // (WIDTH - 1)),
                                        ("y", y * 32767 // (HEIGHT - 1)))]
        self.command("input-send-event", {"events": position + [
            {"type": "btn", "data": {"down": True, "button": "left"}}]})
        for _ in range(3):
            self.pump()
        self.command("input-send-event", {"events": [
            {"type": "btn", "data": {"down": False, "button": "left"}}]})

    def screenshot(self, path, application=False):
        require(path.name in SCREEN_NAMES, "unknown native UI capture")
        deadline = min(self.deadline, time.monotonic() + CAPTURE_TIMEOUT)
        pending = ScreenPending("no frame captured")
        # Present acknowledgements precede fbdev deferred I/O and virtio GPU
        # transfers. Serial readability also makes pump() return early. Wait
        # for the actual pixels, while retaining all VM and screenshot checks.
        while time.monotonic() < deadline:
            self.pump(0)
            self.command("screendump", {"filename": str(path)})
            try:
                return check_screen(path, application, scene=path.name)
            except ScreenPending as error:
                pending = error
            next_capture = min(deadline, time.monotonic() + 0.1)
            while (remaining := next_capture - time.monotonic()) > 0:
                self.pump(min(remaining, 0.05))
        raise ValueError("native UI capture timed out for " + path.name + " (" + str(pending) + ")") from pending

    def close(self):
        if self.vm.poll() is None:
            os.killpg(self.vm.pid, signal.SIGTERM)
            try:
                self.vm.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(self.vm.pid, signal.SIGKILL)
                self.vm.wait(timeout=5)
        if self.stream is not None:
            self.stream.close()
        if self.qmp is not None:
            self.qmp.close()
        self.log.close()


def exercise(vm, output, release):
    vm.connect()
    vm.wait("ORCA_NATIVE_DEFAULT_READY kernel=" + release)
    vm.wait("ORCA_NATIVE_SYSTEM_UI frame=locked")
    screens = {"locked.ppm": vm.screenshot(output / "locked.ppm")}
    offset = len(vm.console)
    vm.tap(360, HEIGHT * 2 // 3 + 52)
    vm.wait("ORCA_NATIVE_SYSTEM_UI frame=home", offset)
    screens["home.ppm"] = vm.screenshot(output / "home.ppm")
    offset = len(vm.console)
    vm.tap(360, HEIGHT // 3 + 52)
    vm.wait("ORCA_NATIVE_APP_READY id=org.orca.calculator", offset)
    screens["calculator.ppm"] = vm.screenshot(output / "calculator.ppm", True)
    # Positions derive from the native calculator's four-column, five-row grid.
    cell_width = (WIDTH - 32 - 3 * 8) // 4
    top = HEIGHT // 3
    cell_height = (HEIGHT - top - 32 - 4 * 8) // 5
    for key, expected in ((12, "1"), (15, "1"), (13, "2"), (19, "3")):
        offset = len(vm.console)
        vm.tap(16 + key % 4 * (cell_width + 8) + cell_width // 2,
               top + key // 4 * (cell_height + 8) + cell_height // 2)
        vm.wait("ORCA_NATIVE_CALCULATOR value=" + expected + "\n", offset)
    screens["result.ppm"] = vm.screenshot(output / "result.ppm", True)
    offset = len(vm.console)
    vm.tap(360, HEIGHT - 5)
    vm.wait("ORCA_NATIVE_SYSTEM_UI frame=home", offset)
    offset = len(vm.console)
    vm.tap(360, HEIGHT // 3 + 136 + 52)
    vm.wait("ORCA_NATIVE_SYSTEM_UI frame=settings", offset)
    screens["settings.ppm"] = vm.screenshot(output / "settings.ppm")
    check_transitions(screens)
    check_calculator_result(output / "result.ppm")
    return screens


def verify(base, kernel, output):
    required = {"manifest.json", "SHA256SUMS", "console.log", *SCREEN_NAMES}
    require(output.is_dir() and not output.is_symlink()
            and {path.name for path in output.iterdir()} == required, "different native UI artifact set")
    require(all(path.is_file() and not path.is_symlink() and path.stat().st_size <= 4 * 1024 * 1024
                for path in output.iterdir()), "unsafe native UI artifact")
    require((output / "SHA256SUMS").read_text() == boot.checksums(output), "native UI checksum mismatch")
    report = json.loads((output / "manifest.json").read_text())
    inputs = boot.checked_inputs(base, kernel)
    require(report["project"] == "ORCA" and report["verification"] == "EMULATOR_TESTED"
            and report["device"] == "NOT_TESTED" and report["native_ui"] is True
            and report["source_sha256"] == source_digest() and report["inputs"] == inputs
            and report["hardware_acceleration"] is False and report["root_lab_apps"] is True,
            "different native UI verification status")
    console = (output / "console.log").read_bytes()
    boot.check_console(console, inputs["release"], graphical=True)
    boot.qemu_host.check_evidence(report["qemu"])
    for marker in (b"ORCA_NATIVE_SYSTEM_UI frame=locked", b"ORCA_NATIVE_SYSTEM_UI frame=home",
                   b"ORCA_NATIVE_APP_READY id=org.orca.calculator", b"ORCA_NATIVE_CALCULATOR value=3",
                   b"ORCA_NATIVE_SYSTEM_UI frame=settings"):
        require(marker in console, "missing native UI console evidence")
    for name in SCREEN_NAMES:
        require(report["screens"][name] == check_screen(output / name, name in ("calculator.ppm", "result.ppm"),
                                                      scene=name),
                "different native UI screen evidence")
    check_transitions(report["screens"])
    check_calculator_result(output / "result.ppm")
    return report


def run(base, kernel, output, cache=None):
    require(os.geteuid() != 0 and not output.exists(), "use a new output directory as a regular user")
    output.mkdir(parents=True)
    inputs, vm = {}, None
    try:
        config = boot.configuration()
        inputs = boot.checked_inputs(base, kernel)
        require(boot.native_base.verify(base)["native_components"] is True, "native UI components required")
        with tempfile.TemporaryDirectory(prefix="orca-native-ui-vm-") as temporary:
            work = Path(temporary)
            command, version = boot.qemu_host.prepare(work, cache)
            qemu_evidence = boot.qemu_host.evidence(command, version)
            shutil.copyfile(kernel / "Image", work / "Image")
            shutil.copyfile(base / "rootfs.cpio.gz", work / "rootfs.cpio.gz")
            args = arguments(config, work / "qmp.sock")
            vm = VirtualMachine(command + args, work, output / "console.log", work / "qmp.sock")
            try:
                screens = exercise(vm, output.resolve(), inputs["release"])
            finally:
                vm.close()
            require(boot.checked_inputs(base, kernel) == inputs, "native UI inputs changed")
            report = {"project": "ORCA", "verification": "EMULATOR_TESTED", "device": "NOT_TESTED",
                      "native_ui": True, "hardware_acceleration": False, "root_lab_apps": True,
                      "source_sha256": source_digest(), "inputs": inputs, "qemu": qemu_evidence,
                      "screens": screens, "stop": "host-signal", "guest_network": False, "guest_disks": False}
            (output / "manifest.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
            (output / "SHA256SUMS").write_text(boot.checksums(output))
        verify(base, kernel, output)
    except BaseException as error:
        (output / "failure.json").write_text(json.dumps(
            {"verification": "FAILED", "type": type(error).__name__, "message": str(error)[:1000],
             "inputs": inputs}, indent=2) + "\n")
        raise
    print("Native UI and calculator passed ARM64 VM input/display tests. Topaz and GPU remain untested.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("kernel", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--qemu-cache", type=Path)
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.verify:
        verify(args.base, args.kernel, args.output)
        print("Native UI artifacts verified. Physical hardware remains untested.")
    else:
        run(args.base, args.kernel, args.output, args.qemu_cache)
