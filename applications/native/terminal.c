#define _POSIX_C_SOURCE 200809L
#include <orca/surface.h>
#include <orca/ui.h>
#include "terminal.h"

#include <errno.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct application {
    struct orca_surface *surface;
    struct orca_ui_context ui;
    struct orca_ui_pointer pointer;
    struct terminal_screen screen;
    struct terminal_pty *terminal;
    uint32_t scale;
    uint32_t keyboard_top;
    uint32_t key_height;
    uint32_t key_width;
    int shift;
    int physical_shift;
    int control;
    int symbols;
    int visible;
    int dirty;
    const char *status;
};

static const struct orca_graphics_color background = { 9, 17, 27, 255 };
static const struct orca_graphics_color foreground = { 226, 239, 227, 255 };
static const struct orca_graphics_color secondary = { 147, 170, 189, 255 };
static const char normal[] = "1234567890qwertyuiopasdfghjkl/";
static const char symbols[] = { 33, 64, 35, 36, 37, 94, 38, 42, 40, 41,
    91, 93, 123, 125, 60, 62, 92, 124, 59, 58, 45, 95, 61, 43, 96, 126, 39, 34, 44, 63 };
static volatile sig_atomic_t running = 1;

static void stop(int number)
{
    (void)number;
    running = 0;
}

static struct orca_graphics_rect key_rectangle(const struct application *app, unsigned index)
{
    return (struct orca_graphics_rect){ (int32_t)(12 + index % 10 * (app->key_width + 4)),
        (int32_t)(app->keyboard_top + index / 10 * (app->key_height + 4)),
        app->key_width, app->key_height };
}

static char key_character(const struct application *app, unsigned index)
{
    char value = 0;
    if (index < 30)
        value = app->symbols ? symbols[index] : normal[index];
    else if (index >= 31 && index <= 37)
        value = "zxcvbnm"[index - 31];
    if ((app->shift || app->physical_shift) && value >= 'a' && value <= 'z')
        value = (char)(value - 'a' + 'A');
    return value;
}

static const char *key_label(const struct application *app, unsigned index, char buffer[2])
{
    static const char *const controls[] = { "SYM", "Ctrl-C", "Tab", "Space", "Left",
                                           "Right", "Ctrl-D", "Clear", "Close", "." };
    static const char *const small[] = { "SYM", "^C", "TAB", "SP", "<",
                                        ">", "^D", "CLR", "END", "." };
    if (index == 30)
        return app->key_width < 48 ? "SH" : "Shift";
    if (index == 38)
        return app->key_width < 48 ? "DEL" : "Back";
    if (index == 39)
        return app->key_width < 48 ? "ENT" : "Enter";
    if (index >= 40)
        return (app->key_width < 48 ? small : controls)[index - 40];
    buffer[0] = key_character(app, index);
    buffer[1] = 0;
    return buffer;
}

static int render(struct application *app)
{
    int result = orca_ui_clear(&app->ui, background);
    if (result == 0)
        result = orca_ui_text(&app->ui, 12, 12, "ORCA Terminal", app->scale, foreground);
    if (result == 0)
        result = orca_ui_text(&app->ui, 12, (int32_t)(18 + 8 * app->scale),
                             "Local shell. Same user. Not sandboxed.", 1, secondary);
    if (result == 0)
        result = orca_ui_text(&app->ui, 12, (int32_t)(30 + 8 * app->scale), app->status, 1, secondary);
    for (unsigned row = 0; result == 0 && row < app->screen.rows; ++row)
        result = orca_ui_text(&app->ui, 12, (int32_t)(48 + 8 * app->scale + row * (8 * app->scale + 2)),
                             app->screen.cells[row], app->scale, foreground);
    if (result == 0 && app->terminal != NULL)
        result = orca_ui_panel(&app->ui, (struct orca_graphics_rect){
            (int32_t)(12 + app->screen.cursor_x * app->scale * 6),
            (int32_t)(48 + 8 * app->scale + app->screen.cursor_y * (8 * app->scale + 2) + 7 * app->scale),
            5 * app->scale, 1 }, 0, secondary);
    for (unsigned index = 0; result == 0 && index < 50; ++index) {
        char label[2];
        struct orca_graphics_color key_color = index == 39 ?
            (struct orca_graphics_color){ 34, 89, 137, 255 } :
            (struct orca_graphics_color){ 29, 44, 61, 255 };
        int pressed = app->pointer.active_id == index + 1 || (index == 30 && app->shift) ||
                      (index == 40 && app->symbols);
        result = orca_ui_button(&app->ui, key_rectangle(app, index), key_label(app, index, label),
                               1, pressed, key_color, foreground);
    }
    if (result == 0)
        result = orca_ui_panel(&app->ui, (struct orca_graphics_rect){
            (int32_t)(app->ui.surface.width / 2 - 30), (int32_t)(app->ui.surface.height - 15), 60, 3 }, 1, secondary);
    if (result == 0)
        result = orca_surface_present(app->surface);
    if (result == 0)
        app->dirty = 0;
    return result;
}

static int send_input(struct application *app, const char *bytes, size_t size)
{
    int result;
    if (app->terminal == NULL)
        return 0;
    result = terminal_pty_send(app->terminal, bytes, size);
    if (result == -ENOBUFS) {
        app->status = "Input queue full";
        return 0;
    }
    if (result == 0)
        app->status = "ASCII development terminal";
    return result;
}

static int activate(struct application *app, unsigned index)
{
    char value = key_character(app, index);
    app->dirty = 1;
    if (index == 30) {
        app->shift = !app->shift;
        return 0;
    }
    if (index == 40) {
        app->symbols = !app->symbols;
        return 0;
    }
    if (index == 47) {
        terminal_screen_clear(&app->screen);
        return 0;
    }
    if (index == 48) {
        running = 0;
        return 0;
    }
    if (index == 41)
        return app->terminal == NULL ? 0 : terminal_pty_interrupt(app->terminal);
    switch (index) {
    case 38: value = 127; break;
    case 39: value = 13; break;
    case 42: value = 9; break;
    case 43: value = ' '; break;
    case 44: return send_input(app, "\033[D", 3);
    case 45: return send_input(app, "\033[C", 3);
    case 46: value = 4; break;
    case 49: value = '.'; break;
    default: break;
    }
    if (value == 0)
        return 0;
    return send_input(app, &value, 1);
}

static char physical_character(uint32_t code, int shifted)
{
    static const struct { uint32_t code; char value; } letters[] = {
        { KEY_A, 'a' }, { KEY_B, 'b' }, { KEY_C, 'c' }, { KEY_D, 'd' }, { KEY_E, 'e' },
        { KEY_F, 'f' }, { KEY_G, 'g' }, { KEY_H, 'h' }, { KEY_I, 'i' }, { KEY_J, 'j' },
        { KEY_K, 'k' }, { KEY_L, 'l' }, { KEY_M, 'm' }, { KEY_N, 'n' }, { KEY_O, 'o' },
        { KEY_P, 'p' }, { KEY_Q, 'q' }, { KEY_R, 'r' }, { KEY_S, 's' }, { KEY_T, 't' },
        { KEY_U, 'u' }, { KEY_V, 'v' }, { KEY_W, 'w' }, { KEY_X, 'x' }, { KEY_Y, 'y' }, { KEY_Z, 'z' }
    };
    for (size_t index = 0; index < sizeof(letters) / sizeof(letters[0]); ++index)
        if (letters[index].code == code)
            return shifted ? (char)(letters[index].value - 'a' + 'A') : letters[index].value;
    if (code >= KEY_1 && code <= KEY_0)
        return (shifted ? "!@#$%^&*()" : "1234567890")[code - KEY_1];
    switch (code) {
    case KEY_SPACE: return ' ';
    case KEY_MINUS: return shifted ? '_' : '-';
    case KEY_EQUAL: return shifted ? '+' : '=';
    case KEY_LEFTBRACE: return shifted ? '{' : '[';
    case KEY_RIGHTBRACE: return shifted ? '}' : ']';
    case KEY_BACKSLASH: return shifted ? '|' : 92;
    case KEY_SEMICOLON: return shifted ? ':' : ';';
    case KEY_APOSTROPHE: return shifted ? '"' : 39;
    case KEY_GRAVE: return shifted ? '~' : 96;
    case KEY_COMMA: return shifted ? '<' : ',';
    case KEY_DOT: return shifted ? '>' : '.';
    case KEY_SLASH: return shifted ? '?' : '/';
    case KEY_ENTER: case KEY_KPENTER: return 13;
    case KEY_TAB: return 9;
    case KEY_BACKSPACE: return 127;
    case KEY_ESC: return 27;
    default: return 0;
    }
}

static int keyboard(struct application *app, const struct orca_surface_event *event)
{
    char value;
    if (event->code == KEY_LEFTSHIFT || event->code == KEY_RIGHTSHIFT) {
        app->physical_shift = event->value != ORCA_SURFACE_UP;
        return 0;
    }
    if (event->code == KEY_LEFTCTRL || event->code == KEY_RIGHTCTRL) {
        app->control = event->value != ORCA_SURFACE_UP;
        return 0;
    }
    if (event->value == ORCA_SURFACE_UP)
        return 0;
    if (event->code == KEY_LEFT)
        return send_input(app, "\033[D", 3);
    if (event->code == KEY_RIGHT)
        return send_input(app, "\033[C", 3);
    value = physical_character(event->code, app->physical_shift);
    if (app->control) {
        if (event->code == KEY_C)
            return app->terminal == NULL ? 0 : terminal_pty_interrupt(app->terminal);
        switch (event->code) {
        case KEY_D: value = 4; break;
        case KEY_L: value = 12; break;
        case KEY_U: value = 21; break;
        case KEY_W: value = 23; break;
        default: return 0;
        }
    }
    return value == 0 ? 0 : send_input(app, &value, 1);
}

static int event(struct application *app, const struct orca_surface_event *event)
{
    if (event->type == ORCA_SURFACE_CLOSE) {
        running = 0;
    } else if (event->type == ORCA_SURFACE_FOCUS || event->type == ORCA_SURFACE_LOCK) {
        orca_ui_cancel(&app->pointer);
        app->physical_shift = app->control = 0;
        if (event->type == ORCA_SURFACE_FOCUS)
            app->visible = event->value != 0;
        else if (event->value)
            app->visible = 0;
        app->dirty = 1;
    } else if (event->type == ORCA_SURFACE_KEY && app->visible) {
        app->dirty = 1;
        return keyboard(app, event);
    } else if ((event->type == ORCA_SURFACE_TOUCH || event->type == ORCA_SURFACE_POINTER) && app->visible) {
        app->dirty = 1;
        for (unsigned index = 0; index < 50; ++index) {
            struct orca_graphics_rect rectangle = key_rectangle(app, index);
            if (event->value == ORCA_SURFACE_DOWN)
                orca_ui_press(&app->pointer, index + 1, rectangle, event->x, event->y);
            if (event->value == ORCA_SURFACE_UP &&
                orca_ui_release(&app->pointer, index + 1, rectangle, event->x, event->y)) {
                orca_ui_cancel(&app->pointer);
                return activate(app, index);
            }
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    struct application app;
    struct sigaction action;
    const char *display = getenv("ORCA_DISPLAY");
    uint32_t columns, rows;
    int result;
    if (geteuid() == 0 || getuid() != geteuid() || getgid() != getegid()) {
        fputs("ORCA Terminal refuses root or mismatched process identities.\n", stderr);
        return 1;
    }
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: orca-terminal (requires ORCA_DISPLAY)");
        puts("Local same-user /bin/sh. ASCII only. No sandbox or remote access service.");
        return 0;
    }
    if (argc != 1 || display == NULL) {
        fputs("ORCA Terminal requires a native display session.\n", stderr);
        return 2;
    }
    memset(&app, 0, sizeof(app));
    memset(&action, 0, sizeof(action));
    action.sa_handler = stop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    result = orca_surface_connect(display, &app.surface);
    if (result == 0)
        result = orca_ui_init(&app.ui, orca_surface_graphics(app.surface));
    if (result == 0 && (app.ui.surface.width < 320 || app.ui.surface.height < 480))
        result = -ENOTSUP;
    if (result != 0)
        goto done;
    app.scale = app.ui.surface.width >= 600 ? 2 : 1;
    app.key_height = app.ui.surface.width / 12;
    if (app.key_height < 32)
        app.key_height = 32;
    if (app.key_height > 80)
        app.key_height = 80;
    {
        uint32_t maximum = (app.ui.surface.height - 64 - (48 + 8 * app.scale) -
                            4 * (8 * app.scale + 2) - 12) / 5 - 4;
        if (app.key_height > maximum)
            app.key_height = maximum;
    }
    app.key_width = (app.ui.surface.width - 24 - 9 * 4) / 10;
    app.keyboard_top = app.ui.surface.height - 64 - (app.key_height + 4) * 5;
    columns = (app.ui.surface.width - 24) / (6 * app.scale);
    rows = (app.keyboard_top - (48 + 8 * app.scale) - 12) / (8 * app.scale + 2);
    if (columns > TERMINAL_COLUMNS_MAX)
        columns = TERMINAL_COLUMNS_MAX;
    if (rows > TERMINAL_ROWS_MAX)
        rows = TERMINAL_ROWS_MAX;
    result = terminal_screen_init(&app.screen, columns, rows);
    if (result == 0)
        result = terminal_pty_open(columns, rows, &app.terminal);
    if (result != 0)
        goto done;
    app.visible = 1;
    app.status = "ASCII development terminal";
    result = render(&app);
    if (result == 0) {
        printf("ORCA_NATIVE_APP_READY id=org.orca.terminal surface=%u pid=%ld\n",
               orca_surface_id(app.surface), (long)getpid());
        fflush(stdout);
    }
    while (running && result == 0) {
        struct orca_surface_event next;
        struct terminal_exit child;
        unsigned char output[TERMINAL_OUTPUT_CHUNK];
        int received;
        if (app.terminal != NULL) {
            ssize_t count;
            result = terminal_pty_flush(app.terminal);
            count = terminal_pty_read(app.terminal, output, sizeof(output));
            if (count > 0) {
                if (result == 0)
                    result = terminal_screen_feed(&app.screen, output, (size_t)count);
                app.dirty = 1;
            } else if (count < 0 && count != -EAGAIN && count != -EWOULDBLOCK && count != -EINTR) {
                result = (int)count;
            }
            if (result == 0)
                result = terminal_pty_poll(app.terminal, &child);
            if (result == 0 && child.exited) {
                /* Drain a bounded tail. A background writer cannot postpone
                 * shell cleanup indefinitely after the session leader exits. */
                for (unsigned tail = 0; tail < 16; ++tail) {
                    count = terminal_pty_read(app.terminal, output, sizeof(output));
                    if (count <= 0)
                        break;
                    terminal_screen_feed(&app.screen, output, (size_t)count);
                }
                result = terminal_pty_close(app.terminal);
                if (result != -ETIMEDOUT)
                    app.terminal = NULL;
                app.status = "Shell exited. Close to return.";
                app.dirty = 1;
                printf("ORCA_NATIVE_TERMINAL_EXIT code=%d signal=%d\n", child.exit_code, child.signal_number);
                fflush(stdout);
            }
        }
        if (result != 0)
            break;
        if (app.dirty && app.visible)
            result = render(&app);
        if (result != 0)
            break;
        received = orca_surface_wait_event(app.surface, &next, 16);
        if (received < 0)
            result = received;
        else if (received == 1)
            result = event(&app, &next);
    }
done:
    if (app.terminal != NULL) {
        int error = terminal_pty_close(app.terminal);
        if (result == 0)
            result = error;
    }
    orca_surface_close(app.surface);
    if (result != 0)
        fprintf(stderr, "ORCA Terminal stopped errno=%d\n", -result);
    return result == 0 ? 0 : 1;
}
