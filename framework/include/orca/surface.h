#ifndef ORCA_SURFACE_H
#define ORCA_SURFACE_H

#include <orca/graphics.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ORCA_SURFACE_API_VERSION 1u

struct orca_surface;

enum orca_surface_event_type {
    ORCA_SURFACE_FOCUS = 1,
    ORCA_SURFACE_LOCK,
    ORCA_SURFACE_POINTER,
    ORCA_SURFACE_TOUCH,
    ORCA_SURFACE_KEY,
    ORCA_SURFACE_HOME,
    ORCA_SURFACE_CLIENT,
    ORCA_SURFACE_CLOSE
};

enum orca_surface_input_value {
    ORCA_SURFACE_UP = 0,
    ORCA_SURFACE_DOWN = 1,
    ORCA_SURFACE_MOTION = 2
};

/* Input coordinates are absolute canvas pixels. Input reaches only the visible
 * focused surface. Focus/lock use value 0 or 1. CLIENT reports an application's
 * surface_id and value 1 on connection, 0 on disconnection, to the System UI.
 * HOME is sent to the System UI after compositor navigation returns to it.
 */
struct orca_surface_event {
    uint32_t type;
    uint32_t serial;
    uint32_t surface_id;
    uint32_t flags;
    int32_t x;
    int32_t y;
    uint32_t code;
    int32_t value;
};

/* Each connection owns one fullscreen RGBA8 surface. The compositor allocates
 * and shares fixed-size storage. Only same-UID peers in a private socket
 * directory are accepted. This experimental protocol is local Linux IPC. Each
 * canvas is at most 4096 pixels per axis and 16 MiB. The server accepts at most
 * eight clients with a 64 MiB aggregate shared-buffer and frame-snapshot budget.
 * Same-UID peers remain mutually trusted. Application isolation is separate.
 * Functions return zero or a negative errno unless documented otherwise.
 * All calls on one handle, including drawing, require caller serialization.
 */
int orca_surface_connect(const char *socket_path, struct orca_surface **out);

/* Consumes socket_fd, including on failure. The compositor's --shell executable
 * receives its privileged socketpair endpoint through ORCA_SURFACE_FD. An
 * ordinary socket connection cannot acquire System UI privileges.
 */
int orca_surface_adopt(int socket_fd, struct orca_surface **out);

const struct orca_graphics_surface *orca_surface_graphics(struct orca_surface *surface);
uint32_t orca_surface_id(const struct orca_surface *surface);
int orca_surface_is_system(const struct orca_surface *surface);

/* Present waits until the compositor has copied the complete submitted buffer.
 * The caller may draw the next frame after success. No GPU synchronization or
 * presentation timing is implied. Channels above alpha reject the entire frame
 * and preserve the previous snapshot. Server/client crashes release connections
 * and mappings. A surviving client releases its mapping with surface_close.
 */
int orca_surface_present(struct orca_surface *surface);

/* Returns 1 for an event, 0 after timeout, or a negative errno. timeout_ms is
 * between 0 and 60000. Commands have a two-second transport deadline and retain
 * up to 64 pending events. Overflow or protocol failure disconnects the handle.
 */
int orca_surface_wait_event(struct orca_surface *surface,
                             struct orca_surface_event *event, int timeout_ms);

/* Session policy belongs to the inherited System UI channel. Applications
 * receive -EPERM for these operations. A first application frame becomes active
 * only while unlocked. Locking hides every application and focuses System UI.
 */
int orca_surface_set_locked(struct orca_surface *surface, int locked);
int orca_surface_activate(struct orca_surface *surface, uint32_t surface_id);
int orca_surface_home(struct orca_surface *surface);
void orca_surface_close(struct orca_surface *surface);

#ifdef __cplusplus
}
#endif
#endif
