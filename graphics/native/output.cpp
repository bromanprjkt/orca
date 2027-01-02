#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "output.h"
#include "resources.hpp"

#include <bit>

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

static int byte_field(struct fb_bitfield field)
{
    return field.length == 8 && field.offset <= 24 && field.msb_right == 0;
}

int orca_output_geometry(const char *path, uint32_t *width, uint32_t *height)
{
    struct fb_var_screeninfo variable;
    struct stat status;
    orca::unique_fd descriptor(open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    int result = 0;

    if (descriptor.get() < 0)
        return -errno;
    if (fstat(descriptor.get(), &status) < 0 || !S_ISCHR(status.st_mode) ||
        ioctl(descriptor.get(), FBIOGET_VSCREENINFO, &variable) < 0) {
        result = -EINVAL;
    } else {
        *width = variable.xres;
        *height = variable.yres;
    }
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
    if (std::popcount(mask) != 24 ||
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
    *output = {};
    output->file = -1;
    output->width = width;
    output->height = height;
    if (path == nullptr)
        return 0;
    orca::unique_fd descriptor(open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW |
                                   (framebuffer ? 0 : O_CREAT | O_EXCL), 0600));
    if (descriptor.get() < 0)
        return -errno;
    struct stat status;
    if (fstat(descriptor.get(), &status) < 0)
        return -errno;
    if (!framebuffer) {
        if (!S_ISREG(status.st_mode) || ftruncate(descriptor.get(), (off_t)width * height * 4) < 0)
            return -EINVAL;
        output->file = descriptor.release();
        return 0;
    }
    if (!S_ISCHR(status.st_mode))
        return -EINVAL;
    struct fb_fix_screeninfo fixed;
    struct fb_var_screeninfo variable;
    if (ioctl(descriptor.get(), FBIOGET_FSCREENINFO, &fixed) < 0 ||
        ioctl(descriptor.get(), FBIOGET_VSCREENINFO, &variable) < 0)
        return -errno;
    int result = orca_output_layout(output, &fixed, &variable);
    if (result != 0)
        return result;
    orca::mapped_region mapping(mmap(nullptr, output->mapping_size, PROT_READ | PROT_WRITE,
                                    MAP_SHARED, descriptor.get(), 0), output->mapping_size);
    if (!mapping.valid())
        return -errno;
    output->mapping = mapping.release();
    output->file = descriptor.release();
    return 0;
}

int orca_output_present(struct orca_output *output, const uint8_t *rgba)
{
    uint32_t x, y;

    if (output->file < 0)
        return 0;
    if (output->mapping != nullptr) {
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

int orca_output_console(struct orca_output *output, const char *path)
{
    if (output->console_active || output->mapping == nullptr || path == nullptr || strcmp(path, "/dev/tty0"))
        return -EINVAL;
    orca::unique_fd console(open(path, O_RDWR | O_NOCTTY | O_CLOEXEC | O_NOFOLLOW));
    if (console.get() < 0)
        return -errno;
    struct stat status;
    if (fstat(console.get(), &status) < 0)
        return -errno;
    if (!S_ISCHR(status.st_mode) || status.st_rdev != makedev(4, 0))
        return -ENODEV;
    int mode;
    if (ioctl(console.get(), KDGETMODE, &mode) < 0)
        return -errno;
    if (mode != KD_GRAPHICS && ioctl(console.get(), KDSETMODE, KD_GRAPHICS) < 0)
        return -errno;
    output->console_mode = mode;
    output->console_file = console.release();
    output->console_active = 1;
    return 0;
}

void orca_output_close(struct orca_output *output)
{
    if (output->mapping != nullptr)
        munmap(output->mapping, output->mapping_size);
    if (output->file >= 0)
        close(output->file);
    output->mapping = nullptr;
    output->file = -1;
    if (output->console_active) {
        if (output->console_mode != KD_GRAPHICS &&
            ioctl(output->console_file, KDSETMODE, output->console_mode) < 0)
            fprintf(stderr, "ORCA console mode restoration failed errno=%d\n", errno);
        close(output->console_file);
        output->console_active = 0;
    }
}
