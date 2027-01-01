#define _POSIX_C_SOURCE 200809L
#include <orca/surface.h>
#include <orca/ui.h>
#include "calculator_engine.h"

#include <errno.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t running = 1;
static const char *const keys[] = { "AC", "+/-", "%", "/", "7", "8", "9", "*",
                                    "4", "5", "6", "-", "1", "2", "3", "+", "DEL", "0", ".", "=" };
static const struct orca_graphics_color foreground = { 239, 244, 255, 255 };

static void stop(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static struct orca_graphics_rect key_rectangle(const struct orca_ui_context *ui, unsigned key)
{
    uint32_t gap = 8, side = 16;
    uint32_t width = (ui->surface.width - side * 2 - gap * 3) / 4;
    uint32_t top = ui->surface.height / 3;
    uint32_t height = (ui->surface.height - top - 32 - gap * 4) / 5;
    return (struct orca_graphics_rect){ (int32_t)(side + key % 4 * (width + gap)),
                                       (int32_t)(top + key / 4 * (height + gap)), width, height };
}

static int render(struct orca_ui_context *ui, const struct calculator *calculator,
                   const struct orca_ui_pointer *pointer)
{
    uint32_t scale = ui->surface.width >= 600 ? 4 : 2;
    uint32_t width, result_scale = scale + 1;
    unsigned index;
    int result = orca_ui_clear(ui, (struct orca_graphics_color){ 11, 16, 28, 255 });
    if (result != 0)
        return result;
    result = orca_ui_text(ui, 16, 24, "Calculator", scale, foreground);
    if (result != 0)
        return result;
    while (result_scale > 1) {
        orca_ui_text_width(calculator->display, result_scale, &width);
        if (width <= ui->surface.width - 32)
            break;
        --result_scale;
    }
    orca_ui_text_width(calculator->display, result_scale, &width);
    result = orca_ui_text(ui, (int32_t)(ui->surface.width - 16 - width),
                         (int32_t)(ui->surface.height / 3 - 40), calculator->display,
                         result_scale, foreground);
    if (result != 0)
        return result;
    for (index = 0; index < sizeof(keys) / sizeof(keys[0]); ++index) {
        struct orca_graphics_color background = index % 4 == 3 ?
            (struct orca_graphics_color){ 45, 104, 218, 255 } :
            (struct orca_graphics_color){ 35, 45, 65, 255 };
        result = orca_ui_button(ui, key_rectangle(ui, index), keys[index], scale,
                                pointer->active_id == index + 1, background, foreground);
        if (result != 0)
            return result;
    }
    return orca_ui_panel(ui, (struct orca_graphics_rect){ (int32_t)(ui->surface.width / 2 - 30),
                          (int32_t)ui->surface.height - 13, 60, 3 }, 1, foreground);
}

static const char *keyboard_key(uint32_t code)
{
    if (code >= KEY_1 && code <= KEY_9)
        return keys[(unsigned[]){ 12, 13, 14, 8, 9, 10, 4, 5, 6 }[code - KEY_1]];
    switch (code) {
    case KEY_0: return "0";
    case KEY_DOT: return ".";
    case KEY_ENTER: case KEY_KPENTER: return "=";
    case KEY_BACKSPACE: case KEY_DELETE: return "DEL";
    case KEY_MINUS: case KEY_KPMINUS: return "-";
    case KEY_EQUAL: case KEY_KPPLUS: return "+";
    case KEY_SLASH: case KEY_KPSLASH: return "/";
    case KEY_KPASTERISK: return "*";
    case KEY_C: return "AC";
    default: return NULL;
    }
}

int main(int argc, char **argv)
{
    struct orca_surface *surface = NULL;
    struct orca_ui_context ui;
    struct orca_ui_pointer pointer = { 0 };
    struct calculator calculator;
    struct sigaction action;
    const char *display = getenv("ORCA_DISPLAY");
    int result;
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: orca-calculator (requires ORCA_DISPLAY)");
        return 0;
    }
    if (argc != 1 || display == NULL) {
        fputs("Calculator requires an ORCA native display session.\n", stderr);
        return 2;
    }
    memset(&action, 0, sizeof(action));
    action.sa_handler = stop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    result = orca_surface_connect(display, &surface);
    if (result != 0) {
        fprintf(stderr, "ORCA Calculator connection failed errno=%d\n", -result);
        return 1;
    }
    result = orca_ui_init(&ui, orca_surface_graphics(surface));
    if (result == 0 && (ui.surface.width < 240 || ui.surface.height < 320))
        result = -ENOTSUP;
    calculator_init(&calculator);
    if (result == 0)
        result = render(&ui, &calculator, &pointer);
    if (result == 0)
        result = orca_surface_present(surface);
    if (result == 0) {
        printf("ORCA_NATIVE_APP_READY id=org.orca.calculator surface=%u pid=%ld\n",
               orca_surface_id(surface), (long)getpid());
        fflush(stdout);
    }
    while (running && result == 0) {
        struct orca_surface_event event;
        unsigned index;
        const char *key = NULL;
        int received = orca_surface_wait_event(surface, &event, 250);
        if (received < 0) {
            result = received;
            break;
        }
        if (received == 0)
            continue;
        if (event.type == ORCA_SURFACE_CLOSE)
            break;
        if (event.type == ORCA_SURFACE_FOCUS && !event.value)
            orca_ui_cancel(&pointer);
        if (event.type == ORCA_SURFACE_LOCK)
            orca_ui_cancel(&pointer);
        if (event.type == ORCA_SURFACE_KEY && event.value == ORCA_SURFACE_DOWN) {
            if (event.code == KEY_ESC)
                break;
            key = keyboard_key(event.code);
        }
        if (event.type == ORCA_SURFACE_POINTER || event.type == ORCA_SURFACE_TOUCH) {
            for (index = 0; index < sizeof(keys) / sizeof(keys[0]); ++index) {
                struct orca_graphics_rect rectangle = key_rectangle(&ui, index);
                if (event.value == ORCA_SURFACE_DOWN)
                    orca_ui_press(&pointer, index + 1, rectangle, event.x, event.y);
                if (event.value == ORCA_SURFACE_UP &&
                    orca_ui_release(&pointer, index + 1, rectangle, event.x, event.y) == 1)
                    key = keys[index];
            }
        }
        if (key != NULL) {
            calculator_key(&calculator, key);
        }
        result = render(&ui, &calculator, &pointer);
        if (result == 0)
            result = orca_surface_present(surface);
        if (result == 0 && key != NULL) {
            printf("ORCA_NATIVE_CALCULATOR value=%s\n", calculator.display);
            fflush(stdout);
        }
    }
    orca_surface_close(surface);
    if (result != 0)
        fprintf(stderr, "ORCA Calculator stopped errno=%d\n", -result);
    return result == 0 ? 0 : 1;
}
