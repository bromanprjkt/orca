#define _GNU_SOURCE
#include "output.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int byte_field(struct fb_bitfield field)
{
    return field.length == 8 && field.offset <= 24 && field.msb_right == 0;
}

int orca_output_geometry(const char *path, uint32_t *width, uint32_t *height)
{
    struct fb_var_screeninfo variable;
    struct stat status;
    int descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    int result = 0;

    if (descriptor < 0)
        return -errno;
    if (fstat(descriptor, &status) < 0 || !S_ISCHR(status.st_mode) ||
        ioctl(descriptor, FBIOGET_VSCREENINFO, &variable) < 0) {
        result = -EINVAL;
    } else {
        *width = variable.xres;
        *height = variable.yres;
    }
    close(descriptor);
    return result;
}

int orca_output_layout(struct orca_output *output, const struct fb_fix_screeninfo *fixed,
                        const struct fb_var_screeninfo *variable)
{
    uint32_t width = output->width, height = output->height, mask;
    uint64_t offset, end;

    if (width == 0 || height == 0 || variable->xres != width || variable->yres != height ||
        variable->bits_per_pixel != 32 || variable->nonstd || variable->grayscale ||
        variable->rotate || fixed->type != FB_TYPE_PACKED_PIXELS ||
        fixed->visual != FB_VISUAL_TRUECOLOR || !byte_field(variable->red) ||
        !byte_field(variable->green) || !byte_field(variable->blue) ||
        (variable->transp.length != 0 && !byte_field(variable->transp)) ||
        (uint64_t)variable->xoffset + width > variable->xres_virtual ||
        (uint64_t)variable->yoffset + height > variable->yres_virtual ||
        ((uint64_t)variable->xoffset + width) * 4 > fixed->line_length)
        return -ENOTSUP;
    mask = (255u << variable->red.offset) | (255u << variable->green.offset) |
           (255u << variable->blue.offset);
    if (__builtin_popcount(mask) != 24 ||
        (variable->transp.length && (mask & (255u << variable->transp.offset))))
        return -ENOTSUP;
    offset = (uint64_t)variable->yoffset * fixed->line_length + (uint64_t)variable->xoffset * 4;
    end = offset + (uint64_t)(height - 1) * fixed->line_length + (uint64_t)width * 4;
    if (end > fixed->smem_len || fixed->smem_len == 0 || fixed->smem_len > 128u * 1024u * 1024u)
        return -EOVERFLOW;
    output->offset = (size_t)offset;
    output->stride = fixed->line_length;
    output->red = variable->red.offset;
    output->green = variable->green.offset;
    output->blue = variable->blue.offset;
    output->alpha = variable->transp.offset;
    output->alpha_present = variable->transp.length != 0;
    output->mapping_size = fixed->smem_len;
    return 0;
}

int orca_output_open(struct orca_output *output, const char *path, int framebuffer,
                      uint32_t width, uint32_t height)
{
    struct stat status;
    int result;

    memset(output, 0, sizeof(*output));
    output->file = -1;
    output->width = width;
    output->height = height;
    if (path == NULL)
        return 0;
    output->file = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW |
                       (framebuffer ? 0 : O_CREAT | O_EXCL), 0600);
    if (output->file < 0)
        return -errno;
    if (fstat(output->file, &status) < 0) {
        result = -errno;
        goto fail;
    }
    if (!framebuffer) {
        if (!S_ISREG(status.st_mode) || ftruncate(output->file, (off_t)width * height * 4) < 0) {
            result = -EINVAL;
            goto fail;
        }
        return 0;
    }
    if (!S_ISCHR(status.st_mode)) {
        result = -EINVAL;
        goto fail;
    }
    {
        struct fb_fix_screeninfo fixed;
        struct fb_var_screeninfo variable;

        if (ioctl(output->file, FBIOGET_FSCREENINFO, &fixed) < 0 ||
            ioctl(output->file, FBIOGET_VSCREENINFO, &variable) < 0) {
            result = -errno;
            goto fail;
        }
        result = orca_output_layout(output, &fixed, &variable);
        if (result != 0)
            goto fail;
        output->mapping = mmap(NULL, output->mapping_size, PROT_READ | PROT_WRITE,
                               MAP_SHARED, output->file, 0);
        if (output->mapping == MAP_FAILED) {
            output->mapping = NULL;
            result = -errno;
            goto fail;
        }
    }
    return 0;
fail:
    orca_output_close(output);
    return result;
}

int orca_output_present(struct orca_output *output, const uint8_t *rgba)
{
    uint32_t x, y;

    if (output->file < 0)
        return 0;
    if (output->mapping != NULL) {
        for (y = 0; y < output->height; ++y) {
            uint8_t *row = output->mapping + output->offset + (size_t)y * output->stride;

            for (x = 0; x < output->width; ++x) {
                const uint8_t *pixel = rgba + ((size_t)y * output->width + x) * 4;
                uint32_t value = (uint32_t)pixel[0] << output->red |
                                 (uint32_t)pixel[1] << output->green |
                                 (uint32_t)pixel[2] << output->blue;

                if (output->alpha_present)
                    value |= (uint32_t)pixel[3] << output->alpha;
                memcpy(row + (size_t)x * 4, &value, 4);
            }
        }
        return 0;
    }
    {
        size_t done = 0, length = (size_t)output->width * output->height * 4;

        while (done < length) {
            ssize_t count = pwrite(output->file, rgba + done, length - done, (off_t)done);

            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                return count < 0 ? -errno : -EIO;
            done += (size_t)count;
        }
    }
    return 0;
}

void orca_output_close(struct orca_output *output)
{
    if (output->mapping != NULL)
        munmap(output->mapping, output->mapping_size);
    if (output->file >= 0)
        close(output->file);
    output->mapping = NULL;
    output->file = -1;
}
