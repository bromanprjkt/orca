#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "wire.h"
#include "resources.hpp"

#include <array>
#include <new>

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

struct orca_surface {
    orca::unique_fd socket_fd;
    uint32_t id = 0;
    uint32_t system = 0;
    uint32_t serial = 0;
    struct orca_graphics_surface graphics{};
    orca::mapped_region pixels;
    std::array<orca_surface_event, 64> pending{};
    unsigned int head = 0;
    unsigned int count = 0;
};

static int disconnect(struct orca_surface *surface, int error)
{
    surface->socket_fd.reset();
    return error;
}

static int queue_event(struct orca_surface *surface, const struct orca_surface_event *event)
{
    if (surface->count == surface->pending.size())
        return disconnect(surface, -EOVERFLOW);
    surface->pending[(surface->head + surface->count) % surface->pending.size()] = *event;
    ++surface->count;
    return 0;
}

static int receive_packet(struct orca_surface *surface, struct orca_ipc_message *packet, int timeout_ms)
{
    int descriptor, result = orca_ipc_wait(surface->socket_fd.get(), POLLIN, timeout_ms);

    if (result <= 0)
        return result == 0 ? -ETIMEDOUT : disconnect(surface, result);
    result = orca_ipc_receive(surface->socket_fd.get(), packet, &descriptor);
    if (descriptor >= 0) {
        close(descriptor);
        result = -EPROTO;
    }
    return result < 0 ? disconnect(surface, result) : 0;
}

static int roundtrip(struct orca_surface *surface, uint32_t opcode, uint32_t argument)
{
    struct orca_ipc_message request = { .magic = ORCA_IPC_MAGIC, .version = ORCA_IPC_VERSION,
                                      .opcode = opcode, .serial = 0, .data = {} };
    int64_t deadline = orca_ipc_milliseconds() + 2000;
    int result;

    if (surface == nullptr || surface->socket_fd.get() < 0)
        return -ENOTCONN;
    if (++surface->serial == 0)
        return disconnect(surface, -EOVERFLOW);
    request.serial = surface->serial;
    request.data[0] = argument;
    result = orca_ipc_send(surface->socket_fd.get(), &request, -1);
    if (result != 0)
        return disconnect(surface, result);
    for (;;) {
        struct orca_ipc_message reply;
        int64_t remaining = deadline - orca_ipc_milliseconds();

        if (remaining <= 0)
            return disconnect(surface, -ETIMEDOUT);
        result = receive_packet(surface, &reply, (int)remaining);
        if (result != 0)
            return disconnect(surface, result);
        if (reply.opcode == ORCA_IPC_REPLY && reply.serial == request.serial)
            return (int32_t)reply.data[0];
        if (reply.opcode == ORCA_IPC_EVENT && reply.serial == 0) {
            struct orca_surface_event event;

            memcpy(&event, reply.data, sizeof(event));
            if (event.type < ORCA_SURFACE_FOCUS || event.type > ORCA_SURFACE_CLOSE || event.flags != 0)
                return disconnect(surface, -EPROTO);
            result = queue_event(surface, &event);
            if (result != 0)
                return result;
        } else {
            return disconnect(surface, -EPROTO);
        }
    }
}

int orca_surface_adopt(int socket_fd, struct orca_surface **out)
{
    orca::unique_fd connection(socket_fd);
    struct orca_ipc_message config;
    struct ucred peer;
    struct stat status;
    socklen_t length = sizeof(peer);
    int type;

    if (out == nullptr)
        return -EINVAL;
    *out = nullptr;
    if (socket_fd < 0)
        return -EINVAL;
    if (getsockopt(socket_fd, SOL_SOCKET, SO_PEERCRED, &peer, &length) < 0)
        return -errno;
    length = sizeof(type);
    if (peer.uid != geteuid() ||
        getsockopt(socket_fd, SOL_SOCKET, SO_TYPE, &type, &length) < 0 || type != SOCK_SEQPACKET)
        return -EACCES;
    if (fcntl(socket_fd, F_SETFD, FD_CLOEXEC) < 0)
        return -errno;
    int result = orca_ipc_wait(socket_fd, POLLIN, 2000);
    if (result <= 0)
        return result == 0 ? -ETIMEDOUT : result;
    int received = -1;
    result = orca_ipc_receive(socket_fd, &config, &received);
    orca::unique_fd backing(received);
    if (result != 0)
        return result;
    int seals = received < 0 ? -1 : fcntl(received, F_GET_SEALS);
    size_t bytes = (size_t)config.data[1] * config.data[2] * 4;
    if (config.opcode != ORCA_IPC_CONFIG || config.serial != 0 || received < 0 ||
        config.data[0] == 0 || config.data[1] == 0 || config.data[2] == 0 ||
        config.data[1] > ORCA_IPC_MAX_DIMENSION || config.data[2] > ORCA_IPC_MAX_DIMENSION ||
        bytes > ORCA_IPC_MAX_BYTES || config.data[3] != config.data[1] * 4 ||
        config.data[4] != bytes || config.data[5] > 1 || config.data[6] > 1 || config.data[7] > 1 ||
        fstat(received, &status) < 0 || !S_ISREG(status.st_mode) ||
        status.st_size != (off_t)bytes ||
        seals < 0 || (seals & (F_SEAL_SEAL | F_SEAL_GROW | F_SEAL_SHRINK)) !=
        (F_SEAL_SEAL | F_SEAL_GROW | F_SEAL_SHRINK))
        return -EPROTO;
    std::unique_ptr<orca_surface> surface(new (std::nothrow) orca_surface{});
    if (!surface)
        return -ENOMEM;
    surface->pixels = orca::mapped_region(
        mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, received, 0), bytes);
    if (!surface->pixels.valid())
        return -errno;
    surface->socket_fd = std::move(connection);
    surface->id = config.data[0];
    surface->system = config.data[5];
    result = orca_graphics_surface_init(&surface->graphics, surface->pixels.data(), bytes,
                                        config.data[1], config.data[2], config.data[3]);
    if (result != 0)
        return result;
    surface->pending[0].type = ORCA_SURFACE_LOCK;
    surface->pending[0].surface_id = surface->id;
    surface->pending[0].value = (int32_t)config.data[6];
    surface->pending[1].type = ORCA_SURFACE_FOCUS;
    surface->pending[1].surface_id = surface->id;
    surface->pending[1].value = (int32_t)config.data[7];
    surface->count = 2;
    *out = surface.release();
    return 0;
}

int orca_surface_connect(const char *socket_path, struct orca_surface **out)
{
    struct sockaddr_un address{};
    address.sun_family = AF_UNIX;
    struct stat status;
    int result;

    if (out == nullptr)
        return -EINVAL;
    *out = nullptr;
    result = orca_ipc_private_path(socket_path);
    if (result != 0)
        return result;
    if (lstat(socket_path, &status) < 0)
        return -errno;
    if (!S_ISSOCK(status.st_mode) || status.st_uid != geteuid() || status.st_mode & 0077)
        return -EACCES;
    orca::unique_fd descriptor(socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (descriptor.get() < 0)
        return -errno;
    memcpy(address.sun_path, socket_path, strlen(socket_path) + 1);
    if (connect(descriptor.get(), (struct sockaddr *)&address, sizeof(address)) < 0)
        return -errno;
    return orca_surface_adopt(descriptor.release(), out);
}

const struct orca_graphics_surface *orca_surface_graphics(struct orca_surface *surface)
{
    return surface == nullptr ? nullptr : &surface->graphics;
}

uint32_t orca_surface_id(const struct orca_surface *surface)
{
    return surface == nullptr ? 0 : surface->id;
}

int orca_surface_is_system(const struct orca_surface *surface)
{
    return surface != nullptr && surface->system;
}

int orca_surface_present(struct orca_surface *surface)
{
    return roundtrip(surface, ORCA_IPC_PRESENT, 0);
}

int orca_surface_set_locked(struct orca_surface *surface, int locked)
{
    if (locked != 0 && locked != 1)
        return -EINVAL;
    return roundtrip(surface, ORCA_IPC_LOCK, (uint32_t)locked);
}

int orca_surface_activate(struct orca_surface *surface, uint32_t surface_id)
{
    return roundtrip(surface, ORCA_IPC_ACTIVATE, surface_id);
}

int orca_surface_home(struct orca_surface *surface)
{
    return roundtrip(surface, ORCA_IPC_HOME, 0);
}

int orca_surface_wait_event(struct orca_surface *surface, struct orca_surface_event *event, int timeout_ms)
{
    struct orca_ipc_message packet;
    int result;

    if (surface == nullptr || event == nullptr || timeout_ms < 0 || timeout_ms > 60000)
        return -EINVAL;
    if (surface->socket_fd.get() < 0)
        return -ENOTCONN;
    if (surface->count != 0) {
        *event = surface->pending[surface->head];
        surface->head = (surface->head + 1) % surface->pending.size();
        --surface->count;
        return 1;
    }
    result = receive_packet(surface, &packet, timeout_ms);
    if (result == -ETIMEDOUT)
        return 0;
    if (result != 0)
        return result;
    if (packet.opcode != ORCA_IPC_EVENT || packet.serial != 0)
        return disconnect(surface, -EPROTO);
    memcpy(event, packet.data, sizeof(*event));
    if (event->type < ORCA_SURFACE_FOCUS || event->type > ORCA_SURFACE_CLOSE || event->flags != 0)
        return disconnect(surface, -EPROTO);
    return 1;
}

void orca_surface_close(struct orca_surface *surface)
{
    delete surface;
}
