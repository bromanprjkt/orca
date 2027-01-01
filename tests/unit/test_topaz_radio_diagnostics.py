"""Compile production radio diagnostics with fake suppliers and firmware events."""

from pathlib import Path
import os
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
DRIVERS = ROOT / "device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom"


class RadioDiagnosticsTests(unittest.TestCase):
    def test_snoc_probe_preserves_suppliers_and_waits_for_firmware_readiness(self):
        location = os.environ.get("ORCA_ATH10K_SNOC_TREE")
        if not location:
            self.skipTest("ORCA_ATH10K_SNOC_TREE supplies the patched SNOC source")
        source = (Path(location) / "drivers/net/wireless/ath/ath10k/snoc.c").read_text()
        sections = []
        for first, last in (
                ("static const char * const ath10k_regulators[]", "static void ath10k_snoc_htc_tx_cb"),
                ("int ath10k_snoc_fw_indication(", "static int ath10k_snoc_setup_resource("),
                ("static int ath10k_snoc_probe(", "static int ath10k_snoc_free_resources(")):
            begin = source.index(first)
            sections.append(source[begin:source.index(last, begin)])
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder / "radio-snoc-production.h").write_text("\n".join(sections))
            binary = folder / "radio-snoc"
            subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                            "-I", folder, Path(__file__).with_name("topaz_radio_snoc_test.c"),
                            "-o", binary], check=True, timeout=15)
            result = subprocess.run([binary], capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("SNOC supplier failures and firmware readiness passed", result.stdout)

    def test_pas_probe_reports_failed_stage_and_preserves_unwind(self):
        location = os.environ.get("ORCA_ADSP_PAS_TREE")
        if not location:
            self.skipTest("ORCA_ADSP_PAS_TREE supplies the patched PAS source")
        source = (Path(location) / "drivers/remoteproc/qcom_q6v5_pas.c").read_text()
        begin = source.index("static int qcom_pas_probe(")
        end = source.index("static void qcom_pas_remove(", begin)
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder / "radio-probe-production.h").write_text(source[begin:end])
            binary = folder / "radio-probe"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", folder, Path(__file__).with_name("topaz_radio_probe_test.c"),
                            "-o", binary], check=True, timeout=15)
            result = subprocess.run([binary], capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("PAS probe stages and cleanup passed", result.stdout)

    def test_production_rejection_reports_bound_cells_and_use_public_fields(self):
        source = (DRIVERS / "topaz-radio.c").read_text()
        begin = source.index("static void __init topaz_radio_report_cells(")
        end = source.index("static int __init topaz_radio_init(", begin)
        header = (DRIVERS / "topaz-radio-fdt.h").read_text()
        paths = "\n".join(re.findall(r"^#define TOPAZ_(?:BT|UART)_PATH .+$",
                                       header, re.MULTILINE))
        self.assertEqual(len(paths.splitlines()), 2)
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder / "radio-report-production.h").write_text(paths + "\n" + source[begin:end])
            binary = folder / "radio-report"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", folder, Path(__file__).with_name("topaz_radio_report_test.c"),
                            "-o", binary], check=True, timeout=15)
            result = subprocess.run([binary], capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("bounded public radio diagnostics passed", result.stdout)


if __name__ == "__main__":
    unittest.main()
