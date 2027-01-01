#include "terminal.h"

#include <errno.h>
#include <string.h>

static int valid(const struct terminal_screen *screen)
{
    return screen != NULL && screen->columns > 0 && screen->columns <= TERMINAL_COLUMNS_MAX &&
           screen->rows > 0 && screen->rows <= TERMINAL_ROWS_MAX &&
           screen->cursor_x < screen->columns && screen->cursor_y < screen->rows &&
           screen->wrap_pending <= 1 &&
           screen->escape <= 4 && screen->escape_bytes <= 1024 &&
           screen->parameter_count < sizeof(screen->parameters);
}

void terminal_screen_clear(struct terminal_screen *screen)
{
    if (screen == NULL || screen->columns == 0 || screen->columns > TERMINAL_COLUMNS_MAX ||
        screen->rows == 0 || screen->rows > TERMINAL_ROWS_MAX)
        return;
    for (unsigned row = 0; row < screen->rows; ++row) {
        memset(screen->cells[row], ' ', screen->columns);
        screen->cells[row][screen->columns] = 0;
    }
    screen->cursor_x = screen->cursor_y = 0;
    screen->wrap_pending = 0;
    screen->escape = screen->escape_bytes = 0;
    screen->parameter_count = 0;
    ++screen->generation;
}

int terminal_screen_init(struct terminal_screen *screen, unsigned columns, unsigned rows)
{
    if (screen == NULL || columns == 0 || columns > TERMINAL_COLUMNS_MAX ||
        rows == 0 || rows > TERMINAL_ROWS_MAX)
        return -EINVAL;
    memset(screen, 0, sizeof(*screen));
    screen->columns = columns;
    screen->rows = rows;
    terminal_screen_clear(screen);
    return 0;
}

static void line_feed(struct terminal_screen *screen)
{
    if (++screen->cursor_y == screen->rows) {
        for (unsigned row = 1; row < screen->rows; ++row)
            memcpy(screen->cells[row - 1], screen->cells[row], screen->columns + 1);
        memset(screen->cells[screen->rows - 1], ' ', screen->columns);
        screen->cursor_y = screen->rows - 1;
    }
}

static unsigned number(const char **value)
{
    unsigned result = 0;
    while (**value >= '0' && **value <= '9') {
        result = result * 10 + (unsigned)(**value - '0');
        ++*value;
        if (result > 999) {
            result = 999;
            while (**value >= '0' && **value <= '9')
                ++*value;
        }
    }
    return result;
}

static void csi(struct terminal_screen *screen, unsigned char final)
{
    const char *p = screen->parameters;
    unsigned first = number(&p), second = 0;
    if (*p == ';') {
        ++p;
        second = number(&p);
    }
    if (*p != 0)
        return;
    switch (final) {
    case 'A':
        first = first == 0 ? 1 : first;
        screen->cursor_y -= first > screen->cursor_y ? screen->cursor_y : first;
        break;
    case 'B':
        first = first == 0 ? 1 : first;
        screen->cursor_y += first >= screen->rows - screen->cursor_y ?
                            screen->rows - screen->cursor_y - 1 : first;
        break;
    case 'C':
        first = first == 0 ? 1 : first;
        screen->cursor_x += first >= screen->columns - screen->cursor_x ?
                            screen->columns - screen->cursor_x - 1 : first;
        break;
    case 'D':
        first = first == 0 ? 1 : first;
        screen->cursor_x -= first > screen->cursor_x ? screen->cursor_x : first;
        break;
    case 'H': case 'f':
        screen->cursor_y = first == 0 ? 0 : first > screen->rows ? screen->rows - 1 : first - 1;
        screen->cursor_x = second == 0 ? 0 : second > screen->columns ? screen->columns - 1 : second - 1;
        break;
    case 'J':
        if (first == 2 || first == 3)
            terminal_screen_clear(screen);
        break;
    case 'K':
        if (first == 0)
            memset(screen->cells[screen->cursor_y] + screen->cursor_x, ' ', screen->columns - screen->cursor_x);
        else if (first == 1)
            memset(screen->cells[screen->cursor_y], ' ', screen->cursor_x + 1);
        else if (first == 2)
            memset(screen->cells[screen->cursor_y], ' ', screen->columns);
        break;
    default: break;
    }
    if (final != 'm')
        screen->wrap_pending = 0;
}

static void feed_byte(struct terminal_screen *screen, unsigned char byte)
{
    if (screen->escape == 1) {
        screen->escape = byte == '[' ? 2u : (byte == ']' || byte == 'P') ? 3u : 0u;
        screen->escape_bytes = 0;
        screen->parameter_count = 0;
        return;
    }
    if (screen->escape == 3 || screen->escape == 4) {
        if (screen->escape_bytes < 1024)
            ++screen->escape_bytes;
        if (byte == 7 || (screen->escape == 4 && byte == 92))
            screen->escape = 0;
        else
            screen->escape = byte == 27 ? 4u : 3u;
        return;
    }
    if (screen->escape == 2) {
        if (byte >= 0x40 && byte <= 0x7e) {
            screen->parameters[screen->parameter_count] = 0;
            csi(screen, byte);
            screen->escape = 0;
        } else if (screen->parameter_count + 1 < sizeof(screen->parameters) && byte >= 0x20 && byte <= 0x3f) {
            screen->parameters[screen->parameter_count++] = (char)byte;
        } else {
            screen->escape = 0;
        }
        return;
    }
    if (byte == 27) {
        screen->escape = 1;
    } else if (byte == 13) {
        screen->cursor_x = 0;
        screen->wrap_pending = 0;
    } else if (byte == 10) {
        line_feed(screen);
        screen->wrap_pending = 0;
    } else if (byte == 8) {
        if (screen->cursor_x > 0)
            --screen->cursor_x;
        screen->wrap_pending = 0;
    } else if (byte == 9) {
        unsigned next = (screen->cursor_x / 8 + 1) * 8;
        screen->cursor_x = next >= screen->columns ? screen->columns - 1 : next;
        screen->wrap_pending = 0;
    } else if (byte >= 32 && byte != 127) {
        if (screen->wrap_pending) {
            screen->cursor_x = 0;
            line_feed(screen);
            screen->wrap_pending = 0;
        }
        screen->cells[screen->cursor_y][screen->cursor_x] = byte <= 126 ? (char)byte : '?';
        if (screen->cursor_x + 1 == screen->columns)
            screen->wrap_pending = 1;
        else
            ++screen->cursor_x;
    }
}

int terminal_screen_feed(struct terminal_screen *screen, const void *data, size_t size)
{
    const unsigned char *bytes = data;
    if (!valid(screen) || (data == NULL && size != 0))
        return -EINVAL;
    if (size > TERMINAL_OUTPUT_CHUNK)
        return -E2BIG;
    for (size_t i = 0; i < size; ++i)
        feed_byte(screen, bytes[i]);
    if (size > 0)
        ++screen->generation;
    return 0;
}
