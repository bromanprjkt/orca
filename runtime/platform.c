#define _GNU_SOURCE
#include "platform.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

_Static_assert(sizeof(struct orca_runtime_file_info) == 16, "runtime file info ABI");
_Static_assert(sizeof(struct orca_runtime_child) == 48, "runtime child ABI");

/* This file adapts libc layouts and Linux constants. Policy, parsing and
 * ownership live in application.rs. The fork child never re-enters Rust. */
int orca_runtime_file_info(int descriptor, struct orca_runtime_file_info *out)
{
    struct stat info;
    if (fstat(descriptor, &info) < 0) return -errno;
    out->owner = info.st_uid;
    out->mode = info.st_mode;
    out->size = info.st_size;
    return 0;
}

int orca_runtime_open_file(int directory, const char *name)
{
    int result = openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    return result < 0 ? -errno : result;
}

int orca_runtime_open_null(void)
{
    int result = open("/dev/null", O_RDWR | O_CLOEXEC);
    return result < 0 ? -errno : result;
}

int orca_runtime_duplicate(int descriptor)
{
    int result = fcntl(descriptor, F_DUPFD_CLOEXEC, 10);
    return result < 0 ? -errno : result;
}

int orca_runtime_check_source(int descriptor, int output, int socket_only)
{
    struct stat info;
    int flags = fcntl(descriptor, F_GETFL);
    if (flags < 0) return -errno;
    if (flags & O_PATH) return -EBADF;
    if ((!output && (flags & O_ACCMODE) == O_WRONLY)
        || (output && (flags & O_ACCMODE) == O_RDONLY)) return -EBADF;
    if (socket_only) {
        struct sockaddr_storage peer;
        socklen_t length = sizeof(peer);
        if (fstat(descriptor, &info) < 0) return -errno;
        if (!S_ISSOCK(info.st_mode)) return -ENOTSOCK;
        if (getpeername(descriptor, (struct sockaddr *)&peer, &length) < 0) return -errno;
    }
    return 0;
}

int orca_runtime_pipe(int descriptors[2])
{
    return pipe2(descriptors, O_CLOEXEC) < 0 ? -errno : 0;
}

int orca_runtime_check_sigchld(void)
{
    struct sigaction action;
    if (sigaction(SIGCHLD, NULL, &action) < 0) return -errno;
    return action.sa_handler == SIG_IGN || (action.sa_flags & SA_NOCLDWAIT) ? -EINVAL : 0;
}

intptr_t orca_runtime_read(int descriptor, void *buffer, size_t size)
{
    ssize_t result;
    do { result = read(descriptor, buffer, size); } while (result < 0 && errno == EINTR);
    return result < 0 ? -errno : result;
}

intptr_t orca_runtime_read_magic(int descriptor, void *buffer, size_t size)
{
    ssize_t result;
    do { result = pread(descriptor, buffer, size, 0); } while (result < 0 && errno == EINTR);
    return result < 0 ? -errno : result;
}

static _Noreturn void child_error(int descriptor, int error)
{
    const char *data = (const char *)&error;
    size_t remaining = sizeof(error);
    while (remaining) {
        ssize_t sent = write(descriptor, data, remaining);
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) break;
        remaining -= (size_t)sent;
        data += sent;
    }
    _exit(127);
}

static int limit_resource(int resource, rlim_t maximum)
{
    struct rlimit limit;
    if (getrlimit(resource, &limit) < 0) return -errno;
    if (limit.rlim_cur > maximum) limit.rlim_cur = maximum;
    if (limit.rlim_max > maximum) limit.rlim_max = maximum;
    if (setrlimit(resource, &limit) < 0) return -errno;
    return 0;
}

static _Noreturn void child_launch(const struct orca_runtime_child *data)
{
    static const struct { int resource; rlim_t maximum; } limits[] = {
        {RLIMIT_AS, 256u * 1024 * 1024}, {RLIMIT_CPU, 30}, {RLIMIT_FSIZE, 16u * 1024 * 1024},
        {RLIMIT_NOFILE, 32}, {RLIMIT_CORE, 0}
    };
    /* RLIMIT_NPROC counts tasks across the UID and remains inherited. */
    struct sigaction disposition;
    sigset_t mask;
    size_t i;
    int error_write = data->error_write, result;

    memset(&disposition, 0, sizeof(disposition));
    disposition.sa_handler = SIG_DFL;
    sigemptyset(&disposition.sa_mask);
    for (i = 1; i < NSIG; ++i) {
        if (i == SIGKILL || i == SIGSTOP) continue;
        if (sigaction((int)i, &disposition, NULL) < 0 && errno != EINVAL) child_error(error_write, errno);
    }
    sigemptyset(&mask);
    if (sigprocmask(SIG_SETMASK, &mask, NULL) < 0 || setsid() < 0
        || fchdir(data->directory) < 0 || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0)
        child_error(error_write, errno);
    umask(077);
    for (i = 0; i < 3; ++i)
        if (dup2(data->descriptors[i], (int)i) < 0) child_error(error_write, errno);
    if (data->descriptors[3] >= 0) {
        if (dup2(data->descriptors[3], 3) < 0) child_error(error_write, errno);
    } else {
        close(3);
    }
    if (dup2(error_write, 4) < 0) child_error(error_write, errno);
    error_write = 4;
    if (fcntl(4, F_SETFD, FD_CLOEXEC) < 0 || dup2(data->executable, 5) < 0
        || fcntl(5, F_SETFD, FD_CLOEXEC) < 0) child_error(error_write, errno);
    if (syscall(SYS_close_range, 6u, ~0u, 0u) < 0) child_error(error_write, errno);
    for (i = 0; i < sizeof(limits) / sizeof(limits[0]); ++i) {
        result = limit_resource(limits[i].resource, limits[i].maximum);
        if (result != 0) child_error(error_write, -result);
    }
    (void)syscall(SYS_execveat, 5, "", data->argv, data->envp, AT_EMPTY_PATH);
    child_error(error_write, errno);
}

int orca_runtime_fork_exec(const struct orca_runtime_child *child)
{
    pid_t pid = fork();
    if (pid == 0) child_launch(child);
    return pid < 0 ? -errno : pid;
}

int orca_runtime_pidfd_open(int pid)
{
    int result = (int)syscall(SYS_pidfd_open, pid, 0u);
    return result < 0 ? -errno : result;
}

int orca_runtime_valid_signal(int number)
{
    return number > 0 && number < NSIG;
}

int orca_runtime_signal(int pidfd, int number)
{
    return syscall(SYS_pidfd_send_signal, pidfd, number, NULL, 0u) < 0 ? -errno : 0;
}

int orca_runtime_reap(int pid, int *exit_code, int *term_signal)
{
    int status;
    pid_t waited;
    do { waited = waitpid(pid, &status, WNOHANG); } while (waited < 0 && errno == EINTR);
    if (waited < 0) return -errno;
    if (!waited) return 0;
    if (WIFEXITED(status)) { *exit_code = WEXITSTATUS(status); return 1; }
    if (WIFSIGNALED(status)) { *term_signal = WTERMSIG(status); return 2; }
    return -EIO;
}

static int64_t milliseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int orca_runtime_descriptor_ready(int descriptor, unsigned timeout_ms)
{
    int64_t start = milliseconds(), now;
    struct pollfd wait = {.fd = descriptor, .events = POLLIN};
    int result;
    if (start < 0) return -errno;
    for (;;) {
        now = milliseconds();
        if (now < 0) return -errno;
        result = poll(&wait, 1, (int)(now - start < timeout_ms ? timeout_ms - (now - start) : 0));
        if (result < 0 && errno == EINTR) continue;
        if (result < 0) return -errno;
        return result ? 0 : -ETIMEDOUT;
    }
}

void orca_runtime_kill_and_reap(int pid)
{
    (void)kill(pid, SIGKILL);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) { }
}
