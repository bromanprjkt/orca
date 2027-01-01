"""Read public Topaz thermal zones and CPU cooling states through virtual sysfs."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class TopazThermalLogTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.sysfs = Path(folder.name) / "sys"
        self.thermal = self.sysfs / "class/thermal"
        self.thermal.mkdir(parents=True)

    @staticmethod
    def write(path, value):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(value)
        return path

    def zone(self, number, kind):
        node = self.thermal / f"thermal_zone{number}"
        self.write(node / "type", kind + "\n")
        return node

    def cooler(self, number, kind):
        node = self.thermal / f"cooling_device{number}"
        self.write(node / "type", kind + "\n")
        return node

    def snapshot(self, timeout=5):
        source = (ROOT / "system/userdebug/usb-log.sh").read_text()
        functions = source.split('\n[ "$(id -u)"', 1)[0]
        command = functions + '\nusb_thermal_snapshot "$1"\n'
        result = subprocess.run(["sh", "-c", command, "fixture", self.sysfs],
                                capture_output=True, text=True, timeout=timeout)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def test_virtual_zones_report_board_types_trips_and_cpu_cooling(self):
        for number, kind in enumerate(("xo-therm", "pa-therm0", "quiet-therm",
                                       "rf-pa1-therm-usr", "pm6125-tz")):
            self.write(self.zone(number, kind) / "temp", "42000\n")
        zone = self.thermal / "thermal_zone4"
        for trip, temperature in enumerate((95000, 115000, 145000)):
            for field, value in (("type", "passive"), ("temp", str(temperature)), ("hyst", "0")):
                self.write(zone / f"trip_point_{trip}_{field}", value + "\n")
        for number, cpu, maximum in ((0, 0, 6), (1, 4, 8)):
            cooler = self.cooler(number, f"cpufreq-cpu{cpu}")
            self.write(cooler / "max_state", str(maximum) + "\n")
            self.write(cooler / "cur_state", "0\n")
        (zone / "cdev0").symlink_to(self.thermal / "cooling_device1", target_is_directory=True)
        self.write(zone / "cdev0_trip_point", "0\n")
        snapshot = self.snapshot()
        for expected in ("thermal_zone4_type=pm6125-tz", "thermal_zone4_millidegrees=42000",
                         "thermal_zone4_trip0_type=passive", "thermal_zone4_trip0_millidegrees=95000",
                         "thermal_zone4_trip1_millidegrees=115000", "thermal_zone4_trip2_millidegrees=145000",
                         "thermal_zone4_cdev0_cooling_device=1", "thermal_zone4_cdev0_trip=0",
                         "cooling_device0_type=cpufreq-cpu0", "cooling_device0_max_state=6",
                         "cooling_device1_type=cpufreq-cpu4", "cooling_device1_max_state=8",
                         "thermal_zones_examined=5", "thermal_zones_limited=0",
                         "cooling_devices_examined=2", "cooling_devices_limited=0"):
            self.assertIn(expected + "\n", snapshot)
        self.assertFalse((zone / "device").exists())
        self.assertLess(len(snapshot), 4096)

    def test_other_types_and_nonregular_attributes_are_skipped(self):
        private = self.zone(0, "private-unit-zone")
        os.mkfifo(private / "temp")
        os.mkfifo(private / "trip_point_0_type")
        cooler = self.cooler(0, "private-cooling-device")
        os.mkfifo(cooler / "max_state")
        os.mkfifo(cooler / "cur_state")
        known = self.zone(1, "pm6125-tz")
        os.mkfifo(known / "temp")
        os.mkfifo(known / "trip_point_0_type")
        unreadable_type = self.thermal / "thermal_zone2"
        unreadable_type.mkdir()
        os.mkfifo(unreadable_type / "type")
        snapshot = self.snapshot()
        self.assertIn("thermal_zone1_type=pm6125-tz\n", snapshot)
        self.assertNotIn("private", snapshot)
        self.assertNotIn("thermal_zone0_", snapshot)
        self.assertNotIn("thermal_zone2_", snapshot)
        self.assertNotIn("cooling_device0_", snapshot)
        self.assertNotIn("_millidegrees=", snapshot)

    def test_malformed_numbers_and_unrecognized_trip_types_are_rejected(self):
        zone = self.zone(4, "pm6125-tz")
        self.write(zone / "temp", "42000\nprivate-temperature\n")
        self.write(zone / "trip_point_0_type", "passive\n")
        self.write(zone / "trip_point_0_temp", "250001\n")
        self.write(zone / "trip_point_0_hyst", "-1\n")
        self.write(zone / "trip_point_1_type", "private-trip\n")
        os.mkfifo(zone / "trip_point_1_temp")
        self.write(zone / "trip_point_2_type", "critical\n")
        self.write(zone / "trip_point_2_temp", "-273151\n")
        self.write(zone / "trip_point_2_hyst", "1.5\n")
        cooler = self.cooler(1, "cpufreq-cpu0")
        self.write(cooler / "max_state", "1000000000\n")
        self.write(cooler / "cur_state", "-1\n")
        snapshot = self.snapshot()
        self.assertNotIn("private", snapshot)
        self.assertNotIn("_millidegrees=", snapshot)
        self.assertNotIn("_hysteresis=", snapshot)
        self.assertNotIn("_max_state=", snapshot)
        self.assertNotIn("_cur_state=", snapshot)
        self.assertNotIn("thermal_zone4_trip1_", snapshot)
        self.write(zone / "temp", "-1000\n")
        self.write(cooler / "max_state", "6\n")
        self.write(cooler / "cur_state", "0\n")
        snapshot = self.snapshot()
        self.assertIn("thermal_zone4_millidegrees=-1000\n", snapshot)
        self.assertIn("cooling_device1_max_state=6\n", snapshot)
        self.assertIn("cooling_device1_cur_state=0\n", snapshot)

    def test_trip_and_mapping_collections_stop_at_sixteen(self):
        zone = self.zone(4, "pm6125-tz")
        cooler = self.cooler(0, "cpufreq-cpu0")
        for number in range(17):
            self.write(zone / f"trip_point_{number}_type", "passive\n")
            self.write(zone / f"trip_point_{number}_temp", "95000\n")
            self.write(zone / f"trip_point_{number}_hyst", "0\n")
            (zone / f"cdev{number}").symlink_to(cooler, target_is_directory=True)
            self.write(zone / f"cdev{number}_trip_point", "0\n")
        snapshot = self.snapshot()
        self.assertEqual(snapshot.count("_type=passive\n"), 16)
        self.assertEqual(snapshot.count("_cooling_device=0\n"), 16)
        self.assertIn("thermal_zone4_trips_limited=1\n", snapshot)
        self.assertIn("thermal_zone4_mappings_limited=1\n", snapshot)
        self.assertNotIn("thermal_zone4_trip16_", snapshot)
        self.assertNotIn("thermal_zone4_cdev16_", snapshot)

    def test_zone_and_cooling_collections_stop_at_sixteen(self):
        for number in range(17):
            self.zone(number, "pm6125-tz")
            self.cooler(number, "cpufreq-cpu0")
        snapshot = self.snapshot()
        self.assertEqual(snapshot.count("_type=pm6125-tz\n"), 16)
        self.assertEqual(snapshot.count("_type=cpufreq-cpu0\n"), 16)
        self.assertIn("thermal_zones_examined=16\nthermal_zones_limited=1\n", snapshot)
        self.assertIn("cooling_devices_examined=16\ncooling_devices_limited=1\n", snapshot)

    def test_global_trip_and_mapping_budgets_fit_the_usb_payload(self):
        for number in range(984, 1000):
            cooler = self.cooler(number, "cpufreq-cpu0")
            self.write(cooler / "max_state", "999999999\n")
            self.write(cooler / "cur_state", "999999999\n")
        cooler = self.thermal / "cooling_device999"
        for number in range(16):
            zone = self.zone(984 + number, "rf-pa1-therm-usr")
            self.write(zone / "temp", "-273150\n")
            for trip in range(16):
                self.write(zone / f"trip_point_{trip}_type", "critical\n")
                self.write(zone / f"trip_point_{trip}_temp", "-273150\n")
                self.write(zone / f"trip_point_{trip}_hyst", "250000\n")
                (zone / f"cdev{trip}").symlink_to(cooler, target_is_directory=True)
                self.write(zone / f"cdev{trip}_trip_point", "15\n")
        snapshot = self.snapshot(timeout=15)
        self.assertEqual(snapshot.count("_type=critical\n"), 32)
        self.assertEqual(snapshot.count("_cooling_device=999\n"), 32)
        self.assertRegex(snapshot, r"(?m)^thermal(?:_zone[0-9]+)?_trips_limited=1$")
        self.assertRegex(snapshot, r"(?m)^thermal(?:_zone[0-9]+)?_mappings_limited=1$")
        self.assertLessEqual(len(snapshot.encode()), 12288)

    def test_malformed_node_and_mapping_names_are_not_emitted(self):
        for name in ("thermal_zone0-private", "thermal_zone9999", "cooling_device0-private"):
            node = self.thermal / name
            node.mkdir()
            os.mkfifo(node / "type")
        zone = self.zone(4, "pm6125-tz")
        private = self.thermal / "private-unit"
        private.mkdir()
        (zone / "cdev0").symlink_to(private, target_is_directory=True)
        os.mkfifo(zone / "cdev0_trip_point")
        snapshot = self.snapshot()
        self.assertIn("thermal_zone4_type=pm6125-tz\n", snapshot)
        self.assertNotIn("private", snapshot)
        self.assertNotIn("thermal_zone9999_", snapshot)
        self.assertNotIn("thermal_zone4_cdev0_", snapshot)


if __name__ == "__main__":
    unittest.main()
