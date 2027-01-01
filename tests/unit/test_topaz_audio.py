"""Check the bounded Khaje GPR adapter without starting an audio DSP."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
AUDIO = ROOT / "device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom"


class TopazAudioTests(unittest.TestCase):
    def test_overlay_uses_gpr_domain_and_services(self):
        text = (AUDIO / "topaz-audio.dtso").read_text()
        for value in ('qcom,domain = <2>', 'qcom,glink-channels = "adsp_apps"',
                      'compatible = "qcom,q6apm"', 'compatible = "qcom,q6prm"',
                      'compatible = "qcom,q6prm-lpass-clocks"'):
            self.assertIn(value, text)
        self.assertIn('service@1 {', text)
        self.assertIn('service@2 {', text)
        self.assertNotIn('qcom,apr', text)
        self.assertNotIn('apr_audio_svc', text)
        self.assertNotIn('qcom,protection-domain', text)

    def test_adapter_prepares_manual_pas_and_preserves_dma_ownership(self):
        source = (AUDIO / "topaz-audio.c").read_text()
        overlay = (AUDIO / "topaz-audio.dtso").read_text()
        self.assertIn('topaz_audio_check(fdt, &board)', source)
        self.assertIn('topaz_audio_overlay(overlay, &board)', source)
        self.assertIn('of_changeset_detach_node', source)
        self.assertIn('of_changeset_revert', source)
        self.assertIn('topaz_audio_pas_check(fdt, &pas)', source)
        self.assertIn('topaz_audio_pas_live(fdt, &pas)', source)
        self.assertIn('manual boot, DMA disabled', source)
        self.assertIn('of_reserved_mem_lookup', source)
        self.assertIn('memblock_is_nomap', source)
        self.assertEqual(overlay.count('status = "disabled"'), 2)
        self.assertNotRegex(source + overlay,
                            r'\b(?:qcom_scm|qcom_pas|rproc_boot|regmap_write|write[lqbw]|'
                            r'regulator_enable|clk_prepare_enable|request_firmware)\s*\(')
        for value in ('sm6115', 'qrb2210', 'wcd937', 'aw87', 'wsa88', 'bmi323'):
            self.assertNotIn(value, source + overlay)

    def test_legacy_contract_is_explicit(self):
        text = (AUDIO / "topaz-audio-fdt.h").read_text()
        for value in ('qcom,khaje-adsp-pas', 'qcom,gpr', 'adsp_apps',
                      'qcom,spf_core', 'qcom,audio_prm', 'qcom,audio-pkt',
                      'apr_audio_svc', 'qcom,msm-audio-ion', '0x1c1'):
            self.assertIn(value, text)
        self.assertIn('topaz_bootfb_fdt(fdt)', text)
        self.assertIn('qcom,domain', text)
        self.assertNotRegex(text, r'of_device_is_compatible|of_overlay_fdt_apply')

    def test_live_pas_requires_linux_reservation_and_provider_handles(self):
        library = Path(os.environ.get("ORCA_LIBFDT_SOURCE", "/usr/include"))
        if not (library / "libfdt.h").is_file():
            self.skipTest("libfdt headers are needed for the live resource fixture")
        source = (AUDIO / "topaz-audio.c").read_text()
        begin = source.index("static const char *__init topaz_audio_pas_live(")
        end = source.index("static int __init topaz_audio_remove_legacy(", begin)
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder / "audio-live-production.h").write_text(source[begin:end])
            binary = folder / "audio-live-test"
            subprocess.run(["cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                            "-I", library, "-I", AUDIO, "-I", folder,
                            Path(__file__).with_name("topaz_audio_live_test.c"), "-o", binary],
                           check=True, timeout=15)
            subprocess.run([binary], check=True, timeout=5)

    def test_production_fdt_decoder(self):
        location = os.environ.get("ORCA_LIBFDT_SOURCE")
        if not location:
            self.skipTest("ORCA_LIBFDT_SOURCE is needed for the libfdt fixture")
        library = Path(location)
        compiler = shutil.which("cc")
        dtc = os.environ.get("ORCA_DTC") or shutil.which("dtc")
        self.assertIsNotNone(compiler, "host C compiler is missing")
        self.assertIsNotNone(dtc, "host dtc is missing")
        names = ("fdt", "fdt_ro", "fdt_rw", "fdt_wip", "fdt_sw",
                 "fdt_empty_tree", "fdt_overlay", "fdt_strerror", "fdt_addresses")
        for name in names:
            self.assertTrue((library / (name + ".c")).is_file(), name)
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            binary, overlay = folder / "audio-fdt-test", folder / "audio.dtbo"
            subprocess.run([dtc, "-@", "-I", "dts", "-O", "dtb", "-o", overlay,
                            AUDIO / "topaz-audio.dtso"], check=True, timeout=10)
            subprocess.run([compiler, "-std=c11", "-O1", "-D_GNU_SOURCE", "-Wall", "-Wextra",
                            "-Werror", "-I", library, "-I", AUDIO,
                            Path(__file__).with_name("topaz_audio_fdt_test.c"),
                            *[library / (name + ".c") for name in names],
                            "-o", binary], check=True, timeout=30)
            result = subprocess.run([binary, overlay], check=False, capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertRegex(result.stdout, r"GPR fixture passed \d+ checks")


if __name__ == "__main__":
    unittest.main()
