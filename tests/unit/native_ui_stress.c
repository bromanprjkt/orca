#include <orca/ui.h>
#include "../../applications/native/calculator_engine.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t state = 0x4f524341u;

static uint32_t random_word(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

int main(void)
{
    uint8_t storage[16 + 144 * 24 + 16];
    struct orca_graphics_surface surface;
    struct orca_ui_context context;
    struct orca_ui_pointer pointer = { 0 };
    struct calculator calculator;
    static const char *const keys[] = { "0", "1", "9", ".", "AC", "DEL", "+/-", "%",
                                        "+", "-", "*", "/", "=", "invalid", "" };
    memset(storage, 0xa5, sizeof(storage));
    assert(orca_graphics_surface_init(&surface, storage + 16, 144 * 24, 32, 24, 144) == 0);
    assert(orca_ui_init(&context, &surface) == 0);
    calculator_init(&calculator);
    for (unsigned iteration = 0; iteration < 20000; ++iteration) {
        struct orca_graphics_rect rectangle = { (int32_t)random_word(), (int32_t)random_word(),
                                                random_word(), random_word() };
        struct orca_graphics_color color = { 40, 80, 120, 128 };
        int32_t x = (int32_t)random_word(), y = (int32_t)random_word();
        orca_ui_panel(&context, rectangle, random_word() % 66, color);
        orca_ui_text(&context, x, y, "ORCA 123+-*/=", random_word() % 10, color);
        orca_ui_button(&context, rectangle, "TEST", 1, 1, color, color);
        orca_ui_press(&pointer, 1, rectangle, x, y);
        orca_ui_release(&pointer, 1, rectangle, x, y);
        orca_ui_cancel(&pointer);
        calculator_key(&calculator, keys[random_word() % (sizeof(keys) / sizeof(keys[0]))]);
        assert(memchr(calculator.display, 0, sizeof(calculator.display)) != NULL);
        assert(storage[0] == 0xa5 && storage[sizeof(storage) - 1] == 0xa5);
        for (unsigned row = 0; row < 24; ++row)
            for (unsigned column = 128; column < 144; ++column)
                assert(storage[16 + row * 144 + column] == 0xa5);
    }
    puts("Native UI raster and calculator sanitizer stress passed");
    return 0;
}
