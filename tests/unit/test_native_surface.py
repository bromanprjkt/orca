import array
import ctypes
import errno
import fcntl
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeSurfaceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="orca-native-surface-build-")
        cls.build = Path(cls.temporary.name)
        archive = cls.build / "liborca-surface.a"
        subprocess.run(["make", "-C", ROOT / "graphics/native", "BUILD_DIR=" + str(cls.build),
                        archive, cls.build / "raster.o"],
                       check=True, capture_output=True, timeout=120)
        library = cls.build / "libsurface-test.so"
        subprocess.run(["g++", "-shared", cls.build / "client.o", cls.build / "transport.o",
                        cls.build / "raster.o", "-o", library],
                       check=True, capture_output=True, timeout=30)
        cls.library = ctypes.CDLL(str(library))
        cls.library.orca_surface_adopt.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_void_p)]
        cls.library.orca_surface_adopt.restype = ctypes.c_int
        cls.library.orca_surface_close.argtypes = [ctypes.c_void_p]
        cls.library.orca_surface_close.restype = None

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def test_adopt_consumes_descriptor_on_invalid_output_and_non_socket(self):
        for missing_output in (False, True):
            descriptor = os.open("/dev/null", os.O_RDONLY | os.O_CLOEXEC)
            result = ctypes.c_void_p(1)
            self.assertEqual(self.library.orca_surface_adopt(
                descriptor, None if missing_output else ctypes.byref(result)),
                -errno.EINVAL if missing_output else -errno.ENOTSOCK)
            with self.assertRaises(OSError) as closed:
                os.fstat(descriptor)
            self.assertEqual(closed.exception.errno, errno.EBADF)
            if not missing_output:
                self.assertIsNone(result.value)

    def test_invalid_configuration_releases_received_descriptors_without_leaks(self):
        before = len(os.listdir("/proc/self/fd"))
        for _ in range(24):
            peer, endpoint = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
            with peer, endpoint:
                descriptor = os.memfd_create("orca-surface-rejection", os.MFD_ALLOW_SEALING)
                try:
                    os.ftruncate(descriptor, 4)
                    fcntl.fcntl(descriptor, fcntl.F_ADD_SEALS,
                                fcntl.F_SEAL_SEAL | fcntl.F_SEAL_GROW | fcntl.F_SEAL_SHRINK)
                    # Zero width violates the production CONFIG contract after receipt of the fd.
                    peer.sendmsg([struct.pack("<12I", 0x4F524341, 1, 1, 0, 1, 0, 1, 4, 4, 0, 1, 0)],
                                 [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", [descriptor]))])
                    result = ctypes.c_void_p(1)
                    self.assertEqual(self.library.orca_surface_adopt(endpoint.detach(), ctypes.byref(result)),
                                     -errno.EPROTO)
                    self.assertIsNone(result.value)
                finally:
                    os.close(descriptor)
        self.assertEqual(len(os.listdir("/proc/self/fd")), before)

    def test_resource_moves_release_previous_ownership_and_scope_cleans_up(self):
        executable = self.build / "resources"
        subprocess.run(["g++", "-std=c++20", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra",
                        "-Werror", "-pedantic", ROOT / "tests/unit/native_graphics_resources.cpp",
                        "-o", executable], check=True, capture_output=True, timeout=30)
        subprocess.run([executable], check=True, capture_output=True, timeout=5)
