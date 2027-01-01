"""Offline tests for the Topaz lab artifacts and target selection."""

import contextlib
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / path) for path in ("scripts/build", "scripts/validation")]
import kernel
import topaz_dtb as dtb
import topaz_kernel as boot
import topaz_unit


class BootBundleTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.kernel = self.base / "kernel"
        self.kernel.mkdir()
        self.userdebug = self.base / "userdebug"
        self.userdebug.mkdir()
        self.dest = self.base / "lab"
        self.image = self.kernel / "Image"
        data = bytearray(4100)
        struct.pack_into("<QQQ", data, 8, 0, 8192, 10)
        data[56:60] = b"ARMd"
        self.image.write_bytes(data)
        self.info = dict(revision="a" * 40, build_id="topaz-aaaaaaaaaaaa-123-1", release="fixture",
                         userdata_sha256="b" * 64, image=dict(sha256=kernel.digest(self.image), size=len(data)))
        (self.kernel / "manifest.json").write_text(json.dumps(self.info))
        (self.userdebug / "manifest.json").write_text(json.dumps(dict(sha256="b" * 64, shell=None)))

    def test_bundle_preserves_unverified_device_status(self):
        info = boot.bundle(self.kernel, self.userdebug, self.dest)
        self.assertEqual(boot.bundle(self.kernel, self.userdebug, self.dest, check=True), info)
        self.assertFalse(info["signed"])
        self.assertEqual(info["physical_test"], "BLOCKED")
        self.assertEqual(info["kernel_memory_bytes"], 8192)
        self.assertEqual(info["load_window"]["device_layout"], "UNKNOWN")
        self.assertEqual(info["session"], "console")
        with self.assertRaises(FileExistsError):
            boot.bundle(self.kernel, self.userdebug, self.dest)
        (self.dest / "manifest.json").write_text(json.dumps(dict(info, boot="VERIFIED")))
        (self.dest / "SHA256SUMS").write_text(kernel.checksums(self.dest))
        with self.assertRaisesRegex(ValueError, "bundle"):
            boot.bundle(self.kernel, self.userdebug, self.dest, check=True)

    def test_reject_bad_header_padding_kernel_and_ramdisk(self):
        target = self.base / "boot.img"
        boot.package(self.image, target)
        original = target.read_bytes()
        for position in (0, 8, 12, 20, 40, 44, 1580, 4096, 4096 + 4101, 12288, -1):
            with self.subTest(position=position), self.assertRaises(ValueError):
                data = bytearray(original)
                data[position] ^= 1
                target.write_bytes(data)
                boot.verify_boot(self.image, target)
        for data in (original + bytes(1), original[:-1]):
            target.write_bytes(data)
            with self.assertRaises(ValueError):
                boot.verify_boot(self.image, target)

    def test_reject_bad_image_geometry(self):
        for size, flags in ((0, 10), (4096, 10), (8192, 11), (8192, 12)):
            data = bytearray(self.image.read_bytes())
            struct.pack_into("<QQ", data, 16, size, flags)
            self.image.write_bytes(data)
            with self.subTest(size=size, flags=flags), self.assertRaisesRegex(ValueError, "4 KiB"):
                boot.bundle(self.kernel, self.userdebug, self.base / f"boot-{size}-{flags}")

    def test_runtime_memory_limit_includes_bss_and_does_not_authorize_boot(self):
        limit = boot.load_window(self.image)["reference_limit_bytes"]
        self.assertEqual(limit, 87547904)
        data = bytearray(self.image.read_bytes())
        for excess in (4096, 8192):
            struct.pack_into("<Q", data, 16, limit + excess)
            self.image.write_bytes(data)
            with self.subTest(excess=excess), self.assertRaisesRegex(
                    ValueError, f"{limit + excess} bytes exceeds conservative ABL load window "
                    f"{limit} bytes by {excess} bytes"):
                boot.bundle(self.kernel, self.userdebug, self.dest)
            self.assertFalse(self.dest.exists())
        # A small file with a large BSS still consumes runtime kernel space.
        struct.pack_into("<Q", data, 16, limit)
        self.image.write_bytes(data)
        self.assertEqual(boot.load_window(self.image)["device_layout"], "UNKNOWN")

class KernelBuildLogTests(unittest.TestCase):
    def test_reference_os_field_requires_explicit_packaging_and_verification(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            image, target = folder / "Image", folder / "probe.img"
            image.write_bytes(b"format fixture")
            version = (13 << 25) | (25 << 4) | 1
            boot.package(image, target, os_version=version)
            self.assertEqual(struct.unpack_from("<I", target.read_bytes(), 16)[0], version)
            boot.verify_boot(image, target, os_version=version)
            with self.assertRaisesRegex(ValueError, "boot v4 header"):
                boot.verify_boot(image, target)
            for value in (-1, 2 ** 32, True, "13"):
                with self.subTest(value=value), self.assertRaisesRegex(ValueError, "OS version"):
                    boot.boot_sections(image, os_version=value)

    def test_failed_command_preserves_full_log_prints_tail_and_propagates_exit_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "build.log"
            stderr = io.StringIO()
            script = ("import sys; print('earlier output'); print('x' * 20000); "
                      "[print('line', i) for i in range(100)]; "
                      "print('ld.lld: error: test failure', file=sys.stderr); sys.exit(2)")
            command = [sys.executable, "-u", "-c", script]
            with path.open("x") as log, contextlib.redirect_stderr(stderr):
                with self.assertRaises(subprocess.CalledProcessError) as error:
                    boot.run_make(command, tmp, os.environ, log)
            self.assertEqual(error.exception.returncode, 2)
            self.assertIn("earlier output", path.read_text())
            self.assertIn("line 0\n", path.read_text())
            self.assertNotIn("earlier output", stderr.getvalue())
            self.assertNotIn("line 0\n", stderr.getvalue())
            self.assertIn("ld.lld: error: test failure", stderr.getvalue())
            self.assertEqual(len(stderr.getvalue().splitlines()), 82)

    def test_successful_command_keeps_output_in_log(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "build.log"
            stderr = io.StringIO()
            with path.open("x") as log, contextlib.redirect_stderr(stderr):
                boot.run_make([sys.executable, "-c", "print('success')"], tmp, os.environ, log)
            self.assertEqual(path.read_text(), "success\n")
            self.assertEqual(stderr.getvalue(), "")

class TopazDtbTests(unittest.TestCase):
    def setUp(self):
        self.qup = "/soc/geniqup@4ac0000"
        self.touch = self.qup + "/i2c@4a88000"
        self.nfc = self.qup + "/i2c@4a90000/nfc@8"
        self.display = "/chosen/framebuffer@10000000"
        geometry = {"#address-cells": [2], "#size-cells": [2]}
        self.nodes = {
            "/": {**geometry, "compatible": ["qcom,khaje"], "qcom,msm-id": [518, 65536], "qcom,board-id": [0x30022, 0]},
            "/psci": {"method": "smc", "compatible": ["arm,psci-1.0"]},
            "/memory": {"device_type": "memory", "reg": [0, 0, 1, 0]},
            "/reserved-memory": geometry.copy(), "/reserved-memory/display": {"reg": [0, 0x10000000, 0, 0x1000000]},
            "/chosen": geometry.copy(),
            self.display: {"compatible": ["simple-framebuffer"], "reg": [0, 0x10000000, 0, 0x1000000],
                           "width": [1080], "height": [2400], "stride": [4320], "format": "x8r8g8b8"},
            "/soc": {}, "/soc/intc": {"compatible": ["arm,gic-v3"]}, self.qup: {},
            "/soc/pinctrl@400000": {"compatible": ["qcom,khaje-pinctrl"], "phandle": [8]},
            self.nfc: {"compatible": ["st,st21nfc"], "reg": [8]},
            self.touch: {"compatible": ["qcom,geni-i2c"]},
            self.touch + "/touch@38": {"compatible": ["focaltech,ft3518"], "reg": [0x38],
                                       "interrupts-extended": [8, 80, 2]},
        }

    def test_even_complete_fixture_does_not_authorize_boot(self):
        result = dtb.inspect(self.nodes)
        self.assertEqual(result["missing"], [])
        self.assertEqual(result["physical_test"], "BLOCKED")
        self.assertEqual(result["active_tree"], "UNKNOWN")

    def test_refuse_wrong_variant_vendor_bindings_and_placeholders(self):
        for path, key, value, reason in (
                ("/", "qcom,msm-id", [518, 65536, 586, 131072], "msm_id"),
                ("/", "qcom,board-id", [0x20022, 0], "board_id"),
                ("/memory", "reg", [0, 0, 0, 0], "memory"), (self.nfc, "reg", [9], "st21_wiring"),
                (self.qup, "status", "disabled", "touch"),
                (self.touch, "compatible", ["qcom,i2c-geni"], "geni_i2c"),
                (self.touch + "/touch@38", "compatible", ["focaltech,fts"], "touch"),
                (self.touch + "/touch@38", "interrupts-extended", [44, 80, 2], "touch"),
                ("/soc/pinctrl@400000", "status", "disabled", "touch"),
                (self.display, "reg", [0, 0x11000000, 0, 0x1000000], "simple_framebuffer"),
                (self.display, "stride", [1080], "simple_framebuffer"),
                (self.display, "format", "unknown", "simple_framebuffer")):
            nodes = {**self.nodes, path: {**self.nodes[path], key: value}}
            with self.subTest(key=key, value=value):
                self.assertIn(reason, dtb.inspect(nodes)["missing"])


    def test_memory_intervals(self):
        self.assertEqual(dtb.regions([1, 0, 0, 4096]), [(2**32, 2**32 + 4096)])
        for cells in ([], [1, 2], [0, 0, 0, 0], [0, 0, 0, 5, 0, 4, 0, 5], [0xffffffff, 0xffffffff, 0, 1],
                      [0, -1, 0, 512], [0, 1 << 32, 0, 512]):
            with self.assertRaises(ValueError):
                dtb.regions(cells)

    def test_memory_region_must_resolve_to_one_live_reservation(self):
        display = self.nodes[self.display]
        display["memory-region"] = [12]
        self.assertIn("simple_framebuffer", dtb.inspect(self.nodes)["missing"])
        region = self.nodes["/reserved-memory/display"]
        region["phandle"] = [12]
        display.pop("reg")
        self.assertEqual(dtb.inspect(self.nodes)["missing"], [])
        self.nodes["/soc"]["phandle"] = [12]
        self.assertIn("simple_framebuffer", dtb.inspect(self.nodes)["missing"])
        self.nodes["/soc"].clear()
        region["status"] = "disabled"
        self.assertIn("simple_framebuffer", dtb.inspect(self.nodes)["missing"])

    def test_other_firmware_reservation_cannot_be_used_as_framebuffer(self):
        self.nodes["/reserved-memory/modem"] = self.nodes.pop("/reserved-memory/display")
        self.assertIn("simple_framebuffer", dtb.inspect(self.nodes)["missing"])

    def test_high_resolution_binding_requires_axes_and_interrupt(self):
        ts = self.nodes[self.touch + "/touch@38"]
        ts.update({"compatible": ["xiaomi,topaz-fts"], "touchscreen-size-x": [10800],
                   "touchscreen-size-y": [24000], "interrupts-extended": [8, 80, 2]})
        self.assertEqual(dtb.inspect(self.nodes)["touch_binding"], "topaz-fts")
        self.assertEqual(dtb.inspect(self.nodes)["missing"], [])
        for key in ("touchscreen-size-x", "touchscreen-size-y", "interrupts-extended"):
            with self.subTest(key=key):
                prior = ts.pop(key)
                self.assertIn("touch", dtb.inspect(self.nodes)["missing"])
                ts[key] = prior




class BootInventoryTests(unittest.TestCase):
    def test_usb_reports_typed_boot_data_without_dump(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            dt = base / "firmware/devicetree/base"

            def prop(path, data):
                file = dt / path
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(struct.pack(f">{len(data)}I", *data) if isinstance(data, list) else data)

            prop("compatible", b"qcom,khaje\0")
            prop("qcom,msm-id", [518, 65536])
            prop("qcom,board-id", [0x30022, 0])
            prop("serial-number", b"PRIVATE")
            prop("chosen/bootargs", b"PRIVATE")
            for group in ("", "reserved-memory/", "chosen/"):
                prop(group + "#address-cells", [2])
                prop(group + "#size-cells", [2])
            prop("memory@40000000/device_type", b"memory\0")
            prop("memory@40000000/reg", [0, 0x40000000, 1, 0])
            prop("reserved-memory/splash@5c000000/reg", [0, 0x5c000000, 0, 0xf00000])
            prop("reserved-memory/splash@5c000000/phandle", [23])
            for key, value in {"compatible": b"simple-framebuffer\0", "memory-region": [23], "width": [1080],
                               "height": [2400], "format": b"a8r8g8b8\0", "stride": [4320]}.items():
                prop("chosen/framebuffer@5c000000/" + key, value)
            script = topaz_unit.BOOT_INVENTORY.read_text().replace("/sys/", tmp + "/")
            script = 'getprop() { case "$1" in ro.boot.dtb_idx) echo 1 ;; *) echo PRIVATE ;; esac; }\n' + script
            raw = subprocess.check_output(["sh", "-ec", script], text=True)
            self.assertNotIn("BOOT_DT / serial-number", raw)
            self.assertNotIn("BOOT_DT /chosen bootargs", raw)
            result = topaz_unit.boot_evidence(raw)
            self.assertEqual(result["android"]["dtb_idx"], "1")
            self.assertEqual(result["android"]["flash.locked"], "UNKNOWN")
            self.assertNotIn("PRIVATE", json.dumps(result))
            self.assertNotIn("5c000000", json.dumps(result))
            tree = result["device_tree"]
            self.assertTrue(all(tree["checks"].values()), tree)
            self.assertTrue(tree["reference_splash_reserved"])
            self.assertEqual(tree["ram_bytes"], 2**32)
            self.assertEqual(result["physical_test"], "BLOCKED")
            for extra in ("BOOT_NODE /", "BOOT_UNREADABLE / status", "BOOT_DT / malformed 0a"):
                self.assertEqual(topaz_unit.boot_evidence(raw + extra)["device_tree"], "UNKNOWN")

    def test_usb_requires_boot_completion_marker_and_unambiguous_values(self):
        text = "BOOT_PROP dtb_idx 2\nBOOT_PROP dtb_idx 2\nORCA_READ_COMPLETE\n"
        report = topaz_unit.boot_evidence(text)
        self.assertEqual(report["device_tree"], "UNKNOWN")
        self.assertEqual(report["android"]["dtb_idx"], "UNKNOWN")
        with patch.object(subprocess, "run", return_value=subprocess.CompletedProcess([], 0, stdout=text)):
            with self.assertRaisesRegex(ValueError, "authorized USB"):
                topaz_unit.read_usb(boot=True)
