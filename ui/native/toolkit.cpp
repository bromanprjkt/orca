#include <orca/ui.h>

#include <array>
#include <iterator>
#include <span>

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>

/* These simple 5x7 glyph shapes were authored for this source. Each row uses
 * the low five bits, with bit four at the left edge. This is a limited text
 * renderer for the first native interface, without imported font data.
 */
struct glyph { char character; std::array<uint8_t, 7> rows; };
static constexpr struct glyph glyphs[] = {
    { 'A', { 14, 17, 17, 31, 17, 17, 17 } },
    { 'B', { 30, 17, 17, 30, 17, 17, 30 } },
    { 'C', { 14, 17, 16, 16, 16, 17, 14 } },
    { 'D', { 30, 17, 17, 17, 17, 17, 30 } },
    { 'E', { 31, 16, 16, 30, 16, 16, 31 } },
    { 'F', { 31, 16, 16, 30, 16, 16, 16 } },
    { 'G', { 14, 17, 16, 23, 17, 17, 14 } },
    { 'H', { 17, 17, 17, 31, 17, 17, 17 } },
    { 'I', { 14, 4, 4, 4, 4, 4, 14 } },
    { 'J', { 7, 2, 2, 2, 18, 18, 12 } },
    { 'K', { 17, 18, 20, 24, 20, 18, 17 } },
    { 'L', { 16, 16, 16, 16, 16, 16, 31 } },
    { 'M', { 17, 27, 21, 21, 17, 17, 17 } },
    { 'N', { 17, 25, 25, 21, 19, 19, 17 } },
    { 'O', { 14, 17, 17, 17, 17, 17, 14 } },
    { 'P', { 30, 17, 17, 30, 16, 16, 16 } },
    { 'Q', { 14, 17, 17, 17, 21, 18, 13 } },
    { 'R', { 30, 17, 17, 30, 20, 18, 17 } },
    { 'S', { 15, 16, 16, 14, 1, 1, 30 } },
    { 'T', { 31, 4, 4, 4, 4, 4, 4 } },
    { 'U', { 17, 17, 17, 17, 17, 17, 14 } },
    { 'V', { 17, 17, 17, 17, 17, 10, 4 } },
    { 'W', { 17, 17, 17, 21, 21, 27, 17 } },
    { 'X', { 17, 17, 10, 4, 10, 17, 17 } },
    { 'Y', { 17, 17, 10, 4, 4, 4, 4 } },
    { 'Z', { 31, 1, 2, 4, 8, 16, 31 } },
    { 'a', { 0, 0, 14, 1, 15, 17, 15 } },
    { 'b', { 16, 16, 30, 17, 17, 17, 30 } },
    { 'c', { 0, 0, 14, 17, 16, 17, 14 } },
    { 'd', { 1, 1, 15, 17, 17, 17, 15 } },
    { 'e', { 0, 0, 14, 17, 31, 16, 14 } },
    { 'f', { 6, 8, 28, 8, 8, 8, 8 } },
    { 'g', { 0, 15, 17, 17, 15, 1, 14 } },
    { 'h', { 16, 16, 30, 17, 17, 17, 17 } },
    { 'i', { 4, 0, 12, 4, 4, 4, 14 } },
    { 'j', { 2, 0, 6, 2, 2, 18, 12 } },
    { 'k', { 16, 16, 18, 20, 24, 20, 18 } },
    { 'l', { 12, 4, 4, 4, 4, 4, 14 } },
    { 'm', { 0, 0, 26, 21, 21, 21, 21 } },
    { 'n', { 0, 0, 30, 17, 17, 17, 17 } },
    { 'o', { 0, 0, 14, 17, 17, 17, 14 } },
    { 'p', { 0, 30, 17, 17, 30, 16, 16 } },
    { 'q', { 0, 15, 17, 17, 15, 1, 1 } },
    { 'r', { 0, 0, 22, 25, 16, 16, 16 } },
    { 's', { 0, 0, 15, 16, 14, 1, 30 } },
    { 't', { 8, 8, 28, 8, 8, 9, 6 } },
    { 'u', { 0, 0, 17, 17, 17, 19, 13 } },
    { 'v', { 0, 0, 17, 17, 17, 10, 4 } },
    { 'w', { 0, 0, 17, 17, 21, 21, 10 } },
    { 'x', { 0, 0, 17, 10, 4, 10, 17 } },
    { 'y', { 0, 17, 17, 17, 15, 1, 14 } },
    { 'z', { 0, 0, 31, 2, 4, 8, 31 } },
    { '0', { 14, 17, 19, 21, 25, 17, 14 } },
    { '1', { 4, 12, 4, 4, 4, 4, 14 } },
    { '2', { 14, 17, 1, 2, 4, 8, 31 } },
    { '3', { 30, 1, 1, 14, 1, 1, 30 } },
    { '4', { 2, 6, 10, 18, 31, 2, 2 } },
    { '5', { 31, 16, 16, 30, 1, 1, 30 } },
    { '6', { 14, 16, 16, 30, 17, 17, 14 } },
    { '7', { 31, 1, 2, 4, 8, 8, 8 } },
    { '8', { 14, 17, 17, 14, 17, 17, 14 } },
    { '9', { 14, 17, 17, 15, 1, 1, 14 } },
    { '.', { 0, 0, 0, 0, 0, 6, 6 } },
    { ',', { 0, 0, 0, 0, 6, 6, 4 } },
    { ':', { 0, 6, 6, 0, 6, 6, 0 } },
    { ';', { 0, 6, 6, 0, 6, 6, 4 } },
    { '-', { 0, 0, 0, 31, 0, 0, 0 } },
    { '_', { 0, 0, 0, 0, 0, 0, 31 } },
    { '+', { 0, 4, 4, 31, 4, 4, 0 } },
    { '=', { 0, 0, 31, 0, 31, 0, 0 } },
    { '/', { 1, 2, 2, 4, 8, 8, 16 } },
    { '\\', { 16, 8, 8, 4, 2, 2, 1 } },
    { '%', { 17, 2, 4, 4, 4, 8, 17 } },
    { '!', { 4, 4, 4, 4, 4, 0, 4 } },
    { '?', { 14, 17, 1, 2, 4, 0, 4 } },
    { '(', { 2, 4, 8, 8, 8, 4, 2 } },
    { ')', { 8, 4, 2, 2, 2, 4, 8 } },
    { '[', { 14, 8, 8, 8, 8, 8, 14 } },
    { ']', { 14, 2, 2, 2, 2, 2, 14 } },
    { '<', { 1, 2, 4, 8, 4, 2, 1 } },
    { '>', { 16, 8, 4, 2, 4, 8, 16 } },
    { '*', { 0, 21, 14, 31, 14, 21, 0 } },
    { '#', { 10, 10, 31, 10, 31, 10, 10 } },
    { 39, { 4, 4, 8, 0, 0, 0, 0 } },
    { 34, { 10, 10, 20, 0, 0, 0, 0 } },
    { '|', { 4, 4, 4, 4, 4, 4, 4 } },
    { '@', { 14, 17, 23, 21, 23, 16, 14 } },
    { '&', { 12, 18, 20, 8, 21, 18, 13 } },
    { '$', { 4, 15, 20, 14, 5, 30, 4 } },
    { '^', { 4, 10, 17, 0, 0, 0, 0 } },
    { 96, { 8, 4, 2, 0, 0, 0, 0 } },
    { '{', { 2, 4, 4, 8, 4, 4, 2 } },
    { '}', { 8, 4, 4, 2, 4, 4, 8 } },
    { '~', { 0, 0, 8, 21, 2, 0, 0 } },
    { ' ', { 0, 0, 0, 0, 0, 0, 0 } }
};

static_assert([] {
    for (const auto &glyph : glyphs)
        for (uint8_t row : glyph.rows)
            if (row > 31)
                return false;
    return true;
}(), "glyph rows must fit the five-pixel cell");

static int valid_context(const struct orca_ui_context *context)
{
    struct orca_graphics_surface checked;
    if (context == nullptr || context->api_version != ORCA_UI_API_VERSION ||
        context->surface.api_version != ORCA_GRAPHICS_API_VERSION)
        return -EINVAL;
    return orca_graphics_surface_init(&checked, context->surface.pixels,
        context->surface.size_bytes, context->surface.width, context->surface.height,
        context->surface.stride_bytes);
}

int orca_ui_init(struct orca_ui_context *out, const struct orca_graphics_surface *surface)
{
    struct orca_ui_context candidate;
    int result;
    if (out == nullptr || surface == nullptr || surface->api_version != ORCA_GRAPHICS_API_VERSION)
        return -EINVAL;
    candidate.api_version = ORCA_UI_API_VERSION;
    result = orca_graphics_surface_init(&candidate.surface, surface->pixels, surface->size_bytes,
                                      surface->width, surface->height, surface->stride_bytes);
    if (result != 0)
        return result;
    candidate.clip = orca_graphics_rect{ 0, 0, surface->width, surface->height };
    *out = candidate;
    return 0;
}

int orca_ui_clear(struct orca_ui_context *context, struct orca_graphics_color color)
{
    struct orca_graphics_rect all;
    int result = valid_context(context);
    if (result != 0)
        return result;
    all = orca_graphics_rect{ 0, 0, context->surface.width, context->surface.height };
    return orca_graphics_fill_rect(&context->surface, &all, nullptr, color, ORCA_GRAPHICS_SOURCE);
}

int orca_ui_panel(struct orca_ui_context *context, struct orca_graphics_rect rectangle,
                  uint32_t radius, struct orca_graphics_color color)
{
    struct orca_graphics_rect row;
    uint32_t y, inset;
    int result = valid_context(context);
    if (result != 0)
        return result;
    if (radius > 64 || color.red > color.alpha || color.green > color.alpha || color.blue > color.alpha)
        return -EINVAL;
    if (radius > rectangle.width / 2)
        radius = rectangle.width / 2;
    if (radius > rectangle.height / 2)
        radius = rectangle.height / 2;
    if (radius == 0)
        return orca_graphics_fill_rect(&context->surface, &rectangle, &context->clip, color,
                                      ORCA_GRAPHICS_SOURCE_OVER);
    if ((int64_t)rectangle.x + radius > INT32_MAX ||
        (int64_t)rectangle.y + rectangle.height > INT32_MAX)
        return -EOVERFLOW;
    row = rectangle;
    row.y += (int32_t)radius;
    row.height -= radius * 2;
    result = orca_graphics_fill_rect(&context->surface, &row, &context->clip, color, ORCA_GRAPHICS_SOURCE_OVER);
    if (result != 0)
        return result;
    /* At most 128 circle edge rows, independent of rectangle height. */
    for (y = 0; y < radius; ++y) {
        int32_t distance = (int32_t)(radius - y - 1);
        inset = radius;
        while (inset > 0 && (int64_t)(radius - inset) * (radius - inset) +
               (int64_t)distance * distance < (int64_t)radius * radius)
            --inset;
        row = orca_graphics_rect{ rectangle.x + (int32_t)inset,
                                         rectangle.y + (int32_t)y, rectangle.width - inset * 2, 1 };
        result = orca_graphics_fill_rect(&context->surface, &row, &context->clip, color, ORCA_GRAPHICS_SOURCE_OVER);
        if (result != 0)
            return result;
        row.y = (int32_t)((int64_t)rectangle.y + rectangle.height - y - 1);
        result = orca_graphics_fill_rect(&context->surface, &row, &context->clip, color, ORCA_GRAPHICS_SOURCE_OVER);
        if (result != 0)
            return result;
    }
    return 0;
}

int orca_ui_text_width(const char *text, uint32_t scale, uint32_t *out)
{
    size_t index;
    if (text == nullptr || out == nullptr || scale == 0 || scale > 8)
        return -EINVAL;
    for (index = 0; index <= ORCA_UI_TEXT_MAXIMUM; ++index) {
        unsigned char character = (unsigned char)text[index];
        if (character == '\0') {
            *out = (uint32_t)index * 6 * scale;
            return 0;
        }
        if (character < 32 || character > 126)
            return -EILSEQ;
    }
    return -E2BIG;
}

static std::span<const uint8_t, 7> glyph_rows(unsigned char character)
{
    for (const auto &glyph : glyphs)
        if (static_cast<unsigned char>(glyph.character) == character)
            return glyph.rows;
    return glyphs[std::size(glyphs) - 1].rows;
}

int orca_ui_text(struct orca_ui_context *context, int32_t x, int32_t y,
                 const char *text, uint32_t scale, struct orca_graphics_color color)
{
    uint32_t width, row, column;
    size_t index;
    int result = valid_context(context);
    if (result != 0)
        return result;
    result = orca_ui_text_width(text, scale, &width);
    if (result != 0)
        return result;
    if ((int64_t)x + width > INT32_MAX || (int64_t)y + 7 * scale > INT32_MAX)
        return -EOVERFLOW;
    if (color.red > color.alpha || color.green > color.alpha || color.blue > color.alpha)
        return -EINVAL;
    for (index = 0; text[index] != '\0'; ++index) {
        const auto rows = glyph_rows((unsigned char)text[index]);
        for (row = 0; row < 7; ++row)
            for (column = 0; column < 5; ++column)
                if (rows[row] & (1u << (4 - column))) {
                    struct orca_graphics_rect pixel = { x + (int32_t)(index * 6 * scale + column * scale),
                                                        y + (int32_t)(row * scale), scale, scale };
                    result = orca_graphics_fill_rect(&context->surface, &pixel, &context->clip, color,
                                                    ORCA_GRAPHICS_SOURCE_OVER);
                    if (result != 0)
                        return result;
                }
    }
    return 0;
}

int orca_ui_button(struct orca_ui_context *context, struct orca_graphics_rect rectangle,
                   const char *text, uint32_t scale, int pressed,
                   struct orca_graphics_color background, struct orca_graphics_color foreground)
{
    uint32_t width;
    int64_t x, y;
    int result = orca_ui_text_width(text, scale, &width);
    if (result != 0)
        return result;
    if (foreground.red > foreground.alpha || foreground.green > foreground.alpha || foreground.blue > foreground.alpha ||
        background.red > background.alpha || background.green > background.alpha || background.blue > background.alpha)
        return -EINVAL;
    x = (int64_t)rectangle.x + ((int64_t)rectangle.width - width) / 2;
    y = (int64_t)rectangle.y + ((int64_t)rectangle.height - 7 * scale) / 2;
    if (x < INT32_MIN || x > INT32_MAX || y < INT32_MIN || y > INT32_MAX ||
        x + width > INT32_MAX || y + 7 * scale > INT32_MAX)
        return -EOVERFLOW;
    if (pressed) {
        background.red = (uint8_t)(background.red * 3u / 4u);
        background.green = (uint8_t)(background.green * 3u / 4u);
        background.blue = (uint8_t)(background.blue * 3u / 4u);
    }
    result = orca_ui_panel(context, rectangle, 12, background);
    if (result != 0)
        return result;
    return orca_ui_text(context, (int32_t)x, (int32_t)y, text, scale, foreground);
}

int orca_ui_contains(struct orca_graphics_rect rectangle, int32_t x, int32_t y)
{
    return x >= rectangle.x && y >= rectangle.y &&
           (int64_t)x < (int64_t)rectangle.x + rectangle.width &&
           (int64_t)y < (int64_t)rectangle.y + rectangle.height;
}

int orca_ui_press(struct orca_ui_pointer *pointer, uint32_t id,
                  struct orca_graphics_rect rectangle, int32_t x, int32_t y)
{
    if (pointer == nullptr || id == 0)
        return -EINVAL;
    if (pointer->active_id != 0 || !orca_ui_contains(rectangle, x, y))
        return 0;
    pointer->active_id = id;
    pointer->x = x;
    pointer->y = y;
    pointer->down = 1;
    return 1;
}

int orca_ui_release(struct orca_ui_pointer *pointer, uint32_t id,
                    struct orca_graphics_rect rectangle, int32_t x, int32_t y)
{
    int activated;
    if (pointer == nullptr || id == 0)
        return -EINVAL;
    if (pointer->active_id != id)
        return 0;
    activated = pointer->down && orca_ui_contains(rectangle, x, y);
    orca_ui_cancel(pointer);
    return activated;
}

void orca_ui_cancel(struct orca_ui_pointer *pointer)
{
    if (pointer != nullptr)
        memset(pointer, 0, sizeof(*pointer));
}
