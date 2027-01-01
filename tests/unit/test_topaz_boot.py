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
import topaz_qt as qt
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

    def test_reject_different_qt_attempt_or_rootfs(self):
        run = dict(GITHUB_SHA=self.info["revision"], GITHUB_RUN_ID="123", GITHUB_RUN_ATTEMPT="1")
        base = dict(revision=self.info["revision"], build_id="123", attempt="1")
        path = self.base / "manifest.json"
        path.write_text(json.dumps(base))
        boot.check_origin(self.base, self.kernel, dict(run=run))
        for bad in (None, dict(run, GITHUB_RUN_ATTEMPT="2"), dict(run, GITHUB_SHA="f" * 40)):
            with self.assertRaisesRegex(ValueError, "Qt"):
                boot.check_origin(self.base, self.kernel, dict(run=bad))
        for other in (dict(base, build_id="456"), dict(base, attempt="2"), dict(base, attempt=None)):
            path.write_text(json.dumps(other))
            with self.assertRaisesRegex(ValueError, "rootfs"):
                boot.check_origin(self.base, self.kernel, None)

    def test_qt_evidence_requires_each_case_and_correct_platform(self):
        version = qt.identity()["qt"]
        text = f'--boot --wayland-server arm64-little_endian "offscreen" {version}\n'
        for case in ("initTestCase", *qt.CASES, "cleanupTestCase"):
            text += f"PASS   : ShellTest::{case}()\n"
        text += f"Totals: {len(qt.CASES) + 2} passed, 0 failed, 0 skipped, 0 blacklisted,"
        qt.check_log(text, version)
        for word in ("--boot", "--wayland-server", "arm64", "offscreen", "0 skipped", *qt.CASES):
            with self.subTest(word=word), self.assertRaises(ValueError):
                qt.check_log(text.replace(word, "missing"), version)
        with patch.dict(os.environ, GITHUB_ACTIONS="true", GITHUB_RUN_ID="123", GITHUB_RUN_ATTEMPT="2",
                        GITHUB_SHA="a" * 40):
            self.assertEqual(qt.run_identity()["GITHUB_RUN_ATTEMPT"], "2")

    def test_push_build_requires_matching_revision_branch_and_opt_in(self):
        event = self.base / "event.json"
        payload = dict(ref="refs/heads/main", after="a" * 40,
                       head_commit=dict(message="Fix Topaz boot [build-topaz-console]"))
        env = dict(GITHUB_ACTIONS="true", GITHUB_EVENT_NAME="push", GITHUB_SHA="a" * 40,
                   GITHUB_REF="refs/heads/main", GITHUB_EVENT_PATH=str(event))
        with patch.dict(os.environ, env):
            event.write_text(json.dumps(payload))
            self.assertEqual(boot.build_revision(), "a" * 40)
            for changes in (dict(ref="refs/heads/test"), dict(after="b" * 40), dict(head_commit=None),
                            dict(head_commit=dict(message="Docs only")),
                            dict(head_commit=dict(message="[build-topaz-console] [build-topaz-qt]"))):
                event.write_text(json.dumps({**payload, **changes}))
                with self.subTest(changes=changes), self.assertRaises(ValueError):
                    boot.build_revision()
            event.write_text(json.dumps({**payload, "head_commit": dict(message="Fix Qt [build-topaz-qt]")}))
            self.assertEqual(boot.build_revision(), "a" * 40)
            for changes in (dict(GITHUB_ACTIONS="false"), dict(GITHUB_REF="refs/heads/test"),
                            dict(GITHUB_EVENT_NAME="pull_request")):
                with patch.dict(os.environ, changes), self.assertRaises(ValueError):
                    boot.build_revision()
            with patch.dict(os.environ, GITHUB_EVENT_NAME="workflow_dispatch"):
                self.assertEqual(boot.build_revision(), "a" * 40)


    def test_push_rejects_a_payload_from_the_other_session(self):
        event = self.base / "event.json"
        env = dict(GITHUB_ACTIONS="true", GITHUB_EVENT_NAME="push", GITHUB_SHA="a" * 40,
                   GITHUB_REF="refs/heads/main", GITHUB_EVENT_PATH=str(event))
        archive = self.userdebug / "userdata.ext4"
        archive.write_bytes(b"unused format fixture")
        for profile, shell in (("qt", None), ("console", {"build_id": "qt-fixture"})):
            event.write_text(json.dumps(dict(ref="refs/heads/main", after="a" * 40,
                                            head_commit=dict(message=f"[build-topaz-{profile}]"))))
            (self.userdebug / "manifest.json").write_text(json.dumps(dict(shell=shell)))
            destination = self.base / (profile + "-kernel")
            with patch.dict(os.environ, env), self.assertRaisesRegex(ValueError, "requested Topaz session"):
                boot.build(destination, archive)
            self.assertFalse(destination.exists())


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

    def test_vendor_msm_list_is_consistent_with_the_session(self):
        script = qt.session.SESSION.read_text().split("dt=/sys/firmware/devicetree/base\n", 1)[1].split("# ST21", 1)[0]
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp)
            (tree / "qcom,board-id").write_bytes(struct.pack(">II", 0x30022, 0))
            (tree / "compatible").write_bytes(b"qcom,khaje\0")
            for ids, wanted in (([518, 65536], True), ([518, 65536, 586, 65536], True),
                                ([586, 65536, 518, 65536], True), ([586, 65536], False),
                                ([518, 131072], False), ([518, 65536, 518, 65536], False),
                                ([518, 65536, 1234, 65536], False), ([], False)):
                (tree / "qcom,msm-id").write_bytes(struct.pack(">" + "I" * len(ids), *ids))
                result = subprocess.run(["sh", "-ec", script], env=dict(dt=tmp, PATH=os.environ["PATH"]))
                with self.subTest(ids=ids):
                    self.assertEqual(dtb.khaje_ids(ids), wanted)
                    self.assertEqual(result.returncode == 0, wanted)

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

    def test_session_checks_nfc_path_before_granting_device_access(self):
        script = qt.session.SESSION.read_text().split("stage='Topaz NFC wiring'\n")[1].split("stage='UFS root'")[0]
        with tempfile.TemporaryDirectory() as tmp:
            dt = Path(tmp)
            def accepted():
                return subprocess.run(["sh", "-ec", script], env=dict(dt=tmp, PATH=os.environ["PATH"])).returncode == 0
            self.assertFalse(accepted())
            for name in ("nfc@8", "st_st21nfc@08"):
                p = dt / "soc/qup/i2c@4a90000" / name
                p.mkdir(parents=True)
                (p / "compatible").write_bytes(b"st,st21nfc\0")
                (p / "reg").write_bytes(struct.pack(">I", 9))
                self.assertFalse(accepted())
                (p / "reg").write_bytes(struct.pack(">I", 8))
                self.assertTrue(accepted())
                (p / "compatible").write_bytes(b"different\0")
                self.assertFalse(accepted())

    def test_only_one_expected_touch_controller_and_driver(self):
        script = qt.session.SESSION.read_text().split("find_touch() {\n")[1].split("\n}")[0]
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            dt = base / "firmware/devicetree/base"
            bus = base / "bus/i2c/devices/7-0038"
            event = bus / "input/input1/event3"
            event.mkdir(parents=True)
            (base / "dev/input").mkdir(parents=True)
            for name in ("event3", "event4"):
                (base / "dev/input" / name).symlink_to("/dev/null")
            node = dt / "soc/qup/i2c@4a88000/touchscreen@38"
            node.mkdir(parents=True)
            (bus / "of_node").symlink_to(node)
            # All paths except the character-device test are local fixtures.
            script = script.replace("/sys/bus/", tmp + "/bus/").replace("/dev/input/", tmp + "/dev/input/")
            script += '\nprintf "%s" "$touch"'

            def find():
                return subprocess.run(["sh", "-ec", script], capture_output=True, text=True,
                                      env=dict(dt=str(dt), PATH=os.environ["PATH"]))

            self.assertEqual(find().stdout, "")
            for name in ("unrelated", "topaz-fts", "edt_ft5x06"):
                driver = base / "bus/i2c/drivers" / name
                driver.mkdir(parents=True)
                link = bus / "driver"
                link.symlink_to(driver)
                result = find()
                self.assertEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "" if name == "unrelated" else str(base / "dev/input/event3"))
                if name == "edt_ft5x06":
                    event.with_name("event4").mkdir()
                    self.assertNotEqual(find().returncode, 0)
                link.unlink()

    def test_input_diagnostics_distinguish_each_platform_dependency(self):
        source = qt.session.SESSION.read_text()
        definition = source.split("driver_status() {\n", 1)[1].split("\n}", 1)[0]
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            definition = definition.replace("/sys/bus/", tmp + "/bus/")
            script = "driver_status() {\n" + definition + '\n}\ndriver_status "$ADDRESS"'

            def status(address):
                result = subprocess.run(["sh", "-ec", script], capture_output=True, text=True,
                                        env=dict(PATH=os.environ["PATH"], ADDRESS=address))
                self.assertEqual(result.returncode, 0, result.stderr)
                return result.stdout.strip()

            for address, driver in (("400000", "khaje-pinctrl"), ("1400000", "gcc-khaje"),
                                    ("4ac0000", "geni_se_qup"), ("4a88000", "i2c_geni")):
                self.assertEqual(status(address), "belum ditemukan")
                device = base / "bus/platform/devices" / (address + ".controller")
                device.mkdir(parents=True)
                self.assertEqual(status(address), "belum terikat")
                target = base / "bus/platform/drivers" / driver
                target.mkdir(parents=True)
                (device / "driver").symlink_to(target)
                self.assertEqual(status(address), driver)
                self.assertIn("$(driver_status " + address + ")", source)

    def test_input_failure_log_is_filtered_and_bounded(self):
        source = qt.session.SESSION.read_text()
        script = source.split("# Keep the short, non-identifying driver messages available in About phone.\n")[1]
        script = script.split("stage='Qt Quick'")[0]
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            (base / "boot.log").write_text("ORCA test session\n")
            (base / "input-status").write_text("Touchscreen belum tersedia\n")
            messages = "unrelated device private data\n"
            messages += "gcc-khaje 1400000.clock-controller: error -38: first failure\n"
            messages += "geni_se_qup 4ac0000.qup: Err getting clks -517\n"
            messages += "i2c_geni 4a88000.i2c: Invalid protocol " + "x" * 200 + "\n"
            (base / "messages").write_text(messages)
            script = script.replace("/run/orca/", tmp + "/")
            script = 'dmesg() { cat "$MESSAGES"; }\n' + script
            result = subprocess.run(["sh", "-ec", script], capture_output=True, text=True,
                                    env=dict(PATH=os.environ["PATH"], MESSAGES=str(base / "messages")))
            self.assertEqual(result.returncode, 0, result.stderr)
            boot_log = (base / "boot.log").read_text()
            status = (base / "input-status").read_text().splitlines()
            self.assertNotIn("private data", boot_log)
            self.assertEqual(len(status), 3)
            self.assertIn("Err getting clks", status[1])
            self.assertEqual(len(status[2]), 128)
            self.assertLess(len((base / "input-status").read_bytes()), 512)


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
