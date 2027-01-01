#ifndef ORCA_GRAPHICS_H
#define ORCA_GRAPHICS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Experimental native interface. Increment the version for incompatible changes. */
#define ORCA_GRAPHICS_API_VERSION 1u

enum orca_graphics_blend {
    ORCA_GRAPHICS_SOURCE,
    ORCA_GRAPHICS_SOURCE_OVER
};

struct orca_graphics_color {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha;
};

/* Rectangles include their left/top edge and exclude their right/bottom edge. */
struct orca_graphics_rect {
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
};

/* Pixels are four bytes in R, G, B, A order, with each color channel <= alpha.
 * Coordinates start at the top left, and rows advance by stride_bytes. The
 * caller owns the writable storage and keeps it alive throughout each call.
 * Pixel content must already use premultiplied alpha. Pixel bytes are not
 * scanned for validity. No color space conversion or allocation is performed.
 */
struct orca_graphics_surface {
    uint32_t api_version;
    uint8_t *pixels;
    size_t size_bytes;
    uint32_t width;
    uint32_t height;
    size_t stride_bytes;
};

/* A nonempty surface needs width * 4 bytes per row and storage through the last
 * active pixel. Padding after the last row is optional. A zero dimension makes
 * an empty surface, for which pixels may be NULL and stride/size are ignored.
 * Returns zero, -EINVAL for invalid arguments, -EOVERFLOW for unrepresentable
 * storage spans, or -ENOBUFS for insufficient storage. Failure leaves out intact.
 */
int orca_graphics_surface_init(struct orca_graphics_surface *out,
                               uint8_t *pixels, size_t size_bytes,
                               uint32_t width, uint32_t height,
                               size_t stride_bytes);

/* Drawing revalidates surfaces and clips to their bounds plus an optional clip.
 * Empty intersections succeed without accessing pixels. Invalid arguments fail
 * before any pixel writes. Metadata and padding are never modified. Calls that
 * access the same storage require synchronization by the caller. SOURCE copies
 * the supplied pixel. SOURCE_OVER computes each channel, including alpha, as
 * src + floor((dst * (255 - src_alpha) + 127) / 255). Arithmetic acts directly
 * on the supplied channel values. Fill rejects color channels above alpha.
 */
int orca_graphics_fill_rect(const struct orca_graphics_surface *surface,
                            const struct orca_graphics_rect *rectangle,
                            const struct orca_graphics_rect *clip,
                            struct orca_graphics_color color,
                            enum orca_graphics_blend blend);

/* The requested source rectangle maps to destination_x/destination_y before
 * clipping. A NULL source_rectangle selects the complete source. No scaling is
 * performed. Nonempty draws reject overlapping source/destination storage spans
 * with -EINVAL, including overlap in row padding. Source pixels are read only.
 * Errors use the same negative errno values as surface_init.
 */
int orca_graphics_blit(const struct orca_graphics_surface *destination,
                       int32_t destination_x, int32_t destination_y,
                       const struct orca_graphics_surface *source,
                       const struct orca_graphics_rect *source_rectangle,
                       const struct orca_graphics_rect *clip,
                       enum orca_graphics_blend blend);

#ifdef __cplusplus
}
#endif
#endif
