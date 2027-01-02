"""CDC ACM fixtures exercise host capture and the target's read-only snapshot."""

import os
from pathlib import Path
import pty
import select
import shlex
import signal
import subprocess
import sys
import tempfile
import termios
import threading
import time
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

    @staticmethod
    def target_functions():
        source = (ROOT / "system/native/usb-log.sh").read_text()
        return source.split('\n[ "$(id -u)"', 1)[0]

    def hardware_snapshot(self, sysfs, state):
        command = self.target_functions() + '\nusb_hardware_snapshot "$1" "$2"\n'
        result = subprocess.run(["sh", "-c", command, "fixture", sysfs, state],
                                check=True, capture_output=True, text=True, timeout=5)
        return result.stdout

    def power_snapshot(self, sysfs):
        command = self.target_functions() + '\nusb_power_snapshot "$1"\n'
        return subprocess.run(["sh", "-c", command, "fixture", sysfs], check=True,
                              capture_output=True, text=True, timeout=5).stdout

    def gpu_snapshot(self, sysfs):
        command = self.target_functions() + '\nusb_gpu_snapshot "$1"\n'
        return subprocess.run(["sh", "-c", command, "fixture", sysfs], check=True,
                              capture_output=True, text=True, timeout=5).stdout

    def test_gpu_snapshot_only_reads_the_bound_adreno_at_the_board_address(self):
        sysfs = self.folder / "sys"
        sysfs.mkdir()
        self.assertIn("gpu_binding=absent\n", self.gpu_snapshot(sysfs))
        gpu = sysfs / "bus/platform/devices/5900000.private-gpu"
        gpu.mkdir(parents=True)
        self.assertIn("gpu_binding=unbound\n", self.gpu_snapshot(sysfs))
        driver = sysfs / "drivers/adreno"
        driver.mkdir(parents=True)
        (gpu / "driver").symlink_to(driver)
        (gpu / "power").mkdir()
        (gpu / "power/runtime_status").write_text("active\n")
        freq = gpu / "devfreq/private-unit"
        freq.mkdir(parents=True)
        for name, value in {"cur_freq": "320000000", "min_freq": "320000000",
                            "max_freq": "1260000000", "governor": "simple_ondemand"}.items():
            (freq / name).write_text(value + "\n")
        os.mkfifo(freq / "trans_stat")
        other = sysfs / "bus/platform/devices/5910000.other-gpu/devfreq/private"
        other.mkdir(parents=True)
        os.mkfifo(other / "cur_freq")
        snapshot = self.gpu_snapshot(sysfs)
        for expected in ("gpu_binding=bound", "gpu_runtime=active", "gpu_devfreq=available",
                         "gpu_cur_freq_hz=320000000", "gpu_max_freq_hz=1260000000",
                         "gpu_governor=simple_ondemand"):
            self.assertIn(expected + "\n", snapshot)
        self.assertNotIn("private", snapshot)

    def test_gpu_snapshot_rejects_ambiguous_devices_and_non_numeric_attributes(self):
        sysfs = self.folder / "sys"
        gpu = sysfs / "bus/platform/devices/5900000.gpu"
        gpu.mkdir(parents=True)
        driver = sysfs / "drivers/adreno"
        driver.mkdir(parents=True)
        (gpu / "driver").symlink_to(driver)
        (gpu / "power").mkdir()
        (gpu / "power/runtime_status").write_text("private-runtime\n")
        self.assertIn("gpu_devfreq=absent\n", self.gpu_snapshot(sysfs))
        freq = gpu / "devfreq/private"
        freq.mkdir(parents=True)
        for name, value in {"cur_freq": "-1", "min_freq": "320000000\nprivate",
                            "max_freq": "12345678901", "governor": "private-governor"}.items():
            (freq / name).write_text(value + "\n")
        snapshot = self.gpu_snapshot(sysfs)
        self.assertIn("gpu_runtime=unknown\n", snapshot)
        self.assertIn("gpu_governor=unknown\n", snapshot)
        self.assertNotIn("_hz=", snapshot)
        self.assertNotIn("private", snapshot)
        (gpu / "devfreq/second").mkdir()
        self.assertIn("gpu_devfreq=ambiguous\n", self.gpu_snapshot(sysfs))
        (sysfs / "bus/platform/devices/5900000.second").mkdir()
        snapshot = self.gpu_snapshot(sysfs)
        self.assertIn("gpu_binding=ambiguous\n", snapshot)
        self.assertNotIn("gpu_devfreq=", snapshot)

    def test_power_snapshot_distinguishes_absent_unbound_and_failed_readings(self):
        sysfs = self.folder / "sys"
        sysfs.mkdir()
        absent = self.power_snapshot(sysfs)
        for expected in ("power_supplies=0", "binding_power_i2c=absent",
                         "binding_power_gauge=absent", "binding_power_charger=absent",
                         "sm5602/capacity_state=absent", "topaz-usb/status_state=absent"):
            self.assertIn(expected + "\n", absent)
        bus = sysfs / "bus/platform/devices/4a84000.i2c"
        gauge = bus / "i2c-7/7-0071"
        charger = bus / "i2c-7/7-006a"
        gauge.mkdir(parents=True)
        charger.mkdir()
        for node in (bus, gauge):
            (node / "driver").symlink_to(sysfs / "private-driver")
        pack = sysfs / "class/power_supply/sm5602"
        pack.mkdir(parents=True)
        (pack / "capacity").write_text("")
        (pack / "voltage_now").write_text("private-voltage\n")
        (pack / "cycle_count").write_text("65536\n")
        usb = sysfs / "class/power_supply/topaz-usb"
        usb.mkdir()
        (usb / "online").write_text("2\n")
        (usb / "status").write_text("private-status\n")
        # The same address on a different board bus must never supply this status.
        other = sysfs / "bus/platform/devices/4a88000.i2c/i2c-1/1-006a"
        other.mkdir(parents=True)
        (other / "driver").symlink_to(sysfs / "private-driver")
        snapshot = self.power_snapshot(sysfs)
        for expected in ("power_supplies=2", "binding_power_i2c=bound",
                         "binding_power_gauge=bound", "binding_power_charger=unbound",
                         "sm5602/capacity_state=unreadable", "sm5602/voltage_now_state=unreadable",
                         "sm5602/cycle_count_state=unreadable", "topaz-usb/online_state=unreadable",
                         "topaz-usb/status_state=unreadable"):
            self.assertIn(expected + "\n", snapshot)
        self.assertNotIn("private", snapshot)

    def test_power_snapshot_reads_only_allowed_measurements_and_limits_clients(self):
        sysfs = self.folder / "sys"
        values = {"sm5602/capacity": "63", "sm5602/voltage_now": "4100000",
                  "sm5602/cycle_count": "120", "topaz-usb/online": "1",
                  "topaz-usb/status": "Charging"}
        for field, value in values.items():
            path = sysfs / "class/power_supply" / field
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(value + "\n")
        os.mkfifo(sysfs / "class/power_supply/sm5602/serial_number")
        for index in range(20):
            (sysfs / f"bus/platform/devices/4a84000.i2c/i2c-{index}/{index}-0071").mkdir(parents=True)
        snapshot = self.power_snapshot(sysfs)
        for field, value in values.items():
            self.assertIn(f"{field}={value}\n", snapshot)
        self.assertIn("binding_power_gauge=ambiguous\n", snapshot)
        self.assertNotIn("serial", snapshot)
        self.assertLess(len(snapshot), 1024)

    def test_hardware_snapshot_reports_absent_subsystems(self):
        sysfs, state = self.folder / "sys", self.folder / "state"
        sysfs.mkdir()
        state.mkdir()
        snapshot = self.hardware_snapshot(sysfs, state)
        for name in ("ieee80211", "bluetooth", "wwan", "remoteproc", "rpmsg", "soundwire",
                     "thermal_zones", "iio_devices", "sound_cards", "sound_control_devices"):
            self.assertIn(f"{name}=0\n{name}_driver_bound=0\n{name}_limited=0\n", snapshot)
        self.assertIn("binding_spmi=absent\n", snapshot)
        self.assertIn("binding_adsp=absent\n", snapshot)
        self.assertIn("binding_wlan=absent\n", snapshot)
        self.assertIn("binding_bluetooth_uart=absent\n", snapshot)
        self.assertIn("wlan_qmi_lookup=unknown\n", snapshot)
        self.assertIn("wlan_fw_ready=unknown\n", snapshot)
        self.assertIn("hardware_firmware_errors=unknown\n", snapshot)
        self.assertNotIn("_millidegrees=", snapshot)

    def test_hardware_snapshot_exposes_only_bounded_technical_status(self):
        sysfs, state = self.folder / "sys", self.folder / "state"
        state.mkdir()

        def write(path, text):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)

        def bind(node, driver):
            target = sysfs / "drivers" / driver
            target.mkdir(parents=True, exist_ok=True)
            link = node / "device/driver"
            link.parent.mkdir(parents=True, exist_ok=True)
            link.symlink_to(target)

        bind(sysfs / "class/ieee80211/private-radio", "private-wifi-driver")
        bind(sysfs / "class/bluetooth/private-controller", "private-bt-driver")
        bind(sysfs / "class/remoteproc/remoteproc0", "private-adsp-driver")
        write(sysfs / "class/remoteproc/remoteproc0/state", "running\n")
        write(sysfs / "class/remoteproc/remoteproc0/firmware", "/private-unit/firmware.mdt\n")
        write(sysfs / "class/remoteproc/remoteproc1/state", "private-unit\n")
        bind(sysfs / "bus/rpmsg/devices/private-service", "private-rpmsg-driver")
        bind(sysfs / "bus/soundwire/devices/private-codec", "private-codec-driver")
        bind(sysfs / "class/thermal/thermal_zone0", "qcom-spmi-temp-alarm")
        write(sysfs / "class/thermal/thermal_zone0/temp", "42000\n")
        write(sysfs / "class/thermal/thermal_zone0/type", "private-zone\n")
        bind(sysfs / "class/thermal/thermal_zone1", "private-thermal-driver")
        os.mkfifo(sysfs / "class/thermal/thermal_zone1/temp")
        bind(sysfs / "class/thermal/thermal_zone2", "qcom-tsens")
        write(sysfs / "class/thermal/thermal_zone2/temp", "40000\nprivate-temperature\n")
        bind(sysfs / "class/thermal/thermal_zone3", "qcom-tsens")
        write(sysfs / "class/thermal/thermal_zone3/temp", "-1000\n")
        bind(sysfs / "bus/iio/devices/iio:device0", "qcom-spmi-adc5")
        os.mkfifo(sysfs / "bus/iio/devices/iio:device0/in_temp_die_temp_input")
        write(sysfs / "bus/iio/devices/iio:device0/name", "private-adc\n")
        bind(sysfs / "class/sound/card0", "private-audio-driver")
        write(sysfs / "class/sound/card0/id", "private-card\n")
        (sysfs / "class/sound/controlC0").mkdir()
        for address in ("1c40000", "ab00000", "c800000"):
            node = sysfs / "bus/platform/devices" / (address + ".private-device")
            node.mkdir(parents=True)
            (node / "driver").symlink_to(sysfs / "drivers/private-driver")
        (sysfs / "bus/platform/devices/6080000.private-modem").mkdir()
        (sysfs / "bus/platform/devices/4a8c000.private-uart").mkdir()
        write(state / "kernel-debug.log", "hardware_wifi_errors=2\nhardware_audio_errors=17\n"
              "hardware_firmware_errors=3\n/private-unit/firmware.mdt\n"
              "hardware_probe=remoteproc reason=clock errno=-22\n"
              "hardware_probe=wifi reason=private-unit errno=-19\n"
              "hardware_probe=bluetooth reason=firmware errno=private-unit\n"
              "wlan_qmi_lookup=observed\nwlan_fw_ready=private-unit\n")
        snapshot = self.hardware_snapshot(sysfs, state)
        for expected in ("ieee80211_driver_bound=1", "bluetooth_driver_bound=1", "remoteproc=2",
                         "remoteproc0_state=running", "remoteproc1_state=unknown", "rpmsg_driver_bound=1",
                         "soundwire_driver_bound=1", "thermal_zones=4", "thermal0_millidegrees=42000",
                         "thermal3_millidegrees=-1000", "iio_devices=1", "iio_devices_driver_bound=1",
                         "sound_cards=1", "sound_cards_driver_bound=1", "sound_control_devices=1",
                         "binding_spmi=bound", "binding_adsp=bound", "binding_modem=unbound",
                         "binding_wlan=bound", "binding_bluetooth_uart=unbound",
                         "wlan_qmi_lookup=observed", "wlan_fw_ready=unknown",
                         "binding_cdsp=absent", "hardware_wifi_errors=2", "hardware_audio_errors=unknown",
                         "hardware_firmware_errors=3",
                         "hardware_probe=remoteproc reason=clock errno=-22"):
            self.assertIn(expected + "\n", snapshot)
        self.assertNotIn("thermal1_millidegrees", snapshot)
        self.assertNotIn("thermal2_millidegrees", snapshot)
        self.assertNotIn("private", snapshot)
        self.assertLess(len(snapshot), 4096)

    def test_radio_events_only_report_fixed_driver_readiness_messages(self):
        command = self.target_functions() + "\nusb_radio_events\n"

        def events(messages):
            return subprocess.run(["sh", "-c", command], input=messages, check=True,
                                  capture_output=True, text=True, timeout=5).stdout

        empty = "wlan_qmi_lookup=unknown\nwlan_fw_ready=unknown\n"
        self.assertEqual(events(""), empty)
        self.assertEqual(events(
            "ath10k_snoc c900000.private: ORCA WLAN probe complete, QMI WLFW lookup active\n"
            "ath10k_snoc c800000.private: ORCA WLAN firmware ready, core registration queued private-unit\n"
            "private-unit wlan_qmi_lookup=observed\n"), empty)
        lookup = "[   2.000000] ath10k_snoc c800000.private-device: ORCA WLAN probe complete, QMI WLFW lookup active\n"
        ready = "[   3.000000] ath10k_snoc c800000.private-device: ORCA WLAN firmware ready, core registration queued\n"
        self.assertEqual(events(lookup), "wlan_qmi_lookup=observed\nwlan_fw_ready=unknown\n")
        self.assertEqual(events((lookup + ready) * 100),
                         "wlan_qmi_lookup=observed\nwlan_fw_ready=observed\n")

    def test_hardware_snapshot_limits_each_sysfs_collection(self):
        sysfs, state = self.folder / "sys", self.folder / "state"
        state.mkdir()
        for index in range(20):
            for path in (f"class/remoteproc/remoteproc{index}", f"class/thermal/thermal_zone{index}",
                         f"bus/iio/devices/iio:device{index}", f"class/sound/card{index}"):
                node = sysfs / path
                node.mkdir(parents=True)
                if "remoteproc" in path:
                    (node / "state").write_text("offline\n")
        snapshot = self.hardware_snapshot(sysfs, state)
        for name in ("remoteproc", "thermal_zones", "iio_devices", "sound_cards"):
            self.assertIn(f"{name}=16\n", snapshot)
            self.assertIn(f"{name}_limited=1\n", snapshot)
        self.assertEqual(snapshot.count("_state=offline\n"), 16)
        self.assertNotIn("remoteproc16_state", snapshot)
        self.assertLess(len(snapshot), 4096)

    def test_kernel_hardware_errors_are_counted_without_forwarding_messages(self):
        messages = ("qcom-spmi-adc5: error private-unit\nq6afe: deferred probe pending\n"
                    "Bluetooth: hci0: firmware error AA:BB:CC:DD:EE:FF\n"
                    "remoteproc remoteproc0: failed /private-unit/modem.mdt\n"
                    "remoteproc remoteproc0: processor is running\n"
                    + "ath10k_snoc: firmware load failed /private-unit/wlan.bin\n" * 25)
        result = subprocess.run(["sh", "-c", self.target_functions() + "\nusb_hardware_errors\n"],
                                input=messages, check=True, capture_output=True, text=True, timeout=5)
        lines = result.stdout.splitlines()
        self.assertEqual(len(lines), 6)
        for line in lines:
            self.assertRegex(line, r"^hardware_(thermal|audio|wifi|bluetooth|remoteproc|firmware)_errors=\d+$")
        self.assertIn("hardware_thermal_errors=1", lines)
        self.assertIn("hardware_audio_errors=1", lines)
        self.assertIn("hardware_bluetooth_errors=1", lines)
        self.assertIn("hardware_remoteproc_errors=1", lines)
        self.assertIn("hardware_wifi_errors=16", lines)
        self.assertIn("hardware_firmware_errors=16", lines)
        self.assertNotIn("private", result.stdout)
        self.assertNotIn("AA:BB", result.stdout)
        empty = subprocess.run(["sh", "-c", self.target_functions() + "\nusb_hardware_errors\n"],
                               input="", check=True, capture_output=True, text=True, timeout=5)
        self.assertEqual(empty.stdout.count("_errors=unknown\n"), 6)

    def test_protocol_starts_while_snapshot_worker_is_blocked(self):
        daemon = self.folder / "usb-debug"
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                        ROOT / "system/debug/usb-debug.c", "-o", daemon], check=True, timeout=30)
        state = self.folder / "state"
        state.mkdir()
        requests, blocked = self.folder / "requests", self.folder / "blocked"
        os.mkfifo(requests)
        os.mkfifo(blocked)
        descriptor = os.open(requests, os.O_RDWR | os.O_NONBLOCK)
        self.addCleanup(os.close, descriptor)
        wrapper = self.folder / "daemon-wrapper"
        starts, refreshes = self.folder / "starts", self.folder / "refreshes"
        ticks = self.folder / "ticks"
        wrapper.write_text("#!/bin/sh\nprintf 'started\\n' >> " + shlex.quote(str(starts))
                           + "\nexec " + shlex.quote(str(daemon)) + " --stdio --state "
                           + shlex.quote(str(state / "debug")) + " < " + shlex.quote(str(requests)) + "\n")
        wrapper.chmod(0o700)
        command = self.target_functions() + '\nwrite_debug_files() { exit 42; }\n'
        command += 'refresh_log=$3\nblocked_read=$4\n'
        command += 'write_status() { printf "refresh\\n" >> "$refresh_log"; cat "$blocked_read"; }\n'
        command += 'tick_log=$5\nsleep() { printf "tick\\n" >> "$tick_log"; command sleep 0.03; }\n'
        command += 'usb_debug_service "$1" "$2"\n'
        process = subprocess.Popen(["sh", "-c", command, "fixture", state, wrapper, refreshes, blocked, ticks],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        try:
            os.write(descriptor, b"ORCA_DEBUG/1 1 HELLO\nORCA_DEBUG/1 2 SNAPSHOT\n")
            deadline = time.monotonic() + 5
            response = ""
            while time.monotonic() < deadline:
                if (state / "usb-debug-service.log").exists():
                    response = (state / "usb-debug-service.log").read_text()
                if ("ORCA_DEBUG/1 2 UNAVAILABLE" in response and refreshes.exists()
                        and ticks.exists() and len(ticks.read_text().splitlines()) >= 4):
                    break
                time.sleep(0.02)
            self.assertIn("ORCA_DEBUG/1 1 OK", response)
            self.assertIn('"project":"ORCA"', response)
            self.assertIn("ORCA_DEBUG/1 2 UNAVAILABLE", response)
            self.assertTrue(refreshes.exists())
            self.assertFalse((state / "debug/snapshot").exists())
            self.assertEqual(starts.read_text().splitlines(), ["started"])
            self.assertEqual(refreshes.read_text().splitlines(), ["refresh"])
            self.assertIsNone(process.poll())
        finally:
            os.killpg(process.pid, signal.SIGTERM)
            process.wait(timeout=5)

    def test_native_debug_entrypoint_responds_before_blocked_initial_snapshot(self):
        daemon = self.folder / 'usb-debug'
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2',
                        ROOT / 'system/debug/usb-debug.c', '-o', daemon], check=True, timeout=30)
        state, requests, blocked = self.folder / 'state', self.folder / 'requests', self.folder / 'blocked'
        os.mkfifo(requests)
        os.mkfifo(blocked)
        descriptor = os.open(requests, os.O_RDWR | os.O_NONBLOCK)
        self.addCleanup(os.close, descriptor)
        wrapper = self.folder / 'daemon-wrapper'
        wrapper.write_text('#!/bin/sh\nexec ' + shlex.quote(str(daemon)) + ' --stdio --state '
                           + shlex.quote(str(state / 'debug')) + ' < ' + shlex.quote(str(requests)) + '\n')
        wrapper.chmod(0o700)
        body = (ROOT / 'system/native/topaz-debug.sh').read_text().split(
            '# Normal init checks the UFS root before OpenRC. Failure mode keeps it read-only.\n', 1)[1]
        body = body.replace('/run/orca', str(state)).replace('/usr/libexec/orca/usb-debug', str(wrapper))
        command = self.target_functions() + '\nboot_failure=identity\nblocked=$1\n'
        command += 'usb_kernel_log() { cat "$blocked"; }\n' + body
        process = subprocess.Popen(['sh', '-c', command, 'fixture', blocked],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        try:
            os.write(descriptor, b'ORCA_DEBUG/1 1 HELLO\nORCA_DEBUG/1 2 SNAPSHOT\n')
            deadline = time.monotonic() + 5
            response = ''
            while time.monotonic() < deadline:
                if (state / 'usb-debug-service.log').exists():
                    response = (state / 'usb-debug-service.log').read_text()
                if 'ORCA_DEBUG/1 2 UNAVAILABLE' in response:
                    break
                time.sleep(0.02)
            self.assertIn('ORCA_DEBUG/1 1 OK', response)
            self.assertIn('ORCA_DEBUG/1 2 UNAVAILABLE', response)
            self.assertFalse((state / 'debug/snapshot').exists())
            self.assertIn('ORCA_NATIVE_TOPAZ_INIT_FAILED stage=identity', (state / 'boot.log').read_text())
            self.assertIsNone(process.poll())
        finally:
            os.killpg(process.pid, signal.SIGTERM)
            process.wait(timeout=5)

    def test_native_renderer_and_fallback_are_available_in_usb_frames(self):
        state = self.folder / 'state'
        (state / 'debug').mkdir(parents=True)
        openrc = self.folder / 'openrc'
        (openrc / 'started').mkdir(parents=True)
        (openrc / 'failed').mkdir()
        (openrc / 'started/orca-native-debug').touch()
        (openrc / 'failed/orca-topaz').touch()
        (state / 'gpu-firmware.state').write_text('private-firmware-state\n')
        (state / 'radio.log').write_text('private-radio-information\n'
                                         'ORCA_NATIVE_RADIO_START stage=firmware\n')
        session = self.folder / 'session.log'
        renderer = 'ORCA_NATIVE_RENDERER backend=adreno-dmabuf renderer=FD610 app_raster=cpu'
        fallback = 'ORCA_NATIVE_GPU_FALLBACK stage=gpu-completion errno=110 backend=fbdev'
        session.write_text('private-unrelated-line\n' + renderer + '\n' + fallback + '\n')
        script = (ROOT / 'system/native/topaz-debug.sh').read_text()
        body = 'write_status() {' + script.split('write_status() {', 1)[1].split(
            '# Start the protocol before the snapshot worker', 1)[0]
        body = body.replace('/run/orca-native-ui.log', str(session)).replace('/run/orca', str(state))
        body = body.replace('/run/openrc', str(openrc))
        body = body.replace('/sys/class/input', str(self.folder / 'no-input'))
        functions = '\n'.join(name + '() { printf "fixture\\n"; }' for name in (
            'usb_kernel_log', 'usb_device_status', 'usb_log_snapshot'))
        subprocess.run(['sh', '-eu', '-c', functions + '\nboot_failure=\n' + body
                        + '\nwrite_status\nwrite_debug_files\n'],
                       check=True, capture_output=True, text=True, timeout=5)
        for path in (state / 'native.log', state / 'debug/frames'):
            self.assertIn(renderer, path.read_text())
            self.assertIn(fallback, path.read_text())
            self.assertNotIn('private-unrelated-line', path.read_text())
        for path in (state / 'native.log', state / 'debug/status'):
            text = path.read_text()
            self.assertIn('ORCA_NATIVE_SERVICE name=orca-native-debug state=started\n', text)
            self.assertIn('ORCA_NATIVE_SERVICE name=orca-topaz state=failed\n', text)
            self.assertIn('ORCA_NATIVE_FIRMWARE name=gpu state=unknown\n', text)
            self.assertIn('ORCA_NATIVE_RADIO_START stage=firmware\n', text)
            self.assertNotIn('private', text)

    def test_thermal_zone_cooling_failure_is_visible(self):
        message = "thermal thermal_zone4: binding cdev cpufreq-cpu0 to trip 0 failed: -22"
        for function, expected in (("usb_hardware_errors", "hardware_thermal_errors=1"),
                                   ("usb_hardware_failures",
                                    "hardware_probe=thermal reason=other errno=-22")):
            result = subprocess.run(["sh", "-c", self.target_functions() + chr(10) + function],
                                    input=message + chr(10), check=True, capture_output=True,
                                    text=True, timeout=5)
            self.assertIn(expected + chr(10), result.stdout)

    def test_adapter_rejections_are_counted_as_hardware_failures(self):
        messages = ('ORCA Topaz modem binding rejected (modem RPM suppliers)\n'
                    'ORCA Topaz Bluetooth binding rejected (Bluetooth shared L9 constraints)\n'
                    'ORCA Topaz audio ADSP binding rejected (ADSP reservation)\n')
        result = subprocess.run(['sh', '-c', self.target_functions() + '\nusb_hardware_errors'],
                                input=messages, check=True, capture_output=True, text=True, timeout=5)
        for kind in ('remoteproc', 'bluetooth', 'audio'):
            self.assertIn('hardware_' + kind + '_errors=1\n', result.stdout)

    def test_probe_failures_preserve_reasons_and_errno_without_private_text(self):
        messages = (
            "remoteproc remoteproc0: error -2: Direct firmware load for /private-unit/modem.mdt failed\n"
            "qcom_q6v5_pas 6080000.remoteproc: failed to get clock: -22\n"
            "ath10k_snoc: error -517: supplier regulator unavailable AA:BB:CC:DD:EE:FF\n"
            "Bluetooth: hci0: firmware download failed serialno=private-unit\n"
            "q6afe: power domain attach failed: -19\n"
            "tsens: timeout reading private-calibration\n"
            "remoteproc remoteproc0: processor is running\n"
        )
        command = self.target_functions() + "\nusb_hardware_failures\n"
        result = subprocess.run(["sh", "-c", command], input=messages, check=True,
                                capture_output=True, text=True, timeout=5)
        for expected in (
            "hardware_probe=remoteproc reason=firmware errno=-2",
            "hardware_probe=remoteproc reason=clock errno=-22",
            "hardware_probe=wifi reason=regulator errno=-517",
            "hardware_probe=bluetooth reason=firmware errno=unknown",
            "hardware_probe=audio reason=power errno=-19",
            "hardware_probe=thermal reason=timeout errno=unknown",
        ):
            self.assertIn(expected + "\n", result.stdout)
        self.assertEqual(len(result.stdout.splitlines()), 6)
        for private in ("private", "AA:BB", "serial", "running", "modem.mdt"):
            self.assertNotIn(private, result.stdout)
        repeated = messages * 40 + "remoteproc: probe failed: -1\n"
        limited = subprocess.run(["sh", "-c", command], input=repeated, check=True,
                                 capture_output=True, text=True, timeout=5).stdout
        self.assertEqual(limited.count("hardware_probe=remoteproc"), 3)
        extra = "".join(f"remoteproc: probe failed: -{index}\n" for index in range(1, 40))
        limited = subprocess.run(["sh", "-c", command], input=extra, check=True,
                                 capture_output=True, text=True, timeout=5).stdout
        self.assertEqual(limited.count("hardware_probe=remoteproc"), 4)
        self.assertIn("hardware_probe_limited=1\n", limited)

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
        source = (ROOT / "system/native/usb-log.sh").read_text()
        functions = source.split('\n[ "$(id -u)"', 1)[0]
        command = functions + '\ndmesg() { cat "$ring"; }\nring=$1/ring\nusb_kernel_log "$1"\n'
        ring = self.folder / "ring"
        failure = "ORCA Topaz PON binding rejected (PON parent interrupts)"
        event = "topaz-fts 1-0038: invalid touch report (reason 2)"
        power = "sm5602-battery 7-0071: error -ENXIO: battery identity read failed"
        charger = "topaz-bq2589x-monitor 7-006a: error -ENODEV: unsupported chip identity"
        smmu = "ORCA Topaz DT GPU SMMU interrupts 24/27 0 ae 4"
        ubwc = "Couldn't find UBWC config data for this platform!"
        noise = "dwc3 4e00000.dwc3: remote wakeup not configured\n" * 100
        gauge_noise = "".join(f"[{index}.0] sm5602-battery 7-0071: telemetry unavailable until "
                              "gauge initialization and parameter version are valid\n"
                              for index in range(100))
        bindings = failure + "\n" + "ORCA Topaz supplier pending\n" * 35 + smmu + "\n"
        for boot in (bindings, ""):
            ring.write_text(boot + "unrelated diagnostic\n" + event + "\n" + power + "\n" +
                            charger + "\n" + ubwc + "\n" + noise + gauge_noise)
            result = subprocess.run(["sh", "-c", command, "fixture", self.folder],
                                    capture_output=True, check=True, text=True, timeout=5)
            self.assertEqual(result.stdout.count(failure), 1)
            self.assertEqual(result.stdout.count("remote wakeup"), 1)
            self.assertIn(event, result.stdout)
            self.assertIn(power, result.stdout)
            self.assertIn(charger, result.stdout)
            self.assertIn(smmu, result.stdout)
            self.assertIn(ubwc, result.stdout)
            self.assertEqual(result.stdout.count("telemetry unavailable until"), 1)
            self.assertNotIn("unrelated", result.stdout)

    def test_native_init_failure_is_kept_in_bounded_kernel_diagnostics(self):
        command = self.target_functions() + '\ndmesg() { cat "$ring"; }\nring=$1/ring\nusb_kernel_log "$1"\n'
        failure = '[   12.000000] ORCA_NATIVE_TOPAZ_INIT_FAILED stage=identity'
        (self.folder / 'ring').write_text((failure + '\n') * 50 + 'unrelated diagnostic\n')
        result = subprocess.run(['sh', '-c', command, 'fixture', self.folder],
                                capture_output=True, check=True, text=True, timeout=5)
        self.assertEqual(result.stdout.count(failure), 12)
        self.assertNotIn('unrelated', result.stdout)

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
        source = (ROOT / "system/native/usb-log.sh").read_text()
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
