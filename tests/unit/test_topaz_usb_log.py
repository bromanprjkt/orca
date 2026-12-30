"""CDC ACM fixtures exercise host capture and the target's read-only snapshot."""

import os
from pathlib import Path
import pty
import select
import subprocess
import sys
import tempfile
import termios
import threading
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/validation"))
import topaz_usb_log as logs


class TopazUsbLogTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def test_only_cdc_acm_development_identity_is_enumerated(self):
        sysfs = self.folder / "sys"
        device = sysfs / "devices/usb1/1-1"
        terminal = device / "1-1:1.0/tty/ttyACM0"
        terminal.mkdir(parents=True)
        (device / "idVendor").write_text("0525\n")
        (device / "idProduct").write_text("a4a7\n")
        (device / "serial").write_text("private-unit-identifier")
        tty = sysfs / "class/tty"
        tty.mkdir(parents=True)
        (tty / "ttyACM0").symlink_to(terminal)
        self.assertEqual(logs.ports(sysfs, self.folder / "dev"), [self.folder / "dev/ttyACM0"])
        (device / "idProduct").write_text("d00d\n")
        self.assertEqual(logs.ports(sysfs), [])

    def test_sensitive_values_and_terminal_escapes_are_removed(self):
        original = "\x1b[31mserialno=private-unit IMEI:12345 token=secret AA:BB:CC:DD:EE:FF\r"
        clean = logs.sanitize(original)
        for private in ("private-unit", "12345", "secret", "AA:BB:CC:DD:EE:FF", "\x1b", "\r"):
            self.assertNotIn(private, clean)
        technical = "[0.569385] topaz-fts 1-0038: error -ENOENT: IRQ GPIO unavailable"
        self.assertEqual(logs.sanitize(technical), technical)

    def test_capture_reads_terminal_without_sending_commands(self):
        master, slave = pty.openpty()
        self.addCleanup(os.close, master)
        self.addCleanup(os.close, slave)
        device = Path(os.ttyname(slave))
        output = self.folder / "capture.log"
        ready = threading.Event()
        configure = termios.tcsetattr

        def configured(*args):
            configure(*args)
            ready.set()

        def transmit():
            if ready.wait(3):
                os.write(master, b"ORCA_USB_LOG_BEGIN\r\nserialno=private-unit\n")

        writer = threading.Thread(target=transmit)
        writer.start()
        with patch.object(termios, "tcsetattr", side_effect=configured):
            result = logs.capture(device, output, 1)
        writer.join(3)
        self.assertFalse(writer.is_alive())
        self.assertEqual(result["lines"], 2)
        self.assertEqual(output.read_text(), "ORCA_USB_LOG_BEGIN\nserialno=[redacted]\n")
        self.assertEqual(output.stat().st_mode & 0o777, 0o600)
        self.assertEqual(select.select([master], [], [], 0)[0], [])
        with self.assertRaises(FileExistsError):
            logs.capture(device, output, 0.01)

    def test_capture_rejects_files_and_unbounded_work(self):
        source = self.folder / "input"
        source.write_text("unrelated data")
        output = self.folder / "capture.log"
        with self.assertRaisesRegex(ValueError, "character terminal"):
            logs.capture(source, output, 0.1)
        self.assertFalse(output.exists())
        for duration, limit in ((0, 100), (3601, 100), (1, 0), (1, logs.LIMIT + 1)):
            with self.assertRaisesRegex(ValueError, "bounds"):
                logs.capture(source, output, duration, limit=limit)

    def test_boot_binding_failure_survives_usb_noise_and_kernel_log_rotation(self):
        source = (ROOT / "system/userdebug/usb-log.sh").read_text()
        functions = source.split('\n[ "$(id -u)"', 1)[0]
        command = functions + '\ndmesg() { cat "$ring"; }\nring=$1/ring\nusb_kernel_log "$1"\n'
        ring = self.folder / "ring"
        failure = "ORCA Topaz PON binding rejected (PON parent interrupts)"
        event = "topaz-fts 1-0038: invalid touch report (reason 2)"
        noise = "dwc3 4e00000.dwc3: remote wakeup not configured\n" * 100
        for boot in (failure + "\n", ""):
            ring.write_text(boot + "unrelated diagnostic\n" + event + "\n" + noise)
            result = subprocess.run(["sh", "-c", command, "fixture", self.folder],
                                    capture_output=True, check=True, text=True, timeout=5)
            self.assertEqual(result.stdout.count(failure), 1)
            self.assertEqual(result.stdout.count("remote wakeup"), 1)
            self.assertIn(event, result.stdout)
            self.assertNotIn("unrelated", result.stdout)

    def test_target_snapshot_selects_technical_fields_without_identifiers(self):
        sysfs, procfs, state = (self.folder / name for name in ("sys", "proc", "run"))
        fixtures = {sysfs / "class/udc/4e00000.dwc3/state": "configured\n",
                    sysfs / "class/udc/4e00000.dwc3/serial": "private-unit\n",
                    sysfs / "class/input/input0/name": "Topaz FTS\n",
                    sysfs / "class/input/input0/uniq": "private-input\n",
                    sysfs / "class/ieee80211/phy0/address": "private-radio\n",
                    sysfs / "class/bluetooth/hci0/address": "private-radio\n",
                    sysfs / "class/wwan/wwan0/serial": "private-modem\n",
                    sysfs / "class/power_supply/sm5602/capacity": "63\n",
                    sysfs / "class/power_supply/sm5602/voltage_now": "private-voltage\n",
                    sysfs / "class/power_supply/topaz-usb/online": "1\n",
                    sysfs / "class/power_supply/topaz-usb/status": "Not charging\n",
                    sysfs / "bus/i2c/devices/1-0038/stats": "irq=17 reports=16 errors=1\n",
                    sysfs / "devices/system/cpu/online": "0-7\n",
                    sysfs / "devices/system/cpu/cpufreq/policy0/scaling_driver": "qcom-cpufreq-hw\n",
                    sysfs / "devices/system/cpu/cpufreq/policy0/scaling_cur_freq": "1900800\n",
                    sysfs / "class/graphics/fb0/virtual_size": "1080,2400\n",
                    sysfs / "class/drm/renderD128/device/serial": "private-gpu\n",
                    sysfs / "kernel/debug/devices_deferred": "example-device supplier unavailable\n",
                    procfs / "sys/kernel/osrelease": "7.3.11-orca\n",
                    procfs / "self/mountinfo": ("3 2 8:19 / / rw,nodev - ext4 /dev/private-disk rw\n"
                                               "4 3 0:9 / /private-path rw - tmpfs tmpfs rw\n"),
                    state / "boot.log": "Topaz | userdebug | ext4\n",
                    state / "shell.log": "private-shell\nORCA frames: test sample\n"}
        for path, content in fixtures.items():
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content)
        for node, driver in (("4804000.ufshc", "ufshcd-qcom"), ("4807000.ufsphy", "qmp-ufs")):
            link = sysfs / "bus/platform/devices" / node / "driver"
            link.parent.mkdir(parents=True)
            link.symlink_to(sysfs / driver)
        source = (ROOT / "system/userdebug/usb-log.sh").read_text()
        function = source.split('\n[ "$(id -u)"', 1)[0]
        command = function + '\nusb_log_snapshot "$1" "$2" "$3"\n'
        result = subprocess.run(["sh", "-c", command, "fixture", sysfs, procfs, state],
                                check=True, capture_output=True, text=True, timeout=10)
        self.assertTrue(result.stdout.startswith("ORCA_USB_LOG_BEGIN\n"))
        self.assertTrue(result.stdout.endswith("ORCA_USB_LOG_END\n"))
        for expected in ("7.3.11-orca", "configured", "Topaz FTS", "irq=17", "supplier unavailable",
                         "0-7", "qcom-cpufreq-hw", "scaling_cur_freq=1900800", "1080,2400",
                         "renderD128", "ORCA frames: test sample", "root=ext4 rw",
                         "ieee80211=1", "bluetooth=1", "wwan=1", "remoteproc=0", "sm5602/capacity=63",
                         "topaz-usb/online=1", "topaz-usb/status=Not charging",
                         "4804000 ufshcd-qcom", "4807000 qmp-ufs"):
            self.assertIn(expected, result.stdout)
        self.assertNotIn("private-unit", result.stdout)
        self.assertNotIn("private-input", result.stdout)
        self.assertNotIn("private-radio", result.stdout)
        self.assertNotIn("private-modem", result.stdout)
        self.assertNotIn("private-voltage", result.stdout)
        self.assertNotIn("private-gpu", result.stdout)
        self.assertNotIn("private-shell", result.stdout)
        self.assertNotIn("private-disk", result.stdout)
        self.assertNotIn("private-path", result.stdout)
        self.assertNotIn("getty", source)
        self.assertNotIn("/bin/login", source)
