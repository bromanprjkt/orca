#include "../../graphics/native/output.h"

#include <assert.h>
#include <errno.h>
#include <linux/fb.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t storage[80], expected[80];
    uint8_t pixels[16] = { 1, 2, 3, 255, 4, 5, 6, 255, 7, 8, 9, 255, 10, 11, 12, 255 };
    struct fb_fix_screeninfo fixed = { .type = FB_TYPE_PACKED_PIXELS,
        .visual = FB_VISUAL_TRUECOLOR, .line_length = 16, .smem_len = 64 };
    struct fb_var_screeninfo variable = { .xres = 2, .yres = 2, .xres_virtual = 4, .yres_virtual = 4,
        .xoffset = 1, .yoffset = 1, .bits_per_pixel = 32, .red = { .offset = 16, .length = 8 },
        .green = { .offset = 8, .length = 8 }, .blue = { .offset = 0, .length = 8 },
        .transp = { .offset = 24, .length = 8 } };
    struct orca_output output = { .width = 2, .height = 2, .file = 1 };
    struct fb_var_screeninfo invalid;

    assert(orca_output_layout(&output, &fixed, &variable) == 0);
    assert(output.offset == 20 && output.stride == 16 && output.mapping_size == 64);
    memset(storage, 0xa5, sizeof(storage));
    memcpy(expected, storage, sizeof(storage));
    output.mapping = storage;
    for (unsigned int y = 0; y < 2; ++y) {
        for (unsigned int x = 0; x < 2; ++x) {
            const uint8_t *pixel = pixels + (y * 2 + x) * 4;
            size_t offset = 20 + y * 16 + x * 4;

            expected[offset] = pixel[2];
            expected[offset + 1] = pixel[1];
            expected[offset + 2] = pixel[0];
            expected[offset + 3] = pixel[3];
        }
    }
    assert(orca_output_present(&output, pixels) == 0);
    assert(memcmp(storage, expected, sizeof(storage)) == 0);

    invalid = variable;
    invalid.green.offset = 16;
    assert(orca_output_layout(&output, &fixed, &invalid) == -ENOTSUP);
    invalid = variable;
    invalid.transp.offset = 0;
    assert(orca_output_layout(&output, &fixed, &invalid) == -ENOTSUP);
    invalid = variable;
    invalid.xoffset = UINT32_MAX;
    assert(orca_output_layout(&output, &fixed, &invalid) == -ENOTSUP);
    invalid = variable;
    invalid.red.length = 10;
    assert(orca_output_layout(&output, &fixed, &invalid) == -ENOTSUP);
    invalid = variable;
    invalid.blue.msb_right = 1;
    assert(orca_output_layout(&output, &fixed, &invalid) == -ENOTSUP);
    invalid = variable;
    invalid.bits_per_pixel = 16;
    assert(orca_output_layout(&output, &fixed, &invalid) == -ENOTSUP);
    fixed.line_length = 8;
    assert(orca_output_layout(&output, &fixed, &variable) == -ENOTSUP);
    fixed.line_length = 16;
    fixed.smem_len = 43;
    assert(orca_output_layout(&output, &fixed, &variable) == -EOVERFLOW);
    fixed.smem_len = UINT32_MAX;
    assert(orca_output_layout(&output, &fixed, &variable) == -EOVERFLOW);
    puts("ORCA framebuffer layout passed");
    return 0;
}
