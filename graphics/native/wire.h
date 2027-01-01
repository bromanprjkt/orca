#ifndef ORCA_NATIVE_WIRE_H
#define ORCA_NATIVE_WIRE_H

#include <stdint.h>
#include <orca/surface.h>

#define ORCA_IPC_MAGIC UINT32_C(0x4f524341)
#define ORCA_IPC_VERSION 1u
#define ORCA_IPC_MAX_DIMENSION 4096u
#define ORCA_IPC_MAX_BYTES (16u * 1024u * 1024u)
#define ORCA_IPC_MAX_CLIENTS 8
#define ORCA_IPC_MEMORY_BUDGET (64u * 1024u * 1024u)

enum orca_ipc_opcode {
    ORCA_IPC_CONFIG = 1,
    ORCA_IPC_REPLY,
    ORCA_IPC_EVENT,
    ORCA_IPC_PRESENT = 10,
    ORCA_IPC_LOCK,
    ORCA_IPC_ACTIVATE,
    ORCA_IPC_HOME
};

struct orca_ipc_message {
    uint32_t magic;
    uint32_t version;
    uint32_t opcode;
    uint32_t serial;
    uint32_t data[8];
};

#ifdef __cplusplus
static_assert(sizeof(struct orca_ipc_message) == 48, "fixed IPC message size");
static_assert(sizeof(struct orca_surface_event) == 32, "fixed input event size");

#else
_Static_assert(sizeof(struct orca_ipc_message) == 48, "fixed IPC message size");
_Static_assert(sizeof(struct orca_surface_event) == 32, "fixed input event size");
#endif

#define ORCA_PRIVATE __attribute__((visibility("hidden")))
#ifdef __cplusplus
extern "C" {
#endif

ORCA_PRIVATE int orca_ipc_send(int socket_fd, const struct orca_ipc_message *message, int descriptor);
ORCA_PRIVATE int orca_ipc_receive(int socket_fd, struct orca_ipc_message *message, int *descriptor);
ORCA_PRIVATE int orca_ipc_wait(int socket_fd, short events, int timeout_ms);
ORCA_PRIVATE int orca_ipc_private_path(const char *path);
ORCA_PRIVATE int64_t orca_ipc_milliseconds(void);

#ifdef __cplusplus
}
#endif

#endif
