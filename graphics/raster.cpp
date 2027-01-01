#include <orca/graphics.h>

#include <algorithm>
#include <array>
#include <span>
#include <type_traits>

#include <errno.h>
#include <string.h>

struct bounds {
    uint32_t left;
    uint32_t top;
    uint32_t right;
    uint32_t bottom;
};

struct blit_axis {
    uint32_t source;
    uint32_t destination;
    uint32_t length;
};

static int64_t maximum(int64_t a, int64_t b)
{
    return std::max(a, b);
}

static int64_t minimum(int64_t a, int64_t b)
{
    return std::min(a, b);
}

static int multiply_size(size_t a, size_t b, size_t *result)
{
    if (b != 0 && a > SIZE_MAX / b)
        return -EOVERFLOW;
    *result = a * b;
    return 0;
}

static int surface_span(const struct orca_graphics_surface *surface, size_t *span)
{
    size_t row_bytes, preceding_rows;
    int status;

    *span = 0;
    if (surface->api_version != ORCA_GRAPHICS_API_VERSION)
        return -EINVAL;
    if (surface->width == 0 || surface->height == 0)
        return 0;
    if (surface->pixels == nullptr)
        return -EINVAL;
    status = multiply_size(surface->width, 4, &row_bytes);
    if (status != 0)
        return status;
    if (surface->stride_bytes < row_bytes)
        return -EINVAL;
    status = multiply_size(surface->height - 1, surface->stride_bytes,
                           &preceding_rows);
    if (status != 0 || preceding_rows > SIZE_MAX - row_bytes)
        return -EOVERFLOW;
    *span = preceding_rows + row_bytes;
    if ((uintptr_t)surface->pixels > UINTPTR_MAX - *span)
        return -EOVERFLOW;
    if (surface->size_bytes < *span)
        return -ENOBUFS;
    return 0;
}

int orca_graphics_surface_init(struct orca_graphics_surface *out,
                               uint8_t *pixels, size_t size_bytes,
                               uint32_t width, uint32_t height,
                               size_t stride_bytes)
{
    struct orca_graphics_surface candidate = {
        .api_version = ORCA_GRAPHICS_API_VERSION,
        .pixels = pixels,
        .size_bytes = size_bytes,
        .width = width,
        .height = height,
        .stride_bytes = stride_bytes
    };
    size_t span;
    int status;

    if (out == nullptr)
        return -EINVAL;
    status = surface_span(&candidate, &span);
    if (status != 0)
        return status;
    *out = candidate;
    return 0;
}

static int fill_bounds(const struct orca_graphics_surface *surface,
                       const struct orca_graphics_rect *rectangle,
                       const struct orca_graphics_rect *clip, struct bounds *out)
{
    int64_t left = maximum(rectangle->x, 0);
    int64_t top = maximum(rectangle->y, 0);
    int64_t right = minimum((int64_t)rectangle->x + rectangle->width,
                            surface->width);
    int64_t bottom = minimum((int64_t)rectangle->y + rectangle->height,
                             surface->height);

    if (clip != nullptr) {
        left = maximum(left, clip->x);
        top = maximum(top, clip->y);
        right = minimum(right, (int64_t)clip->x + clip->width);
        bottom = minimum(bottom, (int64_t)clip->y + clip->height);
    }
    if (left >= right || top >= bottom)
        return 0;
    out->left = (uint32_t)left;
    out->top = (uint32_t)top;
    out->right = (uint32_t)right;
    out->bottom = (uint32_t)bottom;
    return 1;
}

static int valid_blend(const enum orca_graphics_blend &blend)
{
    /* Validate C caller representations before loading a C++ enum value. */
    std::underlying_type_t<orca_graphics_blend> value;
    memcpy(&value, &blend, sizeof(value));
    return value == ORCA_GRAPHICS_SOURCE || value == ORCA_GRAPHICS_SOURCE_OVER;
}

static void source_over(std::span<uint8_t, 4> destination, std::span<const uint8_t, 4> source)
{
    unsigned int inverse = 255u - source[3];
    unsigned int channel;

    for (channel = 0; channel < 4; ++channel)
        destination[channel] = (uint8_t)(source[channel] +
            (destination[channel] * inverse + 127u) / 255u);
}

int orca_graphics_fill_rect(const struct orca_graphics_surface *surface,
                            const struct orca_graphics_rect *rectangle,
                            const struct orca_graphics_rect *clip,
                            struct orca_graphics_color color,
                            enum orca_graphics_blend blend)
{
    struct orca_graphics_surface destination;
    struct bounds bounds;
    const std::array<uint8_t, 4> pixel{ color.red, color.green, color.blue, color.alpha };
    size_t span;
    uint32_t x, y;
    int status;

    if (surface == nullptr || rectangle == nullptr || !valid_blend(blend) ||
        color.red > color.alpha || color.green > color.alpha ||
        color.blue > color.alpha)
        return -EINVAL;
    destination = *surface;
    status = surface_span(&destination, &span);
    if (status != 0)
        return status;
    if (!fill_bounds(&destination, rectangle, clip, &bounds))
        return 0;
    if (blend == ORCA_GRAPHICS_SOURCE_OVER && color.alpha == 0)
        return 0;

    for (y = bounds.top; y < bounds.bottom; ++y) {
        uint8_t *row = destination.pixels + (size_t)y * destination.stride_bytes +
                       (size_t)bounds.left * 4;

        for (x = bounds.left; x < bounds.right; ++x, row += 4) {
            if (blend == ORCA_GRAPHICS_SOURCE || color.alpha == 255)
                memcpy(row, pixel.data(), pixel.size());
            else
                source_over(std::span<uint8_t, 4>(row, 4), pixel);
        }
    }
    return 0;
}

static int clip_blit_axis(int64_t source_start, int64_t destination_start,
                          uint32_t extent, uint32_t source_limit,
                          uint32_t destination_limit, int64_t clip_start,
                          int64_t clip_end, struct blit_axis *out)
{
    int64_t lower = maximum(0, -source_start);
    int64_t upper = minimum(extent, (int64_t)source_limit - source_start);

    lower = maximum(lower, -destination_start);
    upper = minimum(upper, (int64_t)destination_limit - destination_start);
    lower = maximum(lower, clip_start - destination_start);
    upper = minimum(upper, clip_end - destination_start);
    if (lower >= upper)
        return 0;
    out->source = (uint32_t)(source_start + lower);
    out->destination = (uint32_t)(destination_start + lower);
    out->length = (uint32_t)(upper - lower);
    return 1;
}

int orca_graphics_blit(const struct orca_graphics_surface *destination,
                       int32_t destination_x, int32_t destination_y,
                       const struct orca_graphics_surface *source,
                       const struct orca_graphics_rect *source_rectangle,
                       const struct orca_graphics_rect *clip,
                       enum orca_graphics_blend blend)
{
    struct orca_graphics_surface target, origin;
    struct orca_graphics_rect requested;
    struct blit_axis horizontal, vertical;
    size_t source_span, destination_span;
    uintptr_t source_address, destination_address;
    uint32_t x, y;
    int status;

    if (destination == nullptr || source == nullptr || !valid_blend(blend))
        return -EINVAL;
    target = *destination;
    origin = *source;
    status = surface_span(&target, &destination_span);
    if (status != 0)
        return status;
    status = surface_span(&origin, &source_span);
    if (status != 0)
        return status;
    requested = source_rectangle == nullptr ?
        orca_graphics_rect{ 0, 0, origin.width, origin.height } :
        *source_rectangle;
    if (!clip_blit_axis(requested.x, destination_x, requested.width, origin.width,
                        target.width, clip == nullptr ? 0 : clip->x,
                        clip == nullptr ? target.width : (int64_t)clip->x + clip->width,
                        &horizontal) ||
        !clip_blit_axis(requested.y, destination_y, requested.height, origin.height,
                        target.height, clip == nullptr ? 0 : clip->y,
                        clip == nullptr ? target.height : (int64_t)clip->y + clip->height,
                        &vertical))
        return 0;

    source_address = (uintptr_t)origin.pixels;
    destination_address = (uintptr_t)target.pixels;
    if (source_address < destination_address + destination_span &&
        destination_address < source_address + source_span)
        return -EINVAL;

    for (y = 0; y < vertical.length; ++y) {
        uint8_t *to = target.pixels +
            (size_t)(vertical.destination + y) * target.stride_bytes +
            (size_t)horizontal.destination * 4;
        const uint8_t *from = origin.pixels +
            (size_t)(vertical.source + y) * origin.stride_bytes +
            (size_t)horizontal.source * 4;

        if (blend == ORCA_GRAPHICS_SOURCE) {
            memcpy(to, from, (size_t)horizontal.length * 4);
            continue;
        }
        for (x = 0; x < horizontal.length; ++x, to += 4, from += 4)
            source_over(std::span<uint8_t, 4>(to, 4), std::span<const uint8_t, 4>(from, 4));
    }
    return 0;
}
