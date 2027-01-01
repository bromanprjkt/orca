"""Verify the separate Khaje ELF32 ADSP PAS and LPI domain port."""

import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
DEVICE = ROOT / "device/xiaomi/redmi-note-12-4g/kernel"
PATCH = ROOT / "build/kernel/audio-pas-khaje.patch"


def initializer(source, name):
    pattern = r"static (?:const )?struct [^\n]+\b" + re.escape(name) + r"(?:\[\])? = \{.*?^\};"
    match = re.search(pattern, source, re.MULTILINE | re.DOTALL)
    if not match:
        raise ValueError("missing production initializer " + name)
    return match[0] + "\n"


class TopazAudioPasTests(unittest.TestCase):
    def test_patch_adds_an_independent_elf32_descriptor(self):
        text = PATCH.read_text()
        added = "\n".join(line[1:] for line in text.splitlines()
                          if line.startswith("+") and not line.startswith("+++"))
        for value in ('sm6225_adsp_resource', '.pas_id = 1', '.crash_reason_smem = 423',
                      '.uses_elf64 = false', '.auto_boot = false', '"lcx", "lmx", NULL',
                      '.proxy_pd_state = RPM_SMD_LEVEL_TURBO', '"qcom,sm6225-adsp-pas"'):
            self.assertIn(value, added)
        self.assertNotIn('.load_state =', added)
        self.assertNotIn('"qcom,sm6115-adsp-pas"', added)
        self.assertNotIn('"adsp2.mdt"', added)

    def test_patch_changes_data_and_binding_only(self):
        text = PATCH.read_text()
        deleted = [line for line in text.splitlines()
                   if line.startswith("-") and not line.startswith("---")]
        self.assertEqual(deleted, ['-#include <dt-bindings/power/qcom,sm6225-rpmpd.h>'])
        for name in ('qcom_pas_start(', 'qcom_pas_stop(', 'qcom_pas_load(',
                     'qcom_pas_handover(', 'qcom_pas_pds_enable(', 'qcom_pas_shutdown('):
            self.assertNotIn(name, text)
        self.assertIn('[SM6225_VDD_LPI_CX] = &lpi_cx_rwlc0_lvl', text)
        self.assertIn('[SM6225_VDD_LPI_MX] = &lpi_mx_rwlm0_lvl', text)

    def test_audio_header_preserves_existing_ids(self):
        text = (DEVICE / "include/dt-bindings/power/qcom,sm6225-audio-rpmpd.h").read_text()
        self.assertIn('#include <dt-bindings/power/qcom,sm6225-rpmpd.h>', text)
        self.assertRegex(text, r'#define SM6225_VDD_LPI_CX\s+6\b')
        self.assertRegex(text, r'#define SM6225_VDD_LPI_MX\s+7\b')
        self.assertNotRegex(text, r'#define SM6225_VDD(?:CX|MX)\b')

    def test_compiled_production_initializers(self):
        location = os.environ.get("ORCA_ADSP_PAS_TREE")
        linux = os.environ.get("ORCA_LINUX_SOURCE")
        if not location or not linux:
            self.skipTest("ORCA_ADSP_PAS_TREE and ORCA_LINUX_SOURCE supply the patched kernel inputs")
        source = Path(location)
        pas = (source / "drivers/remoteproc/qcom_q6v5_pas.c").read_text()
        power = (source / "drivers/pmdomain/qcom/rpmpd.c").read_text()
        generated = "".join(initializer(text, name) for text, name in (
            (pas, "sm6225_adsp_resource"), (pas, "sm6225_mpss_resource"),
            (power, "lpi_cx_rwlc0_lvl"), (power, "lpi_mx_rwlm0_lvl"),
            (power, "sm6225_rpmpds"), (power, "sm6225_desc")))
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder / "audio-pas-production.h").write_text(generated)
            binary = folder / "audio-pas-test"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", folder,
                            "-I", DEVICE / "include", "-I", Path(linux) / "include",
                            Path(__file__).with_name("topaz_audio_pas_test.c"), "-o", binary],
                           check=True, timeout=15)
            result = subprocess.run([binary], capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("production descriptor and RPM resource checks passed", result.stdout)


if __name__ == "__main__":
    unittest.main()
