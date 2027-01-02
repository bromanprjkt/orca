"""Check the Topaz FIFO binding and execute the production GENI receive path."""

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
DRIVERS = ROOT / 'device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom'
PATCH = ROOT / 'build/kernel/topaz-geni-uart.patch'
SOURCE = 'drivers/tty/serial/qcom_geni_serial.c'


class TopazUartTests(unittest.TestCase):
    def test_fifo_binding_has_a_pinned_driver_and_is_not_a_console(self):
        overlay = (DRIVERS / 'topaz-radio.dtso').read_text()
        uart = overlay.split('&{/soc/qcom,qupv3_0_geni_se@4ac0000/qcom,qup_uart@4a8c000}', 1)[1]
        self.assertIn('compatible = "xiaomi,topaz-geni-uart-fifo";', uart)
        self.assertNotIn('compatible = "qcom,geni-debug-uart"', uart)
        self.assertNotIn('compatible = "qcom,geni-uart"', uart)
        self.assertIn('topaz_input_remove(qup, "iommus")', (DRIVERS / 'topaz-input.c').read_text())
        spec = json.loads((ROOT / 'build/kernel/linux.json').read_text())['topaz_uart']
        self.assertEqual(set(spec['input_sha256']), set(spec['patched_sha256']))
        self.assertIn(SOURCE, spec['input_sha256'])
        self.assertIn('"topaz_uart": ((), "topaz-geni-uart.patch")',
                      (ROOT / 'scripts/build/kernel.py').read_text())
        for values in (spec['input_sha256'], spec['patched_sha256']):
            self.assertTrue(all(re.fullmatch('[0-9a-f]{64}', value) for value in values.values()))

    def test_production_receive_and_mode_selection_without_console(self):
        location = os.environ.get('ORCA_GENI_UART_TREE')
        if not location:
            self.skipTest('ORCA_GENI_UART_TREE supplies the pinned patched GENI driver')
        source = (Path(location) / SOURCE).read_text()
        expected = json.loads((ROOT / 'build/kernel/linux.json').read_text())['topaz_uart']
        self.assertEqual(hashlib.sha256(source.encode()).hexdigest(), expected['patched_sha256'][SOURCE])
        self.assertNotIn('#ifdef CONFIG_SERIAL_QCOM_GENI_CONSOLE\nstatic void handle_rx_console(', source)
        begin = source.index('static void handle_rx_console(')
        end = source.index('#ifdef CONFIG_SERIAL_QCOM_GENI_CONSOLE', begin)
        receive = source[begin:end]
        descriptors = []
        for name in ('qcom_geni_uart_data', 'topaz_geni_uart_fifo_data', 'sa8255p_qcom_geni_uart_data'):
            start = source.index('static const struct qcom_geni_device_data ' + name + ' = {')
            descriptors.append(source[start:source.index('};', start) + 2])
        start = source.index('/* A non-console port can use FIFO')
        selection = source[source.index('uport->ops =', start):source.index('port->se.dev =', start)]
        allocation = re.search(r'if \(([^\n]+)\) \{\n\t\tport->rx_buf = devm_kzalloc', source)
        self.assertIsNotNone(allocation)
        self.assertEqual(allocation[1], 'data->mode == GENI_SE_DMA')
        generated = '\n'.join(descriptors) + '\n' + receive + '\n' + (
            'static void select_mode(struct uart_port *uport, '
            'const struct qcom_geni_device_data *data) {\n' + selection + '}\n')
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder / 'uart-production.h').write_text(generated)
            binary = folder / 'uart-test'
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I', folder,
                            Path(__file__).with_name('topaz_uart_test.c'), '-o', binary],
                           check=True, timeout=15)
            result = subprocess.run([binary], check=True, capture_output=True, text=True, timeout=5)
            self.assertIn('GENI FIFO binary RX, partial words and DMA separation passed', result.stdout)


if __name__ == '__main__':
    unittest.main()
