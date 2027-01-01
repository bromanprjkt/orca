import ctypes
import errno
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class Snapshot(ctypes.Structure):
    _fields_ = [(name, kind) for name, kind in (
        ("api_version", ctypes.c_uint32), ("state", ctypes.c_uint32),
        ("valid", ctypes.c_uint32), ("status", ctypes.c_uint32),
        ("capacity_percent", ctypes.c_int32), ("voltage_mv", ctypes.c_int32),
        ("cycle_count", ctypes.c_int32))]


class OrcaPowerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.compiled = tempfile.TemporaryDirectory(prefix="orca-core-power-")
        library = Path(cls.compiled.name) / "liborca-core.so"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "-fPIC", "-shared", ROOT / "core/power/power_supply.c", "-o", library],
                       check=True, capture_output=True, timeout=30)
        cls.library = ctypes.CDLL(str(library))
        cls.library.orca_power_read.argtypes = [ctypes.c_char_p, ctypes.POINTER(Snapshot)]
        cls.library.orca_power_read.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.compiled.cleanup()

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="orca-power-fixture-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def supply(self, name="battery", **values):
        directory = self.root / name
        directory.mkdir(exist_ok=True)
        for key, value in values.items():
            (directory / key).write_bytes(value if isinstance(value, bytes) else (str(value) + "\n").encode())
        return directory

    def read(self, expected=0):
        snapshot = Snapshot()
        self.assertEqual(self.library.orca_power_read(str(self.root).encode(), ctypes.byref(snapshot)), expected)
        self.assertEqual(snapshot.api_version, 1)
        return snapshot

    def test_single_battery_snapshot(self):
        self.supply(type="Battery", capacity=98, voltage_now=4434000, cycle_count=83, status="Charging")
        data = self.read()
        self.assertEqual((data.state, data.valid, data.status), (1, 15, 1))
        self.assertEqual((data.capacity_percent, data.voltage_mv, data.cycle_count), (98, 4434, 83))

    def test_unknown_fields_are_never_estimated(self):
        self.supply(type="Battery", status="Unknown")
        data = self.read()
        self.assertEqual((data.state, data.valid, data.status), (1, 0, 0))
        self.assertEqual((data.capacity_percent, data.voltage_mv, data.cycle_count), (-1, -1, -1))

    def test_numeric_validation_and_bounds(self):
        for value in ("101", "-1", "+1", "01", "1x", "99999999999999999999999", b"3\x00garbage\n", b"1" * 32):
            with self.subTest(value=value):
                self.supply(type="Battery", capacity=value, voltage_now=6000001, cycle_count=65536)
                data = self.read()
                self.assertEqual((data.valid, data.capacity_percent, data.voltage_mv, data.cycle_count), (0, -1, -1, -1))
        self.supply(capacity=0, voltage_now=1000000, cycle_count=65535)
        self.assertEqual(self.read().valid, 7)

    def test_present_and_scope_filtering(self):
        self.supply("mouse", type="Battery", scope="Device", capacity=67)
        battery = self.supply(type="Battery", present=0, capacity=99)
        self.assertEqual(self.read().state, 0)
        (battery / "present").write_bytes(b"1\n")
        self.assertEqual(self.read().capacity_percent, 99)
        (battery / "present").write_bytes(b"unreadable\n")
        self.assertEqual(self.read().state, 0)

    def test_multiple_system_packs_are_ambiguous(self):
        self.supply("pack0", type="Battery", capacity=80)
        self.supply("pack1", type="Battery", capacity=20)
        data = self.read()
        self.assertEqual((data.state, data.valid, data.capacity_percent), (2, 0, -1))

    def test_usb_fallback_requires_consistent_online_state(self):
        self.supply(type="Battery", capacity=80, status="Unknown")
        for online, state, expected in ((1, "Charging", 1), (1, "Full", 2),
                                        (1, "Not charging", 4), (0, "Discharging", 3),
                                        (0, "Charging", 0), (1, "Discharging", 0), (2, "Charging", 0)):
            with self.subTest(online=online, status=state):
                self.supply("topaz-usb", type="USB", online=online, status=state)
                self.assertEqual(self.read().status, expected)
        self.supply(status="Discharging")
        self.supply("topaz-usb", type="USB", online=1, status="Charging")
        self.assertEqual(self.read().status, 3)

    def test_usb_alone_is_not_a_battery(self):
        self.supply("topaz-usb", type="USB", online=1, status="Charging")
        data = self.read()
        self.assertEqual((data.state, data.valid, data.status), (0, 0, 0))

    def test_real_sysfs_style_class_symlinks(self):
        device = self.supply("device", type="Battery", capacity=42)
        classes = self.root / "class"
        classes.mkdir()
        (classes / "pack").symlink_to(device, target_is_directory=True)
        self.root = classes
        self.assertEqual(self.read().capacity_percent, 42)

    def test_attributes_cannot_be_symlinks_or_special_files(self):
        directory = self.supply(type="Battery")
        (self.root / "outside").write_text("100\n")
        (directory / "capacity").symlink_to(self.root / "outside")
        self.assertEqual(self.read().capacity_percent, -1)
        (directory / "capacity").unlink()
        import os
        os.mkfifo(directory / "capacity")
        self.assertEqual(self.read().capacity_percent, -1)

    def test_inventory_is_bounded_and_failure_clears_snapshot(self):
        self.supply(type="Battery", capacity=100)
        for i in range(128):
            self.supply(f"supply{i}", type="USB")
        data = self.read(-errno.EOVERFLOW)
        self.assertEqual((data.valid, data.capacity_percent), (0, -1))

    def test_missing_directory_and_null_arguments(self):
        self.root = self.root / "missing"
        self.assertEqual(self.read(-errno.ENOENT).valid, 0)
        self.assertEqual(self.library.orca_power_read(None, None), -errno.EINVAL)
        snapshot = Snapshot()
        self.assertEqual(self.library.orca_power_read(None, ctypes.byref(snapshot)), -errno.EINVAL)
        self.assertEqual(snapshot.capacity_percent, -1)

    def test_public_header_is_usable_from_cpp_without_qt(self):
        source = Path(self.compiled.name) / "consumer.cpp"
        source.write_text('#include <orca/power.h>\nint main() { orca_power_snapshot s{}; return s.valid; }\n')
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Werror", "-I", ROOT / "framework/include",
                        source, "-o", Path(self.compiled.name) / "consumer"],
                       check=True, capture_output=True, timeout=30)
