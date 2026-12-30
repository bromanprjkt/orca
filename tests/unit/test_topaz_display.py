"""Run the production display selection against isolated sysfs fixtures."""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class TopazDisplayTests(unittest.TestCase):
    def select(self, driver=None):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            sysfs, dev, state = (base / name for name in ("drm", "dev", "run"))
            for path in (sysfs, dev, state):
                path.mkdir()
            if driver:
                target = base / driver
                target.mkdir()
                device = sysfs / "card0/device"
                device.mkdir(parents=True)
                (device / "driver").symlink_to(target)
                (dev / "card0").symlink_to("/dev/null")
            source = (ROOT / "system/userdebug/topaz-session.sh").read_text()
            start = source.index("for card in /sys/class/drm/card[0-9]; do")
            block = source[start:source.index("\nexport QT_PLUGIN_PATH", start)]
            for original, fixture in (("/sys/class/drm", sysfs), ("/dev/dri", dev), ("/run/orca", state)):
                block = block.replace(original, str(fixture))
            # Record permission operations without changing the fixture character device.
            command = ("set -eu\nchmod() { printf 'chmod %s\\n' \"$*\"; }\n"
                       "chown() { printf 'chown %s\\n' \"$*\"; }\n"
                       "export ORCA_DISPLAY_BACKEND=fbdev\n" + block
                       + "\nprintf 'backend=%s\\ndrm=%s\\n' \"$ORCA_DISPLAY_BACKEND\" \"${QT_QPA_FB_DRM:-0}\"\n")
            result = subprocess.run(["sh", "-c", command], check=True, capture_output=True,
                                    text=True, env={"PATH": os.environ["PATH"]}, timeout=5)
            config = state / "kms.json"
            return result.stdout, json.loads(config.read_text()) if config.exists() else None

    def test_simpledrm_uses_the_upstream_dumb_buffer_backend(self):
        output, config = self.select("simple-framebuffer")
        self.assertIn("backend=drm-dumb\ndrm=1\n", output)
        self.assertIn("chmod 600", output)
        self.assertIn("chown nobody", output)
        self.assertTrue(config["device"].endswith("/dev/card0"))
        self.assertEqual(set(config), {"device"})

    def test_missing_or_unrelated_drm_device_keeps_fbdev(self):
        for driver in (None, "unrelated-driver"):
            with self.subTest(driver=driver):
                output, config = self.select(driver)
                self.assertEqual(output, "backend=fbdev\ndrm=0\n")
                self.assertIsNone(config)

    def test_fallback_and_input_discovery_preserve_a_diagnostic_path(self):
        source = (ROOT / "system/userdebug/topaz-session.sh").read_text()
        self.assertIn("unset QT_QPA_FB_DRM QT_QPA_EGLFS_KMS_CONFIG", source)
        self.assertIn("/run/orca/drm-startup.log", source)
        self.assertIn("QT_QUICK_BACKEND=software", source)
        loop = source[source.index("for second in"):source.index("stage='Framebuffer fb0")]
        self.assertIn("find_keys", loop)
        self.assertIn('"$keys" -ge 3', loop)
        self.assertIn("gpio-keys|gpio_keys)", source)
