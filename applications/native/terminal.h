#ifndef ORCA_NATIVE_TERMINAL_H
#define ORCA_NATIVE_TERMINAL_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define TERMINAL_COLUMNS_MAX 128u
#define TERMINAL_ROWS_MAX 64u
#define TERMINAL_OUTPUT_CHUNK 4096u
#define TERMINAL_INPUT_CHUNK 256u
#define TERMINAL_PENDING_MAX 1024u

/* Bounded development terminal. Printable ASCII and CR/LF/BS/TAB are rendered.
 * A small CSI subset supports cursor movement and erase. Color attributes are
 * ignored. OSC/DCS payloads and unsupported controls are discarded. There is
 * no Unicode, scrollback, clipboard, terminal-query response or full VT model.
 */
struct terminal_screen {
    uint32_t columns;
    uint32_t rows;
    uint32_t cursor_x;
    uint32_t cursor_y;
    uint32_t wrap_pending;
    char cells[TERMINAL_ROWS_MAX][TERMINAL_COLUMNS_MAX + 1];
    uint32_t escape;
    uint32_t escape_bytes;
    char parameters[32];
    size_t parameter_count;
    uint64_t generation;
};

int terminal_screen_init(struct terminal_screen *screen, unsigned columns, unsigned rows);
int terminal_screen_feed(struct terminal_screen *screen, const void *data, size_t size);
void terminal_screen_clear(struct terminal_screen *screen);

/* Local /bin/sh -i, same real/effective UID and GID, euid zero always rejected.
 * No command argument or environment-selected shell is accepted. The child
 * receives a small fixed environment, a new controlling PTY/session,
 * no_new_privs, a zero core limit and no inherited application descriptors.
 * This is not a sandbox. Shell commands retain the user's filesystem, network
 * and device permissions. Session escape and deliberate daemonization cannot
 * be contained by this application. No output or command text is logged.
 *
 * Calls require caller serialization. A successful poll observes without
 * reaping, preserving the session leader PID until close cleans its groups.
 * Close signals foreground and session groups discovered in at most 4096
 * /proc entries, closes the PTY and reaps the direct shell child. It has a
 * bounded wait. On -ETIMEDOUT the handle remains valid for another close call.
 * Other close returns consume the handle, including a reported scan failure.
 */
struct terminal_pty;
struct terminal_exit {
    int exited;
    int exit_code;
    int signal_number;
};

int terminal_pty_open(unsigned columns, unsigned rows, struct terminal_pty **out);
int terminal_pty_descriptor(const struct terminal_pty *terminal);
pid_t terminal_pty_child(const struct terminal_pty *terminal);
ssize_t terminal_pty_read(struct terminal_pty *terminal, void *data, size_t size);
int terminal_pty_send(struct terminal_pty *terminal, const void *data, size_t size);
int terminal_pty_flush(struct terminal_pty *terminal);
int terminal_pty_interrupt(struct terminal_pty *terminal);
int terminal_pty_poll(struct terminal_pty *terminal, struct terminal_exit *out);
int terminal_pty_close(struct terminal_pty *terminal);

#endif
