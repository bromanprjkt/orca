#ifndef ORCA_NATIVE_OUTPUT_H
#define ORCA_NATIVE_OUTPUT_H

#include <stddef.h>
#include <stdint.h>

struct fb_fix_screeninfo;
struct fb_var_screeninfo;

struct orca_output {
    int file;
    uint8_t *mapping;
    size_t mapping_size;
    size_t stride;
    size_t offset;
    uint32_t width;
    uint32_t height;
    uint32_t red;
    uint32_t green;
    uint32_t blue;
    uint32_t alpha;
    int alpha_present;
    int console_file;
    int console_mode;
    int console_active;
};

#ifdef __cplusplus
extern "C" {
#endif

int orca_output_open(struct orca_output *output, const char *path, int framebuffer,
                      uint32_t width, uint32_t height);
int orca_output_geometry(const char *path, uint32_t *width, uint32_t *height);
int orca_output_layout(struct orca_output *output, const struct fb_fix_screeninfo *fixed,
                        const struct fb_var_screeninfo *variable);
int orca_output_present(struct orca_output *output, const uint8_t *rgba);
int orca_output_console(struct orca_output *output, const char *path);
void orca_output_close(struct orca_output *output);

#ifdef __cplusplus
}
#endif

#endif
