"""Native GPU policy, CPU fallback and isolated software EGL shader checks.

No test opens a DRM device. Shader readback is confined to the software fixture
and gives no evidence of physical Adreno execution or scanout.
"""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
PACKAGES = ('egl', 'glesv2', 'gbm', 'libdrm')
GPU_DEVELOPMENT = bool(shutil.which('pkg-config')) and subprocess.run(
    ['pkg-config', '--exists', *PACKAGES], capture_output=True, timeout=5).returncode == 0


class NativeGpuTests(unittest.TestCase):
    @classmethod
    def run_checked(cls, command, *, timeout=120, env=None):
        result = subprocess.run(command, capture_output=True, text=True, timeout=timeout, env=env)
        if result.returncode != 0:
            raise AssertionError('Command failed with code ' + str(result.returncode) + '\n'
                                 + ' '.join(map(str, command)) + '\n'
                                 + (result.stdout + result.stderr)[-32768:])
        return result

    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix='orca-native-gpu-tests-')
        cls.directory = Path(cls.temporary.name)
        cls.build = cls.directory / 'build'
        sanitizers = os.environ.get('ORCA_NATIVE_SANITIZERS') == '1'
        cls.compiler = 'clang++' if sanitizers else 'g++'
        cls.optimization = (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
                            if sanitizers else ['-O2', '-g'])
        cls.flags = ['-std=c++20', '-fno-exceptions', '-fno-rtti',
                     '-Wall', '-Wextra', '-Werror', '-pedantic', *cls.optimization]
        cls.make = ['make', '-C', ROOT / 'graphics/native', 'BUILD_DIR=' + str(cls.build),
                    'CXX=' + cls.compiler, 'CXXFLAGS=' + ' '.join(cls.optimization)]
        cls.run_checked([*cls.make, 'ORCA_GPU=0'])
        cls.policy = cls.directory / 'gpu-policy'
        cls.run_checked([cls.compiler, *cls.flags, ROOT / 'tests/unit/native_gpu_policy.cpp',
                         '-o', cls.policy])
        cls.fallback = cls.directory / 'gpu-fallback'
        cls.run_checked([cls.compiler, *cls.flags, '-I', ROOT / 'framework/include',
                         ROOT / 'tests/unit/native_gpu_fallback.cpp',
                         cls.build / 'output.o', cls.build / 'transport.o', cls.build / 'raster.o',
                         '-o', cls.fallback])

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def test_policy_rejects_software_renderers_invalid_nodes_and_layouts(self):
        self.run_checked([self.policy], timeout=5)

    def test_init_and_frame_failure_retry_same_frame_on_cpu_after_restore(self):
        result = self.run_checked([self.fallback], timeout=5)
        self.assertIn('ORCA automatic GPU-to-CPU fallback passed', result.stdout)
        self.assertIn('stage=fixture-unavailable', result.stderr)
        self.assertIn('stage=fixture-submit-failed', result.stderr)
        self.assertIn('ORCA_NATIVE_GPU_FALLBACK_FAILED stage=restore errno=', result.stderr)

    def test_cpu_build_has_no_gpu_library_dependencies(self):
        self.run_checked([*self.make, 'ORCA_GPU=0'])
        report = self.run_checked(['readelf', '-dW', self.build / 'orca-compositor'], timeout=5).stdout
        for library in ('libEGL', 'libGLES', 'libgbm', 'libdrm'):
            self.assertNotIn(library, report)
        self.run_checked([self.build / 'orca-compositor', '--help'], timeout=5)

    def test_gpu_mode_rejects_missing_dependencies_and_invalid_configuration(self):
        for arguments, message in ((['ORCA_GPU=1', 'PKG_CONFIG=false'],
                                     'requires pkg-config modules egl glesv2 gbm libdrm'),
                                    (['ORCA_GPU=2'], 'ORCA_GPU must be 0 or 1')):
            result = subprocess.run([*self.make, *arguments], capture_output=True, text=True, timeout=5)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(message, result.stderr)

    @unittest.skipUnless(GPU_DEVELOPMENT, 'optional host EGL/GLES/GBM/libdrm development files are absent')
    def test_gpu_build_links_real_backend_and_can_switch_back_to_cpu(self):
        self.run_checked([*self.make, 'ORCA_GPU=1'])
        report = self.run_checked(['readelf', '-dW', self.build / 'orca-compositor'], timeout=5).stdout
        for library in ('libEGL', 'libGLESv2', 'libgbm', 'libdrm'):
            self.assertIn(library, report)
        self.run_checked([self.build / 'orca-compositor', '--help'], timeout=5)
        self.run_checked([*self.make, 'ORCA_GPU=0'])
        report = self.run_checked(['readelf', '-dW', self.build / 'orca-compositor'], timeout=5).stdout
        self.assertNotIn('libEGL', report)

    @unittest.skipUnless(GPU_DEVELOPMENT, 'optional host EGL/GLES/GBM/libdrm development files are absent')
    def test_production_shaders_match_rgba_orientation_alpha_and_tall_texture(self):
        libraries = shlex.split(self.run_checked(
            ['pkg-config', '--cflags', '--libs', *PACKAGES], timeout=5).stdout)
        program = self.directory / 'gpu-software-shader'
        self.run_checked([self.compiler, *self.flags, ROOT / 'tests/unit/native_gpu_render.cpp',
                          *libraries, '-o', program])
        environment = {**os.environ, 'LIBGL_ALWAYS_SOFTWARE': '1', 'EGL_PLATFORM': 'surfaceless',
                       'MESA_LOADER_DRIVER_OVERRIDE': 'llvmpipe'}
        environment.pop('DISPLAY', None)
        environment.pop('WAYLAND_DISPLAY', None)
        result = self.run_checked([program], timeout=15, env=environment)
        self.assertIn('ORCA GPU shader fixture passed', result.stdout)
        self.assertIn('hardware=not-tested', result.stdout)


if __name__ == '__main__':
    unittest.main()
