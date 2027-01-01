#ifndef ORCA_RUNTIME_PLATFORM_H
#define ORCA_RUNTIME_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

struct orca_runtime_file_info {
    uint32_t owner;
    uint32_t mode;
    int64_t size;
};

struct orca_runtime_child {
    int directory;
    int executable;
    int error_write;
    int descriptors[4];
    char *const *argv;
    char *const *envp;
};

int orca_runtime_file_info(int descriptor, struct orca_runtime_file_info *out);
int orca_runtime_open_file(int directory, const char *name);
int orca_runtime_open_null(void);
int orca_runtime_duplicate(int descriptor);
int orca_runtime_check_source(int descriptor, int output, int socket_only);
int orca_runtime_pipe(int descriptors[2]);
int orca_runtime_check_sigchld(void);
intptr_t orca_runtime_read(int descriptor, void *buffer, size_t size);
intptr_t orca_runtime_read_magic(int descriptor, void *buffer, size_t size);
int orca_runtime_fork_exec(const struct orca_runtime_child *child);
int orca_runtime_pidfd_open(int pid);
int orca_runtime_valid_signal(int number);
int orca_runtime_signal(int pidfd, int number);
int orca_runtime_reap(int pid, int *exit_code, int *term_signal);
int orca_runtime_descriptor_ready(int descriptor, unsigned timeout_ms);
void orca_runtime_kill_and_reap(int pid);

#endif
