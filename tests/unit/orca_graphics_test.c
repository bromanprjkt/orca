#include <orca/graphics.h>

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define GUARD 16
#define DESTINATION_STRIDE 25
#define DESTINATION_SPAN (3 * DESTINATION_STRIDE + 5 * 4)
#define SOURCE_STRIDE 21
#define SOURCE_SPAN (2 * SOURCE_STRIDE + 4 * 4)

static uint32_t random_state = 0x4f524341;

static uint32_t next_random(void)
{
    random_state = random_state * UINT32_C(1664525) + UINT32_C(1013904223);
    return random_state;
}

static int32_t random_coordinate(void)
{
    return (int32_t)(next_random() % 17) - 8;
}

static struct orca_graphics_rect random_rectangle(void)
{
    struct orca_graphics_rect result;

    result.x = random_coordinate();
    result.y = random_coordinate();
    result.width = next_random() % 16;
    result.height = next_random() % 16;
    return result;
}

static struct orca_graphics_color random_color(void)
{
    struct orca_graphics_color result;

    result.alpha = (uint8_t)next_random();
    result.red = (uint8_t)(next_random() % (result.alpha + 1u));
    result.green = (uint8_t)(next_random() % (result.alpha + 1u));
    result.blue = (uint8_t)(next_random() % (result.alpha + 1u));
    return result;
}

static void populate(struct orca_graphics_surface *surface)
{
    uint32_t x, y;

    for (y = 0; y < surface->height; ++y) {
        for (x = 0; x < surface->width; ++x) {
            struct orca_graphics_color color = random_color();
            uint8_t *pixel = surface->pixels + y * surface->stride_bytes + x * 4;

            pixel[0] = color.red;
            pixel[1] = color.green;
            pixel[2] = color.blue;
            pixel[3] = color.alpha;
        }
    }
}

static int contains(const struct orca_graphics_rect *rectangle, int64_t x, int64_t y)
{
    return x >= rectangle->x && y >= rectangle->y &&
           x - rectangle->x < rectangle->width &&
           y - rectangle->y < rectangle->height;
}

static void expected_pixel(uint8_t *destination, const uint8_t *source,
                            enum orca_graphics_blend blend)
{
    unsigned int channel;

    for (channel = 0; channel < 4; ++channel) {
        unsigned int product = destination[channel] * (255u - source[3]);
        unsigned int quotient = product / 255;

        if (product % 255 >= 128)
            ++quotient;
        destination[channel] = blend == ORCA_GRAPHICS_SOURCE ? source[channel] :
                               (uint8_t)(source[channel] + quotient);
    }
}

static void test_geometry_and_guards(void)
{
    uint8_t destination[GUARD + DESTINATION_SPAN + GUARD];
    uint8_t original[sizeof(destination)], expected[sizeof(destination)];
    uint8_t source[GUARD + SOURCE_SPAN + GUARD], source_copy[sizeof(source)];
    struct orca_graphics_surface target, origin;
    unsigned int iteration;

    assert(orca_graphics_surface_init(&target, destination + GUARD, DESTINATION_SPAN,
                                      5, 4, DESTINATION_STRIDE) == 0);
    assert(orca_graphics_surface_init(&origin, source + GUARD, SOURCE_SPAN,
                                      4, 3, SOURCE_STRIDE) == 0);
    for (iteration = 0; iteration < 2000; ++iteration) {
        struct orca_graphics_rect rectangle = random_rectangle();
        struct orca_graphics_rect clip = random_rectangle();
        const struct orca_graphics_rect *active_clip = iteration % 3 ? &clip : NULL;
        struct orca_graphics_color color = random_color();
        uint8_t pixel[4] = { color.red, color.green, color.blue, color.alpha };
        enum orca_graphics_blend blend = iteration % 2 ?
            ORCA_GRAPHICS_SOURCE : ORCA_GRAPHICS_SOURCE_OVER;
        int32_t dx = random_coordinate(), dy = random_coordinate();
        uint32_t x, y;

        memset(destination, 0xa5, sizeof(destination));
        memset(source, 0x5a, sizeof(source));
        populate(&target);
        populate(&origin);
        memcpy(original, destination, sizeof(destination));
        memcpy(expected, destination, sizeof(destination));
        memcpy(source_copy, source, sizeof(source));

        for (y = 0; y < target.height; ++y) {
            for (x = 0; x < target.width; ++x) {
                if (contains(&rectangle, x, y) &&
                    (active_clip == NULL || contains(active_clip, x, y)))
                    expected_pixel(expected + GUARD + y * DESTINATION_STRIDE + x * 4,
                                     pixel, blend);
            }
        }
        assert(orca_graphics_fill_rect(&target, &rectangle, active_clip, color, blend) == 0);
        assert(memcmp(destination, expected, sizeof(destination)) == 0);

        memcpy(destination, original, sizeof(destination));
        memcpy(expected, original, sizeof(destination));
        for (y = 0; y < target.height; ++y) {
            for (x = 0; x < target.width; ++x) {
                int64_t sx = rectangle.x + (int64_t)x - dx;
                int64_t sy = rectangle.y + (int64_t)y - dy;

                if ((int64_t)x - dx < 0 || (int64_t)y - dy < 0 ||
                    (int64_t)x - dx >= rectangle.width ||
                    (int64_t)y - dy >= rectangle.height || sx < 0 || sy < 0 ||
                    sx >= origin.width || sy >= origin.height ||
                    (active_clip != NULL && !contains(active_clip, x, y)))
                    continue;
                expected_pixel(expected + GUARD + y * DESTINATION_STRIDE + x * 4,
                                 origin.pixels + (size_t)sy * SOURCE_STRIDE + (size_t)sx * 4,
                                 blend);
            }
        }
        assert(orca_graphics_blit(&target, dx, dy, &origin, &rectangle, active_clip, blend) == 0);
        assert(memcmp(destination, expected, sizeof(destination)) == 0);
        assert(memcmp(source, source_copy, sizeof(source)) == 0);
    }
}

static void test_rounding(void)
{
    uint8_t storage[4], expected[4];
    struct orca_graphics_surface surface;
    struct orca_graphics_rect rectangle = { 0, 0, 1, 1 };
    unsigned int alpha, channel;

    assert(orca_graphics_surface_init(&surface, storage, 4, 1, 1, 4) == 0);
    for (alpha = 0; alpha < 256; ++alpha) {
        struct orca_graphics_color color = {
            (uint8_t)(alpha / 2), (uint8_t)alpha, 0, (uint8_t)alpha
        };
        uint8_t pixel[4] = { color.red, color.green, color.blue, color.alpha };

        for (channel = 0; channel < 256; ++channel) {
            storage[0] = (uint8_t)channel;
            storage[1] = (uint8_t)(255 - channel);
            storage[2] = 255;
            storage[3] = 255;
            memcpy(expected, storage, 4);
            expected_pixel(expected, pixel, ORCA_GRAPHICS_SOURCE_OVER);
            assert(orca_graphics_fill_rect(&surface, &rectangle, NULL, color,
                                           ORCA_GRAPHICS_SOURCE_OVER) == 0);
            assert(memcmp(storage, expected, 4) == 0);
        }
    }
}

static void test_rejection_and_extremes(void)
{
    uint8_t storage[32], before[32];
    struct orca_graphics_surface surface, original, empty, overlapping;
    struct orca_graphics_color color = { 1, 2, 3, 4 };
    struct orca_graphics_rect rectangle = { INT32_MIN, INT32_MIN, UINT32_MAX, UINT32_MAX };

    memset(storage, 0xa5, sizeof(storage));
    assert(orca_graphics_surface_init(&surface, storage, sizeof(storage), 2, 2, 8) == 0);
    original = surface;
    assert(orca_graphics_surface_init(&surface, NULL, 16, 2, 2, 8) == -EINVAL);
    assert(memcmp(&surface, &original, sizeof(surface)) == 0);
    assert(orca_graphics_surface_init(&surface, storage, 15, 2, 2, 8) == -ENOBUFS);
    assert(orca_graphics_surface_init(&surface, storage, SIZE_MAX, 1, 3, SIZE_MAX) == -EOVERFLOW);
    assert(orca_graphics_surface_init(&surface, storage, SIZE_MAX, 1, 2, SIZE_MAX - 1) == -EOVERFLOW);
    assert(orca_graphics_surface_init(&surface, (uint8_t *)(UINTPTR_MAX - 2), 4, 1, 1, 4) == -EOVERFLOW);
    assert(memcmp(&surface, &original, sizeof(surface)) == 0);
    assert(orca_graphics_surface_init(NULL, storage, 4, 1, 1, 4) == -EINVAL);
    assert(orca_graphics_fill_rect(&surface, &rectangle, NULL, color, ORCA_GRAPHICS_SOURCE) == 0);
    assert(storage[0] == 1 && storage[15] == 4 && storage[16] == 0xa5);
    memcpy(before, storage, sizeof(storage));

    assert(orca_graphics_surface_init(&empty, NULL, 0, 0, UINT32_MAX, SIZE_MAX) == 0);
    assert(orca_graphics_fill_rect(&empty, &rectangle, NULL, color, ORCA_GRAPHICS_SOURCE) == 0);
    assert(orca_graphics_blit(&surface, 0, 0, &empty, NULL, NULL, ORCA_GRAPHICS_SOURCE) == 0);
    assert(orca_graphics_blit(&empty, 0, 0, &surface, NULL, NULL, ORCA_GRAPHICS_SOURCE) == 0);
    assert(orca_graphics_surface_init(&empty, NULL, 0, UINT32_MAX, 0, SIZE_MAX) == 0);
    assert(orca_graphics_fill_rect(&empty, &rectangle, NULL, color, ORCA_GRAPHICS_SOURCE) == 0);
    assert(orca_graphics_blit(&surface, INT32_MIN, INT32_MAX, &surface, NULL, NULL,
                              ORCA_GRAPHICS_SOURCE_OVER) == 0);
    assert(orca_graphics_blit(&surface, 0, 0, &surface, NULL, NULL, ORCA_GRAPHICS_SOURCE) == -EINVAL);
    assert(orca_graphics_surface_init(&overlapping, storage + 4, 8, 2, 1, 8) == 0);
    assert(orca_graphics_blit(&surface, 0, 0, &overlapping, NULL, NULL,
                              ORCA_GRAPHICS_SOURCE) == -EINVAL);
    assert(memcmp(storage, before, sizeof(storage)) == 0);

    color.red = 5;
    assert(orca_graphics_fill_rect(&surface, &rectangle, NULL, color, ORCA_GRAPHICS_SOURCE) == -EINVAL);
    color.red = 1;
    for (size_t index = 0; index < 3; ++index) {
        const int invalid[] = { -1, 2, INT_MAX };
        enum orca_graphics_blend blend = (enum orca_graphics_blend)invalid[index];

        assert(orca_graphics_fill_rect(&surface, &rectangle, NULL, color, blend) == -EINVAL);
        assert(orca_graphics_blit(&surface, 0, 0, &surface, NULL, NULL, blend) == -EINVAL);
        assert(memcmp(storage, before, sizeof(storage)) == 0);
    }
    assert(orca_graphics_fill_rect(NULL, &rectangle, NULL, color, ORCA_GRAPHICS_SOURCE) == -EINVAL);
    assert(orca_graphics_fill_rect(&surface, NULL, NULL, color, ORCA_GRAPHICS_SOURCE) == -EINVAL);
    assert(orca_graphics_blit(NULL, 0, 0, &surface, NULL, NULL, ORCA_GRAPHICS_SOURCE) == -EINVAL);
    assert(orca_graphics_blit(&surface, 0, 0, NULL, NULL, NULL, ORCA_GRAPHICS_SOURCE) == -EINVAL);
    surface.api_version = 2;
    assert(orca_graphics_fill_rect(&surface, &rectangle, NULL, color, ORCA_GRAPHICS_SOURCE) == -EINVAL);
    surface = original;
    surface.size_bytes = 0;
    assert(orca_graphics_blit(&surface, 0, 0, &overlapping, NULL, NULL,
                              ORCA_GRAPHICS_SOURCE) == -ENOBUFS);
    assert(memcmp(storage, before, sizeof(storage)) == 0);
}

int main(void)
{
    test_geometry_and_guards();
    test_rounding();
    test_rejection_and_extremes();
    puts("ORCA raster fixture passed");
    return 0;
}
