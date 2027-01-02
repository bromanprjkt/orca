import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / path) for path in ("scripts/build", "scripts/validation")]
import kernel
import kernel_config
import topaz
import topaz_panels
import topaz_unit


class TopazTest(unittest.TestCase):
    def test_input_adapter_precedes_shared_gpio_scan_and_removes_old_aliases(self):
        source = kernel.TOPAZ_INPUT[0].read_text()
        self.assertIn("core_initcall_sync(topaz_input_init);", source)
        self.assertNotIn("postcore_initcall", source)
        for name in ("irq", "reset", "avdd"):
            self.assertIn(f'topaz_input_remove(touch, "focaltech,{name}-gpio");', source)
            self.assertIn(f'topaz_input_set(touch, "{name}-gpios", pins, sizeof(pins));', source)
        self.assertIn('topaz_input_set(alternate, "status", "disabled", sizeof("disabled"));', source)
        validator = kernel.TOPAZ_INPUT[1].read_text()
        self.assertIn('fdt_node_check_compatible(fdt, node, "goodix,gt9896")', validator)
        self.assertIn('topaz_fdt_u32(fdt, node, "reg", 0x5d)', validator)

    def test_fts_decoding(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "touch"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", kernel.TOUCH[0].parent,
                            Path(__file__).with_name("topaz_fts_test.c"), "-o", binary], check=True)
            subprocess.run([binary], check=True, timeout=5)

    def test_topaz_only_inactive_touch_and_framebuffer(self):
        self.assertIn("TOUCHSCREEN_TOPAZ_FTS", kernel.objects_for("topaz"))
        self.assertNotIn("TOUCHSCREEN_TOPAZ_FTS", kernel.objects_for("tapas"))
        tree = (kernel.TREE / "topaz.dts").read_text()
        self.assertIn('compatible = "xiaomi,topaz-fts";', tree)
        self.assertIn('compatible = "simple-framebuffer";', tree)
        self.assertEqual(tree.count("framebuffer@5c000000 {"), 2)
        for node in re.findall(r"(?:framebuffer@5c000000|touchscreen@38) [{]([^}]+)", tree):
            self.assertIn('status = "disabled";', node)

    def test_gauge_decoding(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "gauge"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", kernel.GAUGE[0].parent,
                            Path(__file__).with_name("sm5602_test.c"), "-o", binary], check=True)
            subprocess.run([binary], check=True, timeout=5)

    def test_bq2589x_decoding(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "charger"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", kernel.GAUGE[0].parent,
                            Path(__file__).with_name("topaz_bq2589x_test.c"), "-o", binary], check=True)
            subprocess.run([binary], check=True, timeout=5)

    def test_profile_inputs_are_complete(self):
        self.assertIn(kernel.DEVICE / "drivers/power/supply/topaz_bq2589x_data.h", kernel.GAUGE)
        for profile in kernel.PROFILES:
            settings = kernel_config.parse_config(kernel.inputs(profile))
            paths = kernel.objects_for(profile)
            self.assertEqual(len(paths), len(set(paths.values())))
            for name, path in paths.items():
                self.assertEqual(settings[name], "y")
                self.assertRegex(path, r"^(drivers|sound|net|security)/[a-z0-9_/-]+\.o$")
        self.assertTrue(all(p.is_file() for p in kernel.SOURCES))
        self.assertTrue(set(kernel.GAUGE + kernel.CLOCKS + kernel.UFS_PHY) <= set(kernel.SOURCES))
        for key in ("linux", "pin_controller"):
            self.assertRegex(kernel.SPEC[key]["sha256"], r"^[a-f0-9]{64}$")
        pins = json.loads((kernel.DEVICE / "sources.json").read_text())
        for name in ("xiaomi", "codelinaro", "zepharo", "google", "tnf_dts", "dts"):
            self.assertRegex(pins[name]["commit"], r"^[a-f0-9]{40}$")
        for name in kernel.PORTS:
            if name == "topaz_uart":
                self.assertIn(kernel.SPEC["linux"]["commit"], kernel.SPEC[name]["reference"])
                continue
            source = "tnf_dts" if name in ("fingerprint_irq", "topaz_fts", "boot_display", "topaz_input",
                                           "topaz_usb", "topaz_gpu", "adreno_khaje", "rpm_power",
                                           "topaz_radio", "topaz_audio", "audio_pas") else "xiaomi"
            self.assertIn(pins[source]["commit"], kernel.SPEC[name]["reference"])

    def test_fingerprint_irq_never_enables_biometric_access(self):
        topaz_tree = (kernel.TREE / "topaz.dts").read_text()
        node = topaz_tree.split("fingerprint {", 1)[1].split("};", 1)[0]
        self.assertIn('status = "disabled";', node)
        self.assertIn("<&tlmm 83 IRQ_TYPE_EDGE_RISING>", node)
        self.assertNotIn("fingerprint {", (kernel.TREE / "redmi-note-12-4g.dtsi").read_text())
        self.assertNotIn("XIAOMI_TOPAZ_FINGERPRINT_IRQ", kernel.objects_for("tapas"))
        for evidence, expected in (("", "UNKNOWN"), ("fingerprint_driver=goodix_fp", "goodix_fp"),
                                   ("fingerprint_driver=fpc1020", "fpc1020"),
                                   ("fingerprint_driver=fpc1020\nfingerprint_driver=goodix_fp", "UNKNOWN")):
            result = topaz_unit.inspect(evidence)
            self.assertEqual(result["fingerprint_driver"], expected)
            self.assertEqual(result["orca_fingerprint"], "NOT_TESTED")

    def test_qup_clocks_and_inactive_buses(self):
        clocks, header = (file.read_text() for file in kernel.CLOCKS)
        clock_definitions = header.split("/* GCC block reset", 1)[0]
        ids = dict(re.findall(r"^#define (\w+)\s+(\d+)$", clock_definitions, re.M))
        self.assertEqual(len(ids), 54)
        self.assertEqual(len(ids), len(set(ids.values())))
        for idx in range(6):
            gate = f"GCC_QUPV3_WRAP0_S{idx}_CLK"
            self.assertEqual(int(ids[gate]), 92 + idx * 2)
            self.assertIn(f"[{gate}] = &se{idx}.clkr", clocks)
            self.assertIn(f"[{gate}_SRC] = &se{idx}_src.clkr", clocks)
            self.assertIn(f"QUP_SE({idx}, {0x1f144 + 0x130 * idx:#x})", clocks)
        dts = (kernel.TREE / "khaje.dtsi").read_text()
        for node in ("clock-controller@1400000", "geniqup@4ac0000", "i2c@4a84000", "i2c@4a88000", "i2c@4a90000"):
            head = dts.split(node + " {", 1)[1].split("}", 1)[0].split("{", 1)[0]
            self.assertIn('status = "disabled";', head)
        self.assertIn('gpio-reserved-ranges = <14 4>;', dts)
        board = (kernel.TREE / "redmi-note-12-4g.dtsi").read_text() + (kernel.TREE / "topaz.dts").read_text()
        self.assertIn('status = "disabled";', board.split("fuel-gauge@71 {", 1)[1].split("}", 1)[0])
        self.assertNotIn("memory@", board)

    def test_ufs_compiles_with_its_power_dependencies_disabled(self):
        driver, header = (file.read_text() for file in kernel.CLOCKS)
        for label in re.findall(r"^#define (GCC_\w*UFS\w*)\s+\d+$", header, re.M):
            self.assertIn(f"[{label}] =", driver)
        soc = (kernel.TREE / "khaje.dtsi").read_text()
        host = soc.split("ufs_mem_hc: ufshc@4804000 {", 1)[1].split("};", 1)[0]
        phy = soc.split("ufs_mem_phy: phy@4807000 {", 1)[1].split("};", 1)[0]
        for body in (host, phy, soc.split("rpm: remoteproc {", 1)[1].split("glink-edge", 1)[0]):
            self.assertIn('status = "disabled";', body)
        for setting in ("limit-hs-gear = <3>", "lanes-per-direction = <2>", "<&ufs_mem_phy>",
                        "vcc-supply = <&pm6125_l24>", "vccq2-supply = <&pm6125_l11>"):
            self.assertIn(setting, host)
        for setting in ('"qcom,sm6225-qmp-ufs-phy"', "<&ufs_mem_hc 0>",
                        "vdda-phy-supply = <&pm6125_l4>", "vdda-pll-supply = <&pm6125_l18>"):
            self.assertIn(setting, phy)
        for profile in kernel.BOARDS:
            options = kernel.objects_for(profile)
            for option in ("QCOM_APCS_IPC", "RPMSG_QCOM_GLINK_RPM", "QCOM_CLK_SMD_RPM",
                           "REGULATOR_QCOM_SMD_RPM", "SCSI_UFS_QCOM", "PHY_QCOM_QMP_UFS"):
                self.assertIn(option, options)

    def test_fifo_clock_descriptor_keeps_only_usb_phy_reset(self):
        source = kernel.CLOCKS[0].read_text()
        clocks = source.split("gcc_khaje_fifo_clocks[] = {", 1)[1].split("};", 1)[0]
        ids = set(re.findall(r"\[(\w+)\] =", clocks))
        self.assertEqual(ids, {"GPLL0", "GPLL0_OUT_EVEN", "GPLL6", "GPLL6_OUT_EVEN",
                              "GCC_QUPV3_WRAP_0_M_AHB_CLK", "GCC_QUPV3_WRAP_0_S_AHB_CLK",
                              "GCC_QUPV3_WRAP0_CORE_CLK", "GCC_QUPV3_WRAP0_CORE_2X_CLK",
                              "GCC_QUPV3_WRAP0_S1_CLK", "GCC_QUPV3_WRAP0_S1_CLK_SRC",
                              "GCC_QUPV3_WRAP0_S2_CLK", "GCC_QUPV3_WRAP0_S2_CLK_SRC",
                              "GCC_CFG_NOC_USB3_PRIM_AXI_CLK", "GCC_SYS_NOC_USB3_PRIM_AXI_CLK",
                              "GCC_USB30_PRIM_MASTER_CLK", "GCC_USB30_PRIM_MASTER_CLK_SRC",
                              "GCC_USB30_PRIM_MOCK_UTMI_CLK", "GCC_USB30_PRIM_MOCK_UTMI_CLK_SRC",
                              "GCC_USB30_PRIM_MOCK_UTMI_POSTDIV_CLK_SRC",
                              "GCC_USB30_PRIM_SLEEP_CLK", "GCC_USB3_PRIM_CLKREF_CLK",
                              "GCC_AHB2PHY_USB_CLK"})
        descriptor = source.split("gcc_khaje_fifo_desc = {", 1)[1].split("};", 1)[0]
        self.assertIn(".clks = gcc_khaje_fifo_clocks", descriptor)
        self.assertIn(".driver_data = &gcc_khaje_fifo_data", descriptor)
        for field in (".gdscs", ".num_gdscs"):
            self.assertNotIn(field, descriptor)
        self.assertIn(".resets = gcc_khaje_fifo_resets", descriptor)
        resets = source.split("gcc_khaje_fifo_resets[] = {", 1)[1].split("};", 1)[0]
        self.assertEqual(re.findall(r"\[(\w+)\] =", resets), ["GCC_QUSB2PHY_PRIM_BCR"])
        self.assertIn("0x1c000", resets)
        self.assertIn("fifo && !storage ? &gcc_khaje_fifo_desc : &gcc_khaje_desc", source)
        self.assertIn('"xiaomi,topaz-ufs-clocks"', source)
        self.assertIn('"xiaomi,topaz-fifo-clocks"', source)
        dfs = source.split("fifo_qup_dfs[] = {", 1)[1].split("};", 1)[0]
        self.assertEqual(re.findall(r"DEFINE_RCG_DFS\((\w+)\)", dfs), ["se1_src", "se2_src"])

    def test_gpu_clock_port_preserves_khaje_pll_types_and_separate_fifo_scope(self):
        source, header = (file.read_text() for file in kernel.GPU_CLOCKS)
        self.assertIn("CLK_ALPHA_PLL_TYPE_ZONDA", source)
        self.assertIn("CLK_ALPHA_PLL_TYPE_LUCID", source)
        self.assertIn('"qcom,khaje-gpucc"', source)
        self.assertNotIn('"qcom,sm6115-gpucc"', source)
        self.assertIn("#define GPU_CX_GDSC 0", header)
        self.assertIn("#define GPU_GX_GDSC 1", header)
        gcc = kernel.CLOCKS[0].read_text()
        broad = gcc.split("gcc_khaje_clocks[] = {", 1)[1].split("};", 1)[0]
        fifo = gcc.split("gcc_khaje_fifo_clocks[] = {", 1)[1].split("};", 1)[0]
        for name in ("GCC_BIMC_GPU_AXI_CLK", "GCC_GPU_GPLL0_CLK_SRC",
                     "GCC_GPU_GPLL0_DIV_CLK_SRC", "GCC_GPU_MEMNOC_GFX_CLK",
                     "GCC_GPU_SNOC_DVM_GFX_CLK", "GCC_GPU_THROTTLE_CORE_CLK"):
            self.assertIn("[" + name + "]", broad)
            self.assertNotIn(name, fifo)

    def test_phone_profiles_select_only_their_own_hardware(self):
        self.assertEqual(set(kernel.BOARDS), {"topaz", "tapas"})
        common = (kernel.TREE / "redmi-note-12-4g.dtsi").read_text()
        self.assertNotIn("nfc@", common)
        self.assertNotIn("qcom,board-id", common)
        for profile, expected_id in (("topaz", 0x30022), ("tapas", 0x20022)):
            board = kernel.BOARDS[profile]
            source = (kernel.TREE / board["source"]).read_text()
            self.assertIn('#include "redmi-note-12-4g.dtsi"', source)
            self.assertEqual(topaz.overlay_board_id(source), [expected_id, 0])
            self.assertEqual("nfc@8" in source, profile == "topaz")
            self.assertEqual("st,st21nfc" in source, profile == "topaz")
            self.assertIn(topaz.PINS["tnf_dts"]["commit"], board["reference"])
            for suffix in (".dtsi", "-khaje-idp-nopmi-overlay.dts"):
                pin = board["reference_sha256"][profile + "-sm5602" + suffix]
                self.assertRegex(pin, r"^[0-9a-f]{64}$")
            config = kernel_config.parse_config(kernel.inputs(profile))
            self.assertEqual(config["NFC"], "y" if profile == "topaz" else "n")
            probes = kernel.objects_for(profile)
            for option in ("RFKILL", "MAC80211", "CFG80211", "BT", "ATH10K_SNOC", "BT_HCIUART_QCA"):
                self.assertIn(option, probes)
            self.assertEqual(any(k.startswith("NFC_") for k in probes), profile == "topaz")
        self.assertNotEqual(kernel.BOARDS["topaz"]["dtb_sha256"], kernel.BOARDS["tapas"]["dtb_sha256"])

    def test_topaz_observed_buses(self):
        soc = (kernel.TREE / "khaje.dtsi").read_text()
        board = (kernel.TREE / "redmi-note-12-4g.dtsi").read_text() + (kernel.TREE / "topaz.dts").read_text()
        self.assertIn("qcom,msm-id = <518 0x10000>", board)
        self.assertNotIn("586 0x10000", board)
        self.assertNotIn("uart@4a90000", soc)
        self.assertIn('pins = "gpio96", "gpio97";', soc)
        self.assertIn("touchscreen-size-x = <10800>", board)
        self.assertIn("touchscreen-size-y = <24000>", board)
        for driver, se, compatible in (("fts_ts", 2, "focaltech,fts"), ("st21nfc", 4, "st,st21nfc"),
                                       ("sm5602", 1, "sm,sm5602")):
            port, addr = topaz_unit.I2C[driver]
            node = soc.split(f"i2c{se}: i2c@{port} {{")[1].split("}")[0]
            self.assertIn(f"GCC_QUPV3_WRAP0_S{se}_CLK", node)
            child = board.split(f"&i2c{se} {{")[1].split("}")[0]
            self.assertIn(f'compatible = "{compatible}";', child)
            self.assertIn(f"reg = <0x{addr[-2:]}>;", child)
            self.assertIn('status = "disabled";', child)

    def test_usb_uses_controller_address_and_filters_output(self):
        row = "/sys/bus/i2c/drivers/fts_ts/7-0038 ../../platform/4a88000.i2c/i2c-7/7-0038"
        text = row + "\nro.product.vendor.device=tapas\nother=private-value\n# CONFIG_PID_NS is not set\n"
        result = topaz_unit.inspect(text)
        self.assertTrue(result["vendor_conflict"])
        self.assertTrue(result["i2c_matches"]["fts_ts"])
        self.assertEqual(result["running_config"]["PID_NS"], "n")
        self.assertEqual(result["running_config"]["DEVTMPFS"], "UNKNOWN")
        self.assertNotIn("private-value", json.dumps(result))
        for wrong in (row.replace("4a88000", "4a90000"), row.replace("i2c-7", "i2c-2"), row + "\n" + row):
            self.assertFalse(topaz_unit.inspect(wrong)["i2c_matches"]["fts_ts"])

    def test_shared_vendor_name_requires_topaz_and_st21(self):
        identity = "\n".join(f"{key}={value}" for key, value in topaz_unit.IDENTITY.items())
        nfc = "/sys/bus/i2c/drivers/st21nfc/2-0008 ../../platform/4a90000.i2c/i2c-2/2-0008"
        for vendor in ("topaz", "tapas"):
            text = f"{identity}\nro.product.vendor.device={vendor}\n{nfc}"
            report = topaz_unit.inspect(text)
            self.assertEqual(report["variant"], "topaz")
            self.assertEqual(report["vendor_device"], vendor)
            self.assertFalse(report["vendor_conflict"])
            for bad in (text.replace(nfc, ""), text.replace("4a90000", "4a88000"),
                        text.replace("hwname=topaz", "hwname=tapas"), text.replace("sku=m7n", "sku=m7"),
                        text.replace("23021RAA2Y", "23021RAAEG"), text.replace(f"vendor.device={vendor}", "vendor.device=other"),
                        text + "\nro.product.vendor.device=topaz"):
                self.assertEqual(topaz_unit.inspect(bad)["variant"], "UNKNOWN")

    def test_incomplete_adb_read_is_rejected(self):
        start = "ro.product.device=topaz\n"
        complete = start + "ORCA_READ_COMPLETE\n"
        for status, output in ((0, start), (0, complete + "partial"), (255, start), (1, complete)):
            reply = subprocess.CompletedProcess([], status, stdout=output)
            with self.subTest(status=status, output=output), patch.object(subprocess, "run", return_value=reply):
                with self.assertRaisesRegex(ValueError, "authorized USB"):
                    topaz_unit.read_usb()

    def test_r10_and_overlay_are_pinned(self):
        pin = topaz_unit.PROFILE
        self.assertTrue(pin["release"].endswith("-g" + pin["commit"][:12]))
        self.assertEqual(pin["repository"], topaz.PINS["zepharo"]["repository"])
        self.assertIn(topaz.PINS["tnf_dts"]["commit"], kernel.SPEC["board_probe"]["reference"])
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "Makefile").write_text("wrong revision")
            with self.assertRaisesRegex(ValueError, "unrecognized Zepharo"):
                topaz_unit.check_reference({}, Path(tmp))

    def test_board_id_requires_a_single_pair(self):
        prop = "qcom,board-id = <0x30022 0>;"
        self.assertEqual(topaz.overlay_board_id(prop), [0x30022, 0])
        self.assertEqual(topaz.overlay_board_id("qcom,board-id=<131106 1>;"), [0x20022, 1])
        for invalid in ("", prop + prop, "qcom,board-id = <0x30022>;", "qcom,board-id = <1 0>, <2 0>;"):
            with self.assertRaises(ValueError):
                topaz.overlay_board_id(invalid)

    def test_matching_soc_is_insufficient_for_nfc(self):
        def pair(board):
            return {"merged": True, "common_msm_ids": [518], "compatible": ["sm,sm5602", "focaltech,fts"],
                    "board": {"board_id": [board, 0]}, "display": {"board_id": [board, 0]}}

        match, control = pair(0x30022), pair(0x20022)
        match["compatible"].append("st,st21nfc")
        variants = {"topaz-sm5602": match, "tapas-sm5602": control}
        sample = {"pins": topaz.PINS, "zepharo": {"tnf": variants}}
        self.assertTrue(topaz_unit.check_overlay(sample))
        for target, key, value in ((match, "common_msm_ids", [586]), (control, "merged", False),
                                   (match, "display", control["display"]), (control, "board", match["board"]),
                                   (match, "compatible", control["compatible"]),
                                   (control, "compatible", match["compatible"])):
            with self.subTest(key=key, value=value):
                old = target[key]
                target[key] = value
                self.assertFalse(topaz_unit.check_overlay(sample))
                target[key] = old

    def test_iio_provider_aliases(self):
        result = topaz.channel_report("<&a PSY_IIO_A>, <&b PSY_IIO_B>",
                                      {"PSY_IIO_A": 1, "PSY_IIO_B": 2}, {"PSY_IIO_C": 1, "PSY_IIO_B": 3})
        self.assertEqual(result["missing_by_provider"], {"a": ["PSY_IIO_A"]})
        self.assertEqual(result["reused_ids"]["PSY_IIO_A"]["candidate_names"], ["PSY_IIO_C"])
        self.assertIn("PSY_IIO_B", result["changed_ids"])
        with self.assertRaises(ValueError):
            topaz.iio_channels("#define PSY_IIO_A 1\n#define PSY_IIO_A 2")

    def test_panel_packet_bounds(self):
        # Synthetic MDSS packet with one data byte, no vendor commands.
        packet = bytes([0x39, 1, 0, 0, 15, 0, 1, 0])
        self.assertEqual(topaz_panels.packets(packet * 2)["wait_ms"], 30)
        for bad in (b"", packet[:-1], packet + b"x", packet[:5] + b"\xff\xff\0",
                    b"\x39\0" + packet[2:], b"\x99" + packet[1:]):
            with self.assertRaises(ValueError):
                topaz_panels.packets(bad)
        with self.assertRaises(ValueError):
            topaz_panels.cells("reg = <1>;\nreg = <2>;", "reg")
