"""Exercise the authenticated MDT64 path with synthetic modem images."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
DEVICE = ROOT / "device/xiaomi/redmi-note-12-4g/kernel"


class TopazRadioTests(unittest.TestCase):
    def test_storage_suppliers_have_handles_without_dtc_symbols(self):
        dtc = os.environ.get('ORCA_DTC') or shutil.which('dtc')
        if not dtc:
            self.skipTest('host dtc is needed for the production overlay check')
        source = DEVICE / 'drivers/firmware/qcom/topaz-ufs.dtso'
        result = subprocess.run([dtc, '-I', 'dts', '-O', 'dts', source],
                                capture_output=True, text=True, check=True, timeout=10)
        for name in ('clock-controller', 'l9'):
            body = result.stdout.split(name + ' {', 1)[1].split('};', 1)[0]
            self.assertRegex(body, r'phandle = <0x[1-9a-f][0-9a-f]*>;', name)

    def test_bluetooth_baud_has_exact_geni_sampling_clocks(self):
        clock = (DEVICE / "drivers/clk/qcom/gcc-khaje.c").read_text()
        table = clock.split("static const struct freq_tbl qup_rates[] = {", 1)[1].split("};", 1)[0]
        frequencies = [int(value) for value in re.findall(r"F\((\d+),", table)]
        overlay = (DEVICE / "drivers/firmware/qcom/topaz-radio.dtso").read_text()
        baud = int(re.search(r"max-speed = <(\d+)>;", overlay)[1])
        for sampling in (16, 32):
            with self.subTest(sampling=sampling):
                self.assertTrue(any(rate >= baud * sampling and rate % (baud * sampling) == 0
                                    for rate in frequencies))

    def test_elf64_dispatch_preserves_existing_elf32_loader(self):
        source = (ROOT / "build/kernel/mdt-elf64-khaje.patch").read_text()
        loader = source.split("--- a/drivers/remoteproc/", 1)[0]
        removed = [line for line in loader.splitlines() if line.startswith("-") and not line.startswith("---")]
        self.assertEqual(removed, [])
        self.assertIn("fw->data[EI_CLASS] == ELFCLASS64", loader)
        self.assertIn("qcom_mdt64_pas_load(ctx, fw, firmware, reloc_base)", loader)
        self.assertFalse(any(line.startswith("-") and "auth_reset" in line for line in source.splitlines()))

    def test_mdt64_validates_metadata_and_carveout_before_pas(self):
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / "mdt64"
            subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                            "-I", DEVICE / "include", "-I", DEVICE / "drivers/soc/qcom",
                            Path(__file__).with_name("qcom_mdt_elf64_test.c"),
                            "-o", binary], check=True, timeout=30)
            subprocess.run([binary], check=True, timeout=5)

    def test_live_suppliers_require_phandles_for_consumers(self):
        source = (DEVICE / "drivers/firmware/qcom/topaz-radio.c").read_text()
        begin = source.index("static bool __init topaz_radio_live(")
        end = source.index("static int __init topaz_radio_remove(", begin)
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / "radio-live-production.h").write_text(source[begin:end])
            binary = folder / "radio-live"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-I", folder, Path(__file__).with_name("topaz_radio_live_test.c"),
                            "-o", binary], check=True, timeout=15)
            subprocess.run([binary], check=True, timeout=5)


if __name__ == "__main__":
    unittest.main()
