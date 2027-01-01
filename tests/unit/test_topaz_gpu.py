"""Check the Khaje GPU port and the bounded USB PHY tuning decoder."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import kernel


class TopazGpuTests(unittest.TestCase):
    def test_runtime_opp_requests_the_locked_khaje_memory_bandwidth(self):
        pin = kernel.SPEC["adreno_khaje"]["bandwidth"]
        self.assertEqual(pin["gpu_hz"], 320000000)
        self.assertEqual(pin["ddr_table_index"], 2)
        self.assertEqual(pin["ddr_mhz"], 547)
        peak = 547 * 1000000 * 8 // 1024
        average = (25 * peak // 100000) * 1000
        self.assertEqual(pin["peak_kBps"], peak)
        self.assertEqual(pin["average_kBps"], average)
        text = kernel.TOPAZ_GPU[2].read_text()
        opp = text.split("opp-320000000 {", 1)[1].split("};", 1)[0]
        self.assertRegex(opp, rf"opp-peak-kBps = <{peak}>;")
        self.assertRegex(opp, rf"opp-avg-kBps = <{average}>;")
        self.assertEqual(re.findall(r"opp-hz = /bits/ 64 <(\d+)>", text), ["320000000"])
        self.assertIn("opp-supported-hw = <0x7>", opp)
        for name in ("kgsl_bus.c", "adreno.c"):
            self.assertRegex(pin["reference_sha256"][name], r"^[0-9a-f]{64}$")

    def test_adreno_initialization_errors_identify_the_failing_stage(self):
        text = (kernel.KERNEL / "adreno-khaje.patch").read_text()
        for stage in ("GPU address space", "Adreno core", "Adreno GMU", "Adreno UBWC"):
            self.assertIn(stage, text)
        for name in ("drivers/gpu/drm/msm/msm_gpu.c", "drivers/gpu/drm/msm/adreno/a6xx_gpu.c"):
            self.assertIn("+++ b/" + name + "\n", text)
            self.assertIn(name, kernel.SPEC["adreno_khaje"]["patched_sha256"])

    def test_ubwc_port_matches_the_khaje_a610_layout(self):
        text = (kernel.KERNEL / "adreno-khaje.patch").read_text()
        marker = "+++ b/drivers/soc/qcom/ubwc_config.c\n"
        self.assertIn(marker, text)
        section = text.split(marker, 1)[1]
        additions = "\n".join(line[1:] for line in section.splitlines()
                              if line.startswith("+") and not line.startswith("+++"))
        for compatible in ("qcom,khaje", "qcom,sm6225"):
            self.assertIn('.compatible = "' + compatible + '", .data = &ubwc_1_0_hbb14', additions)
        pin = kernel.SPEC["adreno_khaje"]
        for field in ("upstream_sha256", "patched_sha256"):
            self.assertRegex(pin[field]["drivers/soc/qcom/ubwc_config.c"], r"^[0-9a-f]{64}$")
        self.assertEqual(kernel.objects_for("topaz")["QCOM_UBWC_CONFIG"],
                         "drivers/soc/qcom/ubwc_config.o")

    def test_gpu_cooling_is_built_and_has_two_dt_cells(self):
        for config in (kernel.inputs("topaz"), (kernel.KERNEL / "topaz-userdebug.config").read_text()):
            values = kernel.parse_config(config)
            for option in ("PM_DEVFREQ", "DEVFREQ_GOV_SIMPLE_ONDEMAND", "DEVFREQ_THERMAL",
                           "QCOM_UBWC_CONFIG"):
                self.assertEqual(values.get(option), "y", option)
        for path, marker in ((kernel.TOPAZ_GPU[2], "qcom,kgsl-3d0@5900000 {"),
                             (kernel.TREE / "khaje-gpu.dtsi", "gpu: gpu@5900000 {")):
            body = path.read_text().split(marker, 1)[1].split("zap-shader {", 1)[0]
            self.assertIn("#cooling-cells = <2>;", body)

    def test_legacy_smmu_reference_and_bounded_diagnostics(self):
        pin = kernel.SPEC["topaz_gpu"]
        self.assertIn("/dde629307b13e953b8a91391de4ab022fc32b869/", pin["legacy_smmu_reference"])
        self.assertTrue(pin["legacy_smmu_reference"].endswith("/qcom/msm-arm-smmu-bengal.dtsi"))
        self.assertEqual(pin["legacy_smmu_sha256"],
                         "2e04826fabe56ace1e990afdb9b458d23cb212ca5f1c451c7da1bb8ba3327a57")
        source = kernel.TOPAZ_GPU[0].read_text()
        self.assertIn('topaz_fdt_log_path(fdt, "GPU SMMU", "/soc/kgsl-smmu@0x59a0000")', source)
        helper = (kernel.TOPAZ_INPUT[0].parent / "topaz-fdt-log.h").read_text()
        self.assertIn("j < 16", helper)
        for name in ("#iommu-cells", "#global-interrupts", "qcom,num-smr-override",
                     "qcom,num-context-banks-override", "interrupts-extended"):
            self.assertIn('"' + name + '"', helper)

    def test_catalog_preserves_bengal_and_adds_khaje_identity(self):
        text = (kernel.KERNEL / "adreno-khaje.patch").read_text()
        additions = "\n".join(line[1:] for line in text.splitlines()
                              if line.startswith("+") and not line.startswith("+++"))
        self.assertIn("ADRENO_CHIP_IDS(0x06010001)", additions)
        self.assertIn('.machine = "qcom,khaje"', additions)
        bins = re.findall(r"\{ (\d+),\s+(\d+) \}", additions)
        self.assertEqual(bins, [("0", "0"), ("235", "1"), ("216", "2")])
        self.assertIn('"a630_sqe.fw"', additions)
        self.assertIn('"a610_zap.mdt"', additions)
        self.assertFalse(any(line.startswith("-") and not line.startswith("---")
                             for line in text.splitlines()))

    def test_smmu_compatible_additions_keep_enum_indentation(self):
        text = (kernel.KERNEL / "adreno-khaje.patch").read_text()
        header = "--- a/Documentation/devicetree/bindings/iommu/arm,smmu.yaml\n"
        lines = text.split(header, 1)[1].splitlines()
        additions = [i for i, line in enumerate(lines)
                     if line.startswith("+") and line[1:].lstrip() == "- qcom,sm6225-smmu-500"]
        self.assertEqual(len(additions), 4)
        for index in additions:
            with self.subTest(line=index + 1):
                added = re.fullmatch(r"( +)- qcom,sm6225-smmu-500", lines[index][1:])
                self.assertIsNotNone(added)
                for sibling in (lines[index - 1], lines[index + 1]):
                    self.assertTrue(sibling.startswith(" "))
                    match = re.fullmatch(r"( +)- qcom,sm[0-9]+-smmu-500", sibling[1:])
                    self.assertIsNotNone(match)
                    self.assertEqual(added[1], match[1])

    def test_smmu_binding_matches_khaje_clock_names(self):
        text = (kernel.KERNEL / "adreno-khaje.patch").read_text()
        additions = "\n".join(line[1:] for line in text.splitlines()
                              if line.startswith("+") and not line.startswith("+++"))
        condition = "            - const: qcom,sm6225-smmu-500\n"
        self.assertIn(condition, additions)
        rule = additions.split(condition, 1)[1].split("clock-names:", 1)[1].split("\n\n", 1)[0]
        names = re.findall(r"- const: ([a-z_]+)", rule)
        self.assertEqual(names, ["mem", "iface", "ahb", "hlos"])
        for source, marker in ((kernel.TREE / "khaje-gpu.dtsi", "adreno_smmu: iommu@59a0000 {"),
                               (kernel.TOPAZ_GPU[2], "&{/soc/kgsl-smmu@0x59a0000} {")):
            with self.subTest(source=source.name):
                body = source.read_text().split(marker, 1)[1].split("};", 1)[0]
                clocks = re.search(r"clock-names = ([^;]+);", body)
                self.assertIsNotNone(clocks)
                self.assertEqual(re.findall(r'"([^"]+)"', clocks[1]), names)

    def test_catalog_is_built_with_the_driver(self):
        catalog = "drivers/gpu/drm/msm/adreno/a6xx_catalog.o"
        for profile in kernel.BOARDS:
            targets = kernel.object_targets(profile)
            self.assertEqual(targets[catalog], "DRM_MSM")
            self.assertIn(kernel.objects_for(profile)["DRM_MSM"], targets)
        self.assertNotIn(catalog, kernel.object_targets("virt"))
        with patch.dict(kernel.SPEC["additional_objects"]["khaje"], DRM_MSM=[catalog, catalog]):
            with self.assertRaisesRegex(ValueError, "duplicate"):
                kernel.object_targets("topaz")
        with patch.dict(kernel.SPEC["additional_objects"]["khaje"], UNKNOWN=[catalog]):
            with self.assertRaisesRegex(ValueError, "built-in"):
                kernel.object_targets("topaz")

    def test_rpm_uses_confirmed_resources(self):
        patch_text = (kernel.KERNEL / "rpmpd-khaje.patch").read_text()
        self.assertIn("[SM6225_VDDCX] = &cx_rwcx0_lvl", patch_text)
        self.assertIn("[SM6225_VDDMX] = &mx_rwmx0_lvl", patch_text)
        self.assertIn('"qcom,sm6225-rpmpd"', patch_text)
        self.assertEqual(kernel.SPEC["rpm_power"]["resources"],
                         {"VDDCX": ["rwcx", 0], "VDDMX": ["rwmx", 0]})
        self.assertIn("QCOM_RPMPD", kernel.objects_for("topaz"))

    def test_gpu_compile_tree_keeps_dependencies_inactive(self):
        text = (kernel.TREE / "khaje-gpu.dtsi").read_text()
        for node in ("gpu@5900000", "gmu@596a000", "clock-controller@5990000",
                     "iommu@59a0000", "efuse@1b40000"):
            body = text.split(node + " {", 1)[1].split("};", 1)[0]
            self.assertIn('status = "disabled";', body)
        self.assertEqual(re.findall(r"opp-hz = /bits/ 64 <(\d+)>", text), ["320000000"])
        self.assertIn("opp-supported-hw = <0x7>", text)
        self.assertIn("<&rpmpd_opp_low_svs>", text)
        self.assertIn('firmware-name = "qcom/xiaomi/topaz/a610_zap.mdt"', text)
        self.assertNotIn("qcom,qrb4210", text)
        self.assertIn('"khaje-gpu.dtsi"', (kernel.TREE / "khaje.dtsi").read_text())
        self.assertIn(kernel.TREE / "khaje-gpu.dtsi", kernel.SOURCES)

    def test_phy_tuning_bounds(self):
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / "femto-tuning-test"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", kernel.USB_PHY[0].parent,
                            ROOT / "tests/kernel/femto_tuning_test.c", "-o", binary], check=True)
            subprocess.run([binary], check=True, timeout=5)

    def test_phy_keeps_legacy_tuning_and_corrects_refclk_mask(self):
        text = (kernel.KERNEL / "usb-phy-khaje.patch").read_text()
        self.assertIn("+\t\t\t\t\tREFCLK_SEL_MASK, REFCLK_SEL_DEFAULT);", text)
        self.assertIn("qcom_snps_hsphy_valid_override(seq, count)", text)
        self.assertIn('"qcom,param-override-seq"', text)
        self.assertIn('"qcom,sm6225-usb-hs-phy"', kernel.TOPAZ_USB[0].read_text())
