"""Run the production display selection against isolated sysfs fixtures."""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class TopazDisplayTests(unittest.TestCase):
    def test_adreno_requires_matching_device_and_firmware_and_keeps_cpu_fallback(self):
        source = (ROOT / "system/userdebug/topaz-session.sh").read_text()
        block = source[source.index("find_adreno() {"):source.index("\nif find_adreno;")]
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            drm = base / "drm"
            node = drm / "renderD128"
            gpu = base / "5900000.gpu"
            fw = base / "fw/qcom"
            for folder in (node, base / "dev", gpu, base / "adreno", fw / "xiaomi/topaz"):
                folder.mkdir(parents=True)
            (node / "device").symlink_to(gpu)
            (gpu / "driver").symlink_to(base / "adreno")
            (base / "dev/renderD128").symlink_to("/dev/null")
            for name, target in (("/sys/class/drm", drm), ("/lib/firmware", base / "fw"), ("/dev/dri", base / "dev")):
                block = block.replace(name, str(target))
            command = '''set -eu
log() { echo "$*"; }
unset QT_WAYLAND_CLIENT_BUFFER_INTEGRATION
export ORCA_DISPLAY_BACKEND=drm-dumb QT_QUICK_BACKEND=software QT_QPA_FB_DRM=1 kms_card=card0
run_shell() { echo "$ORCA_DISPLAY_BACKEND $QSG_RHI_BACKEND $ORCA_KMS_CARD $QT_WAYLAND_CLIENT_BUFFER_INTEGRATION"; return 1; }
''' + block + '''
if find_adreno; then run_adreno || :; fi
echo "$ORCA_DISPLAY_BACKEND $QT_QUICK_BACKEND $QT_QPA_FB_DRM ${QT_WAYLAND_CLIENT_BUFFER_INTEGRATION-unset}"
'''

            def attempt():
                return subprocess.check_output(["sh", "-c", command], text=True, timeout=5)

            self.assertIn("missing a630_sqe.fw", attempt())
            (fw / "a630_sqe.fw").write_text("fixture")
            self.assertIn("missing a610_zap.mdt", attempt())
            (fw / "xiaomi/topaz/a610_zap.mdt").write_text("fixture")
            self.assertEqual(attempt(), "adreno-simpledrm opengl card0 linux-dmabuf-v1\ndrm-dumb software 1 unset\n")
            (gpu / "driver").unlink()
            self.assertIn("no Adreno render node", attempt())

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
        self.assertIn("chown orca", output)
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
