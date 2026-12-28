// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/android/binderfs.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

#define DEVICE "/run/binder/orca-test"
#define ARENA_SIZE (128 * 1024)

/* Each Binder command is a 32-bit opcode immediately followed by its payload. */
static int send_command(int fd, uint32_t cmd, const void *data, size_t size)
{
    unsigned char buffer[sizeof(cmd) + sizeof(struct binder_transaction_data)];
    struct binder_write_read io = {
        .write_buffer = (uintptr_t)buffer, .write_size = sizeof(cmd) + size,
    };
    if (size > sizeof(buffer) - sizeof(cmd))
        return 1;
    memcpy(buffer, &cmd, sizeof(cmd));
    if (size)
        memcpy(buffer + sizeof(cmd), data, size);
    if (ioctl(fd, BINDER_WRITE_READ, &io) || io.write_consumed != io.write_size) {
        perror("binder write");
        return 1;
    }
    return 0;
}

static int send_word(int fd, uint32_t cmd, uint32_t value)
{
    struct binder_transaction_data tx = {
        .target.handle = 0, .code = 1, .data_size = sizeof(value),
        .data.ptr.buffer = (uintptr_t)&value,
    };
    return send_command(fd, cmd, &tx, sizeof(tx));
}

static int receive_word(int fd, void *arena, uint32_t expected, uint32_t value)
{
    for (int attempt = 0; attempt < 1000; attempt++) {
        unsigned char buffer[512];
        struct binder_write_read io = {
            .read_buffer = (uintptr_t)buffer, .read_size = sizeof(buffer),
        };
        if (ioctl(fd, BINDER_WRITE_READ, &io)) {
            if (errno == EAGAIN || errno == EINTR) {
                usleep(10000);
                continue;
            }
            perror("binder read");
            return 1;
        }
        size_t offset = 0;
        while (offset < io.read_consumed) {
            uint32_t cmd;
            struct binder_transaction_data tx;
            if (io.read_consumed - offset < sizeof(cmd))
                return 1;
            memcpy(&cmd, buffer + offset, sizeof(cmd));
            offset += sizeof(cmd);
            if (cmd == BR_NOOP || cmd == BR_TRANSACTION_COMPLETE || cmd == BR_OK)
                continue;
            if (cmd != expected || io.read_consumed - offset < sizeof(tx)) {
                fprintf(stderr, "unexpected binder command %x\n", cmd);
                return 1;
            }
            memcpy(&tx, buffer + offset, sizeof(tx));
            binder_uintptr_t ptr = tx.data.ptr.buffer;
            if (tx.data_size != sizeof(value) || tx.offsets_size || (tx.flags & TF_STATUS_CODE) ||
                ptr < (uintptr_t)arena || ptr - (uintptr_t)arena > ARENA_SIZE - sizeof(value) ||
                memcmp((void *)ptr, &value, sizeof(value)))
                return 1;
            return send_command(fd, BC_FREE_BUFFER, &ptr, sizeof(ptr));
        }
    }
    fprintf(stderr, "binder receive timeout\n");
    return 1;
}

static int exchange(int fd)
{
    int zero = 0, status;
    void *arena = mmap(NULL, ARENA_SIZE, PROT_READ, MAP_PRIVATE, fd, 0);
    if (arena == MAP_FAILED || ioctl(fd, BINDER_SET_CONTEXT_MGR, &zero) ||
        send_command(fd, BC_ENTER_LOOPER, NULL, 0)) {
        perror("private binder service");
        return 1;
    }
    pid_t client = fork();
    if (client == 0) {
        close(fd);
        int peer = open(DEVICE, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        void *reply = mmap(NULL, ARENA_SIZE, PROT_READ, MAP_PRIVATE, peer, 0);
        _exit(peer < 0 || reply == MAP_FAILED || send_word(peer, BC_TRANSACTION, 41) ||
              receive_word(peer, reply, BR_REPLY, 42));
    }
    if (client < 0 || receive_word(fd, arena, BR_TRANSACTION, 41) || send_word(fd, BC_REPLY, 42) ||
        waitpid(client, &status, 0) != client || !WIFEXITED(status))
        return 1;
    return WEXITSTATUS(status);
}

static int check_binder(void)
{
    struct binderfs_device dev = { .name = "orca-test" };
    struct binder_version version = {0};
    struct stat info;

    if (getpid() != 1 || mount(NULL, "/", NULL, MS_PRIVATE | MS_REC, NULL) ||
        mount("binder", "/run/binder", "binder", MS_NOEXEC | MS_NOSUID, NULL)) {
        perror("mount private binderfs");
        return 1;
    }
    int control = open("/run/binder/binder-control", O_RDWR | O_CLOEXEC);
    if (control < 0 || ioctl(control, BINDER_CTL_ADD, &dev)) {
        perror("BINDER_CTL_ADD");
        return 1;
    }
    close(control);
    int fd = open(DEVICE, O_RDWR | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0 || fstat(fd, &info) || !S_ISCHR(info.st_mode) || major(info.st_rdev) != dev.major ||
        minor(info.st_rdev) != dev.minor || ioctl(fd, BINDER_VERSION, &version)) {
        perror("binder device or version");
        return 1;
    }
    return version.protocol_version != BINDER_CURRENT_PROTOCOL_VERSION || exchange(fd);
}

int main(void)
{
    int status;
    if (unshare(CLONE_NEWNS | CLONE_NEWIPC | CLONE_NEWPID | CLONE_NEWNET)) {
        perror("unshare");
        return 1;
    }
    pid_t pid = fork();
    if (pid == 0)
        _exit(check_binder());
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status))
        return 1;
    return WEXITSTATUS(status);
}
