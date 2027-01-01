#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "wire.h"
#include "resources.hpp"

#include <errno.h>
#include <poll.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

int64_t orca_ipc_milliseconds(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
        return 0;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int orca_ipc_wait(int socket_fd, short events, int timeout_ms)
{
    struct pollfd descriptor = { .fd = socket_fd, .events = events, .revents = 0 };
    int64_t deadline = orca_ipc_milliseconds() + timeout_ms;
    int result;

    do {
        int64_t remaining = deadline - orca_ipc_milliseconds();
        result = poll(&descriptor, 1, remaining > 0 ? (int)remaining : 0);
    } while (result < 0 && errno == EINTR);
    if (result < 0)
        return -errno;
    if (result == 0)
        return 0;
    if (descriptor.revents & events)
        return 1;
    return -ECONNRESET;
}

int orca_ipc_send(int socket_fd, const struct orca_ipc_message *message, int descriptor)
{
    struct iovec vector = { .iov_base = const_cast<orca_ipc_message *>(message), .iov_len = sizeof(*message) };
    union {
        struct cmsghdr alignment;
        char bytes[CMSG_SPACE(sizeof(int))];
    } control;
    struct msghdr packet{};
    packet.msg_iov = &vector;
    packet.msg_iovlen = 1;
    ssize_t count;

    memset(&control, 0, sizeof(control));
    if (descriptor >= 0) {
        struct cmsghdr *header;

        packet.msg_control = control.bytes;
        packet.msg_controllen = sizeof(control.bytes);
        header = CMSG_FIRSTHDR(&packet);
        header->cmsg_level = SOL_SOCKET;
        header->cmsg_type = SCM_RIGHTS;
        header->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(header), &descriptor, sizeof(descriptor));
    }
    do {
        count = sendmsg(socket_fd, &packet, MSG_NOSIGNAL | MSG_DONTWAIT);
    } while (count < 0 && errno == EINTR);
    if (count < 0)
        return -errno;
    return count == (ssize_t)sizeof(*message) ? 0 : -EPROTO;
}

int orca_ipc_receive(int socket_fd, struct orca_ipc_message *message, int *descriptor)
{
    struct iovec vector = { .iov_base = message, .iov_len = sizeof(*message) };
    union {
        struct cmsghdr alignment;
        char bytes[CMSG_SPACE(4 * sizeof(int))];
    } control;
    struct msghdr packet{};
    packet.msg_iov = &vector;
    packet.msg_iovlen = 1;
    packet.msg_control = control.bytes;
    packet.msg_controllen = sizeof(control.bytes);
    struct cmsghdr *header;
    ssize_t count;
    orca::unique_fd received;
    int invalid = 0;

    *descriptor = -1;
    memset(&control, 0, sizeof(control));
    do {
        count = recvmsg(socket_fd, &packet, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
    } while (count < 0 && errno == EINTR);
    if (count < 0)
        return -errno;
    for (header = CMSG_FIRSTHDR(&packet); header != nullptr; header = CMSG_NXTHDR(&packet, header)) {
        size_t length, index;

        if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS ||
            header->cmsg_len < CMSG_LEN(0)) {
            invalid = 1;
            continue;
        }
        length = header->cmsg_len - CMSG_LEN(0);
        if (length % sizeof(int) != 0)
            invalid = 1;
        for (index = 0; index + sizeof(int) <= length; index += sizeof(int)) {
            int current;

            memcpy(&current, (char *)CMSG_DATA(header) + index, sizeof(current));
            orca::unique_fd incoming(current);
            if (received.get() >= 0)
                invalid = 1;
            else
                received = std::move(incoming);
        }
    }
    if (count != (ssize_t)sizeof(*message) ||
        packet.msg_flags & (MSG_TRUNC | MSG_CTRUNC) || invalid ||
        message->magic != ORCA_IPC_MAGIC || message->version != ORCA_IPC_VERSION) {
        return count == 0 ? -ECONNRESET : -EPROTO;
    }
    *descriptor = received.release();
    return 0;
}

int orca_ipc_private_path(const char *path)
{
    char parent[sizeof(((struct sockaddr_un *)0)->sun_path)];
    const char *slash;
    struct stat status;
    size_t length;

    if (path == nullptr || path[0] != '/')
        return -EINVAL;
    length = strlen(path);
    if (length >= sizeof(parent) || length < 2)
        return -ENAMETOOLONG;
    slash = strrchr(path, '/');
    if (slash[1] == '\0')
        return -EINVAL;
    length = (size_t)(slash - path);
    memcpy(parent, path, length);
    parent[length == 0 ? 1 : length] = '\0';
    if (length == 0)
        parent[0] = '/';
    if (lstat(parent, &status) < 0)
        return -errno;
    if (!S_ISDIR(status.st_mode) || status.st_uid != geteuid() || status.st_mode & 0077)
        return -EACCES;
    return 0;
}
