// SPDX-License-Identifier: GPL-2.0-only
/* QEMU guest only. Both interfaces are on the same isolated hub. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static int transfer(const char *from, const char *to)
{
    const int loop = 0;
    const struct timeval timeout = { .tv_sec = 10 };
    struct sockaddr_in6 local = { .sin6_family = AF_INET6, .sin6_port = htons(48502) };
    struct sockaddr_in6 remote = local;
    char data[64];
    int tx = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    int rx = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    int result = 1;

    /* Never accept delivery through the local multicast loopback path. */
    remote.sin6_scope_id = if_nametoindex(from);
    if (tx < 0 || rx < 0 || !remote.sin6_scope_id ||
        inet_pton(AF_INET6, "ff02::1", &remote.sin6_addr) != 1 ||
        setsockopt(tx, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, &loop, sizeof(loop)) ||
        setsockopt(tx, SOL_SOCKET, SO_BINDTODEVICE, from, strlen(from) + 1) ||
        setsockopt(rx, SOL_SOCKET, SO_BINDTODEVICE, to, strlen(to) + 1) ||
        setsockopt(rx, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) ||
        bind(rx, (struct sockaddr *)&local, sizeof(local)) ||
        sendto(tx, from, strlen(from), 0, (struct sockaddr *)&remote, sizeof(remote)) < 0) {
        perror("virtio UDP setup or send");
        goto done;
    }
    ssize_t length = recv(rx, data, sizeof(data), 0);
    if (length < 0)
        perror("virtio UDP receive");
    else if ((size_t)length == strlen(from) && !memcmp(data, from, length))
        result = 0;

done:
    close(tx);
    close(rx);
    return result;
}

int main(void)
{
    return transfer("eth0", "eth1") || transfer("eth1", "eth0");
}
