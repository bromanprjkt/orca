#ifndef ORCA_APPLICATION_H
#define ORCA_APPLICATION_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ORCA_APPLICATION_API_VERSION 1u
#define ORCA_APPLICATION_MAX_ARGUMENTS 16u
#define ORCA_APPLICATION_MAX_ENVIRONMENT 8u
#define ORCA_APPLICATION_MAX_STRING 256u

enum orca_application_flag {
    /* Explicit opt-in for trusted lab images. Root apps have host authority. */
    ORCA_APPLICATION_LAB_ALLOW_ROOT = 1u << 0
};

enum orca_application_state {
    ORCA_APPLICATION_RUNNING,
    ORCA_APPLICATION_EXITED,
    ORCA_APPLICATION_SIGNALED
};

struct orca_application_metadata {
    uint32_t api_version;
    char id[64];
    char name[64];
    char executable[64];
};

struct orca_application_options {
    uint32_t api_version;
    uint32_t flags;
    /* argv[0] is the manifest executable. These are the following arguments. */
    size_t argument_count;
    const char *const *arguments;
    /* Only LANG, LC_ALL, TZ, TERM and ORCA_DISPLAY may be supplied. */
    size_t environment_count;
    const char *const *environment;
    /* -1 selects /dev/null. Sources stay owned by the caller. */
    int stdin_fd;
    int stdout_fd;
    int stderr_fd;
    /* Optional connected socket, mapped to fd 3 with ORCA_UI_FD=3. */
    int ipc_fd;
};

struct orca_application_result {
    uint32_t api_version;
    uint32_t state;
    int32_t exit_code;
    int32_t term_signal;
};

struct orca_application_process;

/* directory_fd designates a trusted app bundle, owned by root or the caller,
 * without group/other write permission. application.conf is a regular file of
 * at most 1024 bytes, containing exactly id=, name= and executable= lines.
 * IDs use lowercase ASCII letters, digits, dots and hyphens. Names use printable
 * ASCII. The executable is one filename, opened without following symlinks.
 * Metadata and binary must have the same trusted ownership and safe modes.
 * All calls return zero or a negative errno. Failed reads leave out untouched.
 */
int orca_application_read_metadata(int directory_fd, struct orca_application_metadata *out);

/* Launches an ELF in its bundle working directory, using execveat and literal
 * arguments. A NULL options value selects empty arguments/environment and null
 * stdio. The child receives PATH=/usr/bin:/bin, LANG=C, its application ID and
 * optional caller-supplied allowlisted values. No parent environment is copied.
 * Only descriptors 0..2 and optional IPC descriptor 3 survive exec. The child
 * gets no_new_privs, reset signal dispositions/mask, a new session, umask 077,
 * and limits for address space (256 MiB), CPU (30 s), files (16 MiB), descriptors
 * (32) and core dumps (0). Existing tighter limits are preserved. RLIMIT_NPROC
 * is inherited unchanged because it counts tasks across the shared UID.
 * Requires Linux execveat, close_range and pidfd support. Success returns a
 * supervised child without a reported setup/exec error. An asynchronous
 * early child death may also close the setup pipe. Use poll/wait to determine
 * early termination. Success does not prove application initialization.
 *
 * This experimental supervisor preserves UID/GID and filesystem/network access.
 * It provides no namespace, seccomp or per-app identity isolation. Launchers
 * with differing real/effective IDs are rejected. Root requires the lab flag.
 * Callers serialize access to a handle and own child reaping exclusively.
 * Do not use SIGCHLD=SIG_IGN or SA_NOCLDWAIT. No installation API is provided.
 */
int orca_application_launch(int directory_fd, const struct orca_application_options *options,
                             struct orca_application_process **out);
int orca_application_poll(struct orca_application_process *process,
                           struct orca_application_result *out);
/* timeout_ms is at most 5000. Timeout returns -ETIMEDOUT and keeps ownership. */
int orca_application_wait(struct orca_application_process *process, unsigned timeout_ms,
                           struct orca_application_result *out);
/* Signals the supervised process through its pidfd. */
int orca_application_signal(struct orca_application_process *process, int signal_number);
/* TERM, then KILL after the grace interval. Reaps the supervised child. */
int orca_application_terminate(struct orca_application_process *process, unsigned grace_ms,
                                struct orca_application_result *out);
/* Releases an exited/reaped handle. Returns -EBUSY while its child runs. */
int orca_application_destroy(struct orca_application_process *process);

#ifdef __cplusplus
}
#endif
#endif
