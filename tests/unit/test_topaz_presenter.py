"""Exercise the production Adreno presenter across mocked graphics boundaries."""

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class TopazPresenterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = shutil.which("c++")
        if not compiler:
            raise unittest.SkipTest("C++ compiler unavailable")
        probe = subprocess.run([compiler, "-x", "c++", "-E", "-"],
                               input="#include <EGL/egl.h>" + chr(10)
                               + "#include <GLES3/gl3.h>" + chr(10)
                               + "#include <drm/drm.h>" + chr(10),
                               capture_output=True, text=True, timeout=15)
        if probe.returncode:
            raise unittest.SkipTest("EGL, GLES3 or DRM development headers unavailable")
        cls.folder = tempfile.TemporaryDirectory(prefix="orca-presenter-test-")
        cls.addClassCleanup(cls.folder.cleanup)
        work = Path(cls.folder.name)
        shutil.copyfile(ROOT / "tests/unit/topaz_display_qt.h", work / "QQuickWindow")
        cls.binary = work / "presenter"
        subprocess.run([compiler, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I", work, "-I", ROOT / "ui/shell",
                        ROOT / "tests/unit/topaz_display_test.cpp", "-o", cls.binary],
                       check=True, capture_output=True, timeout=30)

    def check(self, scenario):
        subprocess.run([self.binary, scenario], check=True, capture_output=True, timeout=5)

    def test_storage_pitch_is_aligned_without_changing_panel_dimensions(self):
        self.check("good")

    def test_uses_the_actual_driver_pitch(self):
        self.check("padded")

    def test_rejects_unaligned_pitch_before_import(self):
        self.check("unaligned")

    def test_rejects_too_narrow_pitch_before_import(self):
        self.check("narrow")

    def test_rejects_short_storage_before_import(self):
        self.check("short")

    def test_rejects_pitch_that_cannot_fit_egl_attributes(self):
        self.check("oversized")

    def test_import_failure_closes_the_exported_fd_and_never_flips(self):
        self.check("import")

    def test_flip_failure_does_not_record_an_incomplete_frame(self):
        self.check("flip")

    def test_completion_failure_does_not_record_an_incomplete_frame(self):
        self.check("completion")
