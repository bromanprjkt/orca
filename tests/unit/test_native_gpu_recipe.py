"""Exercise GPU package selection and cross-build arguments without Mesa builds."""

from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
EXTERNAL = ROOT / "build/native/external"
RECIPE = EXTERNAL / "package/orca-native/orca-native.mk"


class NativeGpuRecipeTests(unittest.TestCase):
    def test_profile_selects_freedreno_egl_gles_gbm_with_cpu_fallback(self):
        configuration = (EXTERNAL / "configs/orca_virt_defconfig").read_text().splitlines()
        self.assertIn("BR2_PACKAGE_ORCA_NATIVE_GPU=y", configuration)
        self.assertIn("# BR2_PACKAGE_LVM2_STANDARD_INSTALL is not set", configuration)
        package = (EXTERNAL / "package/orca-native/Config.in").read_text()
        gpu = package.split("config BR2_PACKAGE_ORCA_NATIVE_GPU\n", 1)[1]
        for option in ("BR2_aarch64", "BR2_USE_MMU", "BR2_PACKAGE_ORCA_NATIVE", "BR2_INSTALL_LIBSTDCPP",
                       "BR2_TOOLCHAIN_HAS_THREADS_NPTL", "BR2_TOOLCHAIN_HAS_SYNC_1",
                       "BR2_TOOLCHAIN_GCC_AT_LEAST_8"):
            self.assertIn("depends on " + option, gpu)
        self.assertIn("depends on !BR2_STATIC_LIBS", gpu)
        selected = {line.strip().split()[1] for line in gpu.splitlines()
                    if line.strip().startswith("select ")}
        self.assertEqual(selected, {"BR2_PACKAGE_MESA3D",
                                    "BR2_PACKAGE_MESA3D_GALLIUM_DRIVER_FREEDRENO",
                                    "BR2_PACKAGE_MESA3D_OPENGL_EGL",
                                    "BR2_PACKAGE_MESA3D_OPENGL_ES",
                                    "BR2_PACKAGE_MESA3D_GBM", "BR2_PACKAGE_LVM2",
                                    "BR2_PACKAGE_OPENSSL", "BR2_PACKAGE_OPENSSL_FORCE_LIBOPENSSL"})
        self.assertIn("CPU rendering path", gpu)

    def package_commands(self, enabled):
        with tempfile.TemporaryDirectory(prefix="orca-gpu-recipe-") as temporary:
            work = Path(temporary)
            commands = work / "commands"
            child = work / "make-child"
            child.write_text("""#!/bin/sh
for argument do printf '%s\n' "$argument"; done >> "$ORCA_TEST_COMMANDS"
printf '%s\n' "END" >> "$ORCA_TEST_COMMANDS"
""")
            child.chmod(0o755)
            makefile = work / "package.mk"
            makefile.write_text(
                "BR2_PACKAGE_ORCA_NATIVE_GPU = " + ("y" if enabled else "") + "\n"
                "HOST_DIR = /fixture/host\nSTAGING_DIR = /fixture/staging\n"
                "PKG_CONFIG_HOST_BINARY = /fixture/host/bin/pkg-config\n"
                "TARGET_CONFIGURE_OPTS = CC=/fixture/aarch64-gcc CXX=/fixture/aarch64-g++ AR=/fixture/aarch64-ar\n"
                "RUSTC_TARGET_NAME = aarch64-unknown-linux-musl\n"
                "ORCA_RUSTFLAGS = -C panic=abort\n"
                "TARGET_CFLAGS = -O2\nTARGET_CXXFLAGS = -O2\nTARGET_LDFLAGS = -Wl,-z,relro\n"
                "MAKE = " + str(child) + "\n"
                "include " + str(RECIPE) + "\n"
                "/fixture/source/package-stamp:\n"
                "\t@printf '%s\\n' '$(ORCA_NATIVE_DEPENDENCIES)'\n"
                "\t$(ORCA_NATIVE_BUILD_CMDS)\n")
            environment = dict(os.environ, ORCA_TEST_COMMANDS=str(commands))
            result = subprocess.run(["make", "--no-print-directory", "-f", str(makefile)],
                                    env=environment, check=True, text=True, capture_output=True, timeout=10)
            invocations = [part.splitlines() for part in commands.read_text().split("END\n") if part]
            return result.stdout.splitlines()[0].split(), invocations

    def test_gpu_package_orders_dependencies_and_uses_target_pkg_config(self):
        dependencies, commands = self.package_commands(True)
        self.assertEqual(set(dependencies), {"host-rustc", "orca-core", "orca-graphics",
                                            "host-pkgconf", "libdrm", "lvm2", "mesa3d", "openssl"})
        surface = next(command for command in commands if "/fixture/source/graphics/native" in command)
        for argument in ("ORCA_GPU=1", "PKG_CONFIG=/fixture/host/bin/pkg-config",
                         "CC=/fixture/aarch64-gcc", "CXX=/fixture/aarch64-g++",
                         "AR=/fixture/aarch64-ar", "CXXFLAGS=-O2", "LDFLAGS=-Wl,-z,relro"):
            self.assertIn(argument, surface)
        self.assertEqual(sum("ORCA_GPU=1" in command for command in commands), 1)

    def test_disabled_gpu_preserves_host_cpu_build_without_mesa(self):
        dependencies, commands = self.package_commands(False)
        self.assertEqual(set(dependencies), {"host-rustc", "orca-core", "orca-graphics"})
        surface = next(command for command in commands if "/fixture/source/graphics/native" in command)
        self.assertIn("ORCA_GPU=0", surface)
        self.assertFalse(any(argument.startswith("PKG_CONFIG=") for argument in surface))
