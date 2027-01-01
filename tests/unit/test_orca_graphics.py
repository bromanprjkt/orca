import ctypes
import errno
from pathlib import Path
import random
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SOURCE = 0
SOURCE_OVER = 1
SIZE_MAX = ctypes.c_size_t(-1).value
UINT32_MAX = (1 << 32) - 1
INT32_MIN = -(1 << 31)
INT32_MAX = (1 << 31) - 1


class Color(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint8) for name in (
        "red", "green", "blue", "alpha")]


class Rect(ctypes.Structure):
    _fields_ = [("x", ctypes.c_int32), ("y", ctypes.c_int32),
                ("width", ctypes.c_uint32), ("height", ctypes.c_uint32)]


class Surface(ctypes.Structure):
    _fields_ = [("api_version", ctypes.c_uint32),
                ("pixels", ctypes.POINTER(ctypes.c_uint8)),
                ("size_bytes", ctypes.c_size_t),
                ("width", ctypes.c_uint32), ("height", ctypes.c_uint32),
                ("stride_bytes", ctypes.c_size_t)]


def contains(rectangle, x, y):
    return (rectangle.x <= x < rectangle.x + rectangle.width and
            rectangle.y <= y < rectangle.y + rectangle.height)


def over(source, destination):
    return bytes(source[i] + (destination[i] * (255 - source[3]) + 127) // 255
                 for i in range(4))


class GuardedSurface:
    def __init__(self, library, width, height, padding=7, payload=None):
        self.prefix = 19
        self.width = width
        self.height = height
        self.stride = width * 4 + padding
        self.size = (height - 1) * self.stride + width * 4 if width and height else 0
        self.storage = (ctypes.c_uint8 * (self.prefix + self.size + 23))()
        self.storage[:] = [0xA5] * len(self.storage)
        self.surface = Surface()
        pixels = ctypes.cast(ctypes.byref(self.storage, self.prefix),
                             ctypes.POINTER(ctypes.c_uint8))
        status = library.orca_graphics_surface_init(
            ctypes.byref(self.surface), pixels, self.size, width, height, self.stride)
        if status:
            raise AssertionError(status)
        for y in range(height):
            for x in range(width):
                self.set_pixel(x, y, payload(x, y) if payload else (0, 0, 0, 0))

    def offset(self, x, y):
        return self.prefix + y * self.stride + x * 4

    def set_pixel(self, x, y, value):
        position = self.offset(x, y)
        self.storage[position:position + 4] = value

    def pixel(self, x, y):
        position = self.offset(x, y)
        return bytes(self.storage[position:position + 4])

    def snapshot(self):
        return bytes(self.storage)


class OrcaGraphicsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.compiled = tempfile.TemporaryDirectory(prefix="orca-graphics-test-")
        cls.directory = Path(cls.compiled.name)
        library = cls.directory / "liborca-graphics.so"
        cls.flags = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                     "-I", ROOT / "framework/include"]
        subprocess.run(["g++", "-std=c++20", "-fno-exceptions", "-fno-rtti",
                        "-Wall", "-Wextra", "-Werror", "-pedantic", "-fPIC", "-shared",
                        "-I", ROOT / "framework/include", ROOT / "graphics/raster.cpp", "-o", library],
                       check=True, capture_output=True, timeout=30)
        cls.library = ctypes.CDLL(str(library))
        cls.library.orca_graphics_surface_init.argtypes = [
            ctypes.POINTER(Surface), ctypes.POINTER(ctypes.c_uint8),
            ctypes.c_size_t, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_size_t]
        cls.library.orca_graphics_fill_rect.argtypes = [
            ctypes.POINTER(Surface), ctypes.POINTER(Rect), ctypes.POINTER(Rect),
            Color, ctypes.c_int]
        cls.library.orca_graphics_blit.argtypes = [
            ctypes.POINTER(Surface), ctypes.c_int32, ctypes.c_int32,
            ctypes.POINTER(Surface), ctypes.POINTER(Rect), ctypes.POINTER(Rect), ctypes.c_int]
        for name in ("surface_init", "fill_rect", "blit"):
            getattr(cls.library, "orca_graphics_" + name).restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.compiled.cleanup()

    def fill(self, target, rectangle, color, blend=SOURCE, clip=None):
        return self.library.orca_graphics_fill_rect(
            ctypes.byref(target.surface), ctypes.byref(rectangle),
            ctypes.byref(clip) if clip is not None else None, Color(*color), blend)

    def blit(self, target, x, y, origin, rectangle=None, clip=None, blend=SOURCE_OVER):
        return self.library.orca_graphics_blit(
            ctypes.byref(target.surface), x, y, ctypes.byref(origin.surface),
            ctypes.byref(rectangle) if rectangle is not None else None,
            ctypes.byref(clip) if clip is not None else None, blend)

    def test_padded_surface_needs_no_trailing_padding(self):
        target = GuardedSurface(self.library, 3, 2, padding=9)
        self.assertEqual((target.surface.api_version, target.surface.size_bytes), (1, 33))
        before = target.snapshot()
        self.assertEqual(self.fill(target, Rect(0, 0, 3, 2), (20, 40, 60, 80)), 0)
        expected = bytearray(before)
        for y in range(2):
            for x in range(3):
                offset = target.offset(x, y)
                expected[offset:offset + 4] = bytes((20, 40, 60, 80))
        self.assertEqual(target.snapshot(), bytes(expected))

    def test_initialization_rejects_bad_layout_without_changing_output(self):
        target = GuardedSurface(self.library, 2, 2)
        output = target.surface
        before = bytes(output)
        pixels = output.pixels
        for data, size, width, height, stride, expected in (
                (None, 16, 2, 2, 8, -errno.EINVAL),
                (pixels, 16, 2, 2, 7, -errno.EINVAL),
                (pixels, 15, 2, 2, 8, -errno.ENOBUFS),
                (pixels, SIZE_MAX, 1, 3, SIZE_MAX, -errno.EOVERFLOW),
                (pixels, SIZE_MAX, 1, 2, SIZE_MAX - 1, -errno.EOVERFLOW)):
            with self.subTest(width=width, height=height, stride=stride, size=size):
                self.assertEqual(self.library.orca_graphics_surface_init(
                    ctypes.byref(output), data, size, width, height, stride), expected)
                self.assertEqual(bytes(output), before)
        impossible = ctypes.cast(ctypes.c_void_p(SIZE_MAX - 2), ctypes.POINTER(ctypes.c_uint8))
        self.assertEqual(self.library.orca_graphics_surface_init(
            ctypes.byref(output), impossible, 4, 1, 1, 4), -errno.EOVERFLOW)
        self.assertEqual(bytes(output), before)
        self.assertEqual(self.library.orca_graphics_surface_init(None, None, 0, 0, 0, 0),
                         -errno.EINVAL)

    def test_empty_surfaces_and_degenerate_rectangles_access_no_pixels(self):
        source = GuardedSurface(self.library, 1, 1)
        for width, height in ((0, 0), (0, UINT32_MAX), (UINT32_MAX, 0)):
            surface = Surface()
            self.assertEqual(self.library.orca_graphics_surface_init(
                ctypes.byref(surface), None, 0, width, height, SIZE_MAX), 0)
            self.assertEqual(self.library.orca_graphics_fill_rect(
                ctypes.byref(surface), ctypes.byref(Rect(INT32_MIN, INT32_MIN, UINT32_MAX,
                                                        UINT32_MAX)), None, Color(), SOURCE), 0)
            self.assertEqual(self.library.orca_graphics_blit(
                ctypes.byref(surface), 0, 0, ctypes.byref(source.surface), None, None, SOURCE), 0)
            self.assertEqual(self.library.orca_graphics_blit(
                ctypes.byref(source.surface), 0, 0, ctypes.byref(surface), None, None, SOURCE), 0)
        before = source.snapshot()
        for rectangle, clip in ((Rect(0, 0, 0, 1), None),
                                (Rect(0, 0, 1, 0), None),
                                (Rect(0, 0, 1, 1), Rect(0, 0, 0, 1))):
            self.assertEqual(self.fill(source, rectangle, (10, 10, 10, 10), clip=clip), 0)
        self.assertEqual(source.snapshot(), before)

    def test_fill_intersects_negative_coordinates_and_clip(self):
        target = GuardedSurface(self.library, 5, 4, payload=lambda x, y: (x, y, 20, 200))
        rectangle, clip = Rect(-2, -1, 6, 4), Rect(1, 1, 8, 8)
        before = target.snapshot()
        color = bytes((20, 30, 40, 80))
        self.assertEqual(self.fill(target, rectangle, color, SOURCE_OVER, clip), 0)
        expected = bytearray(before)
        for y in range(target.height):
            for x in range(target.width):
                if contains(rectangle, x, y) and contains(clip, x, y):
                    position = target.offset(x, y)
                    expected[position:position + 4] = over(color, before[position:position + 4])
        self.assertEqual(target.snapshot(), bytes(expected))
        self.assertEqual(target.pixel(1, 1), bytes((21, 31, 54, 217)))

    def test_extreme_rectangle_coordinates_are_clipped_without_overflow(self):
        target = GuardedSurface(self.library, 3, 2)
        self.assertEqual(self.fill(target, Rect(INT32_MIN, INT32_MIN, UINT32_MAX, UINT32_MAX),
                                   (1, 2, 3, 4)), 0)
        for y in range(2):
            for x in range(3):
                self.assertEqual(target.pixel(x, y), bytes((1, 2, 3, 4)))
        before = target.snapshot()
        for rectangle in (Rect(INT32_MAX, INT32_MAX, UINT32_MAX, UINT32_MAX),
                          Rect(INT32_MIN, INT32_MIN, 1, 1)):
            self.assertEqual(self.fill(target, rectangle, (1, 1, 1, 1)), 0)
        self.assertEqual(target.snapshot(), before)

    def test_transparent_and_opaque_source_over_are_exact(self):
        target = GuardedSurface(self.library, 2, 2, payload=lambda x, y: (13, 14, 15, 23))
        before = target.snapshot()
        self.assertEqual(self.fill(target, Rect(0, 0, 2, 2), (0, 0, 0, 0), SOURCE_OVER), 0)
        self.assertEqual(target.snapshot(), before)
        self.assertEqual(self.fill(target, Rect(0, 0, 2, 2), (255, 30, 1, 255), SOURCE_OVER), 0)
        self.assertEqual(target.pixel(0, 0), bytes((255, 30, 1, 255)))
        self.assertEqual(self.fill(target, Rect(0, 0, 2, 2), (0, 0, 0, 0), SOURCE), 0)
        self.assertEqual(target.pixel(0, 0), bytes(4))

    def test_source_over_rounding_for_every_alpha_and_destination_byte(self):
        source = GuardedSurface(self.library, 256, 256, padding=0,
                                payload=lambda x, y: (y // 2, y, 0, y))
        target = GuardedSurface(self.library, 256, 256, padding=0,
                                payload=lambda x, y: (x, 255 - x, 255, 255))
        before = target.snapshot()
        source_before = source.snapshot()
        self.assertEqual(self.blit(target, 0, 0, source), 0)
        expected = bytearray(before)
        for y in range(256):
            for x in range(256):
                position = target.offset(x, y)
                expected[position:position + 4] = over(source.pixel(x, y), before[position:position + 4])
        self.assertEqual(target.snapshot(), bytes(expected))
        self.assertEqual(source.snapshot(), source_before)

    def test_draw_revalidates_metadata_and_invalid_arguments_write_nothing(self):
        target = GuardedSurface(self.library, 3, 2)
        source = GuardedSurface(self.library, 2, 2)
        rectangle = Rect(0, 0, 3, 2)
        before = target.snapshot()
        original = bytes(target.surface)
        for name, value, expected in (("api_version", 2, -errno.EINVAL),
                                      ("stride_bytes", 1, -errno.EINVAL),
                                      ("size_bytes", 1, -errno.ENOBUFS),
                                      ("pixels", None, -errno.EINVAL)):
            with self.subTest(field=name):
                setattr(target.surface, name, value)
                self.assertEqual(self.fill(target, rectangle, (0, 0, 0, 0)), expected)
                self.assertEqual(self.blit(target, 0, 0, source), expected)
                self.assertEqual(self.blit(source, 0, 0, target), expected)
                target.surface = Surface.from_buffer_copy(original)
                self.assertEqual(target.snapshot(), before)
        for color, blend in (((1, 0, 0, 0), SOURCE), ((0, 2, 0, 1), SOURCE_OVER),
                              ((0, 0, 3, 2), SOURCE), ((0, 0, 0, 0), 9)):
            self.assertEqual(self.fill(target, rectangle, color, blend), -errno.EINVAL)
        self.assertEqual(self.library.orca_graphics_fill_rect(
            None, ctypes.byref(rectangle), None, Color(), SOURCE), -errno.EINVAL)
        self.assertEqual(self.library.orca_graphics_fill_rect(
            ctypes.byref(target.surface), None, None, Color(), SOURCE), -errno.EINVAL)
        self.assertEqual(self.library.orca_graphics_blit(
            None, 0, 0, ctypes.byref(source.surface), None, None, SOURCE), -errno.EINVAL)
        self.assertEqual(self.library.orca_graphics_blit(
            ctypes.byref(target.surface), 0, 0, None, None, None, SOURCE), -errno.EINVAL)
        self.assertEqual(self.blit(target, 0, 0, source, blend=-1), -errno.EINVAL)
        self.assertEqual(target.snapshot(), before)

    def test_blit_clipping_preserves_the_requested_coordinate_mapping(self):
        source = GuardedSurface(self.library, 4, 3, payload=lambda x, y: (x + 1, y + 10, 0, 255))
        target = GuardedSurface(self.library, 5, 4)
        before = target.snapshot()
        source_before = source.snapshot()
        self.assertEqual(self.blit(target, -1, 0, source, Rect(-2, -1, 7, 6),
                                   Rect(0, 1, 3, 2), SOURCE), 0)
        expected = bytearray(before)
        for y in range(1, 3):
            for x in range(1, 3):
                position = target.offset(x, y)
                expected[position:position + 4] = source.pixel(x - 1, y - 1)
        self.assertEqual(target.snapshot(), bytes(expected))
        self.assertEqual(source.snapshot(), source_before)

    def test_random_blits_match_a_pixel_oracle_and_preserve_guards(self):
        generator = random.Random(0x4F524341)
        for case in range(180):
            def pixel(x, y):
                alpha = generator.randrange(256)
                return tuple(generator.randrange(alpha + 1) for _ in range(3)) + (alpha,)

            source = GuardedSurface(self.library, 4, 3, padding=5, payload=pixel)
            target = GuardedSurface(self.library, 5, 4, padding=9, payload=pixel)
            dx, dy = (generator.randrange(-8, 9) for _ in range(2))
            requested = Rect(generator.randrange(-5, 6), generator.randrange(-5, 6),
                             generator.randrange(12), generator.randrange(12))
            rectangle = requested if case % 3 else None
            effective = requested if rectangle is not None else Rect(0, 0, 4, 3)
            clip = Rect(generator.randrange(-3, 6), generator.randrange(-3, 5),
                        generator.randrange(10), generator.randrange(10)) if case % 2 else None
            blend = case % 2
            before, source_before = target.snapshot(), source.snapshot()
            expected = bytearray(before)
            for y in range(target.height):
                for x in range(target.width):
                    sx, sy = effective.x + x - dx, effective.y + y - dy
                    if (0 <= x - dx < effective.width and 0 <= y - dy < effective.height and
                            0 <= sx < source.width and 0 <= sy < source.height and
                            (clip is None or contains(clip, x, y))):
                        position = target.offset(x, y)
                        color = source.pixel(sx, sy)
                        expected[position:position + 4] = (color if blend == SOURCE else
                                                          over(color, before[position:position + 4]))
            with self.subTest(case=case):
                self.assertEqual(self.blit(target, dx, dy, source, rectangle, clip, blend), 0)
                self.assertEqual(target.snapshot(), bytes(expected))
                self.assertEqual(source.snapshot(), source_before)

    def test_blit_rejects_storage_overlap_and_accepts_adjacent_spans(self):
        storage = (ctypes.c_uint8 * 32)(*([0] * 32))
        for offset, expected in ((0, -errno.EINVAL), (4, -errno.EINVAL), (8, 0)):
            source, target = Surface(), Surface()
            self.assertEqual(self.library.orca_graphics_surface_init(
                ctypes.byref(source), storage, 8, 2, 1, 8), 0)
            target_pixels = ctypes.cast(ctypes.byref(storage, offset), ctypes.POINTER(ctypes.c_uint8))
            self.assertEqual(self.library.orca_graphics_surface_init(
                ctypes.byref(target), target_pixels, 8, 2, 1, 8), 0)
            before = bytes(storage)
            self.assertEqual(self.library.orca_graphics_blit(
                ctypes.byref(target), 0, 0, ctypes.byref(source), None, None, SOURCE), expected)
            self.assertEqual(bytes(storage), before)
        target = GuardedSurface(self.library, 1, 2, padding=8)
        before = target.snapshot()
        self.assertEqual(self.blit(target, 0, 0, target), -errno.EINVAL)
        self.assertEqual(self.blit(target, INT32_MAX, INT32_MIN, target), 0)
        self.assertEqual(target.snapshot(), before)
        padded, in_padding = Surface(), Surface()
        self.assertEqual(self.library.orca_graphics_surface_init(
            ctypes.byref(padded), storage, 16, 1, 2, 12), 0)
        padding_pixels = ctypes.cast(ctypes.byref(storage, 4), ctypes.POINTER(ctypes.c_uint8))
        self.assertEqual(self.library.orca_graphics_surface_init(
            ctypes.byref(in_padding), padding_pixels, 4, 1, 1, 4), 0)
        self.assertEqual(self.library.orca_graphics_blit(
            ctypes.byref(in_padding), 0, 0, ctypes.byref(padded), None, None, SOURCE),
            -errno.EINVAL)

    def test_extreme_blit_coordinates_are_safe_noops(self):
        source = GuardedSurface(self.library, 2, 2)
        target = GuardedSurface(self.library, 2, 2)
        before = target.snapshot()
        for dx, dy, rectangle in ((INT32_MIN, INT32_MAX, None),
                                  (INT32_MAX, INT32_MIN, None),
                                  (0, 0, Rect(INT32_MIN, INT32_MIN, UINT32_MAX, UINT32_MAX)),
                                  (0, 0, Rect(INT32_MAX, INT32_MAX, UINT32_MAX, UINT32_MAX))):
            self.assertEqual(self.blit(target, dx, dy, source, rectangle), 0)
        self.assertEqual(target.snapshot(), before)

    def test_extreme_blit_can_still_intersect_both_surfaces(self):
        source = GuardedSurface(self.library, 4, 3, payload=lambda x, y: (x + 1, y + 1, 0, 255))
        target = GuardedSurface(self.library, 5, 4)
        before = target.snapshot()
        rectangle = Rect(INT32_MIN, INT32_MIN, UINT32_MAX, UINT32_MAX)
        self.assertEqual(self.blit(target, INT32_MIN, INT32_MIN, source, rectangle,
                                   Rect(1, 1, UINT32_MAX, UINT32_MAX), SOURCE), 0)
        expected = bytearray(before)
        for y in range(1, 3):
            for x in range(1, 4):
                position = target.offset(x, y)
                expected[position:position + 4] = source.pixel(x, y)
        self.assertEqual(target.snapshot(), bytes(expected))

    def test_makefile_builds_a_cpp_consumer_without_qt(self):
        build = self.directory / "static"
        subprocess.run(["make", "-C", ROOT / "graphics", f"BUILD_DIR={build}"],
                       check=True, capture_output=True, timeout=30)
        consumer = self.directory / "consumer.cpp"
        consumer.write_text(
            '#include <orca/graphics.h>\n'
            'int main() {\n'
            '    unsigned char pixels[4]{};\n'
            '    orca_graphics_surface surface{};\n'
            '    orca_graphics_rect rectangle{0, 0, 1, 1};\n'
            '    orca_graphics_color color{3, 4, 5, 6};\n'
            '    if (orca_graphics_surface_init(&surface, pixels, 4, 1, 1, 4)) return 1;\n'
            '    if (orca_graphics_fill_rect(&surface, &rectangle, nullptr, color, ORCA_GRAPHICS_SOURCE)) return 2;\n'
            '    return pixels[0] == 3 && pixels[3] == 6 ? 0 : 3;\n'
            '}\n')
        executable = self.directory / "consumer"
        subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "-I", ROOT / "framework/include", consumer,
                        build / "liborca-graphics.a", "-o", executable],
                       check=True, capture_output=True, timeout=30)
        subprocess.run([executable], check=True, capture_output=True, timeout=10)

    def test_c_fixture_covers_memory_guards_and_pixel_oracle(self):
        executable = self.directory / "raster-fixture"
        fixture = self.directory / "raster-fixture.o"
        subprocess.run(["gcc", *self.flags, "-O2", "-c",
                        ROOT / "tests/unit/orca_graphics_test.c", "-o", fixture],
                       check=True, capture_output=True, timeout=30)
        subprocess.run(["g++", "-std=c++20", "-fno-exceptions", "-fno-rtti",
                        "-Wall", "-Wextra", "-Werror", "-pedantic", "-O2",
                        "-I", ROOT / "framework/include", ROOT / "graphics/raster.cpp",
                        fixture, "-o", executable],
                       check=True, capture_output=True, timeout=30)
        result = subprocess.run([executable], check=True, capture_output=True, timeout=15, text=True)
        self.assertEqual(result.stdout, "ORCA raster fixture passed\n")
