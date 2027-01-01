#define _GNU_SOURCE
#include "../framework/include/orca/application.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

struct orca_application_process {
    pid_t pid;
    int pidfd;
    struct orca_application_result result;
};

struct launch_data {
    struct orca_application_metadata metadata;
    char arguments[ORCA_APPLICATION_MAX_ARGUMENTS][ORCA_APPLICATION_MAX_STRING];
    char environment[ORCA_APPLICATION_MAX_ENVIRONMENT + 4][ORCA_APPLICATION_MAX_STRING];
    char *argv[ORCA_APPLICATION_MAX_ARGUMENTS + 2];
    char *envp[ORCA_APPLICATION_MAX_ENVIRONMENT + 5];
    int descriptors[4];
    int directory;
    int executable;
    int error_write;
};

static int trusted_file(const struct stat *info, uid_t owner)
{
    return info->st_uid == owner && !(info->st_mode & 06022);
}

static int trusted_directory(int descriptor, struct stat *info)
{
    if (fstat(descriptor, info) < 0) return -errno;
    if (!S_ISDIR(info->st_mode) || (info->st_uid != 0 && info->st_uid != geteuid())
        || !trusted_file(info, info->st_uid)) return -EACCES;
    return 0;
}

static int valid_id(const char *value)
{
    size_t i;
    int segment = 1, dots = 0;
    for (i = 0; value[i]; ++i) {
        char c = value[i];
        if (segment && (c < 'a' || c > 'z')) return 0;
        if (c == '.') {
            if (segment || value[i - 1] == '-') return 0;
            segment = 1;
            ++dots;
        } else {
            if ((c < 'a' || c > 'z') && (c < '0' || c > '9') && c != '-') return 0;
            segment = 0;
        }
    }
    return i > 0 && !segment && value[i - 1] != '-' && dots > 0;
}

static int valid_filename(const char *value)
{
    size_t i;
    if (!value[0] || value[0] == '.') return 0;
    for (i = 0; value[i]; ++i) {
        char c = value[i];
        if ((c < 'a' || c > 'z') && (c < 'A' || c > 'Z') && (c < '0' || c > '9')
            && c != '_' && c != '-' && c != '.') return 0;
    }
    return 1;
}

int orca_application_read_metadata(int directory_fd, struct orca_application_metadata *out)
{
    struct orca_application_metadata candidate = { .api_version = ORCA_APPLICATION_API_VERSION };
    struct stat directory, info;
    char text[1025], *line;
    unsigned fields = 0;
    size_t count = 0;
    ssize_t received;
    int file, result;

    if (!out) return -EINVAL;
    result = trusted_directory(directory_fd, &directory);
    if (result != 0) return result;
    file = openat(directory_fd, "application.conf", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (file < 0) return -errno;
    if (fstat(file, &info) < 0) result = -errno;
    else if (!S_ISREG(info.st_mode) || !trusted_file(&info, directory.st_uid)
             || info.st_size <= 0 || info.st_size > 1024) result = -EINVAL;
    if (result != 0) { close(file); return result; }
    do {
        do { received = read(file, text + count, sizeof(text) - count); }
        while (received < 0 && errno == EINTR);
        if (received < 0) { result = -errno; break; }
        count += (size_t)received;
    } while (received > 0 && count < sizeof(text));
    close(file);
    if (result != 0) return result;
    if (count == 0 || count > 1024 || memchr(text, 0, count)) return -EINVAL;
    text[count] = 0;
    line = text;
    while (*line) {
        char *end = strchr(line, '\n'), *value;
        char *destination;
        unsigned field;
        size_t i, length;
        if (end) *end = 0;
        value = strchr(line, '=');
        if (!value) return -EINVAL;
        *value++ = 0;
        if (strcmp(line, "id") == 0) { destination = candidate.id; field = 1; }
        else if (strcmp(line, "name") == 0) { destination = candidate.name; field = 2; }
        else if (strcmp(line, "executable") == 0) { destination = candidate.executable; field = 4; }
        else return -EINVAL;
        length = strlen(value);
        if ((fields & field) || length == 0 || length >= sizeof(candidate.id)) return -EINVAL;
        for (i = 0; i < length; ++i) if ((unsigned char)value[i] < 32 || (unsigned char)value[i] > 126) return -EINVAL;
        memcpy(destination, value, length + 1);
        fields |= field;
        if (!end) break;
        line = end + 1;
    }
    if (fields != 7 || !valid_id(candidate.id) || !valid_filename(candidate.executable)) return -EINVAL;
    *out = candidate;
    return 0;
}

static int duplicate(int source, int access_mode, int socket_only)
{
    struct stat info;
    int flags = fcntl(source, F_GETFL);
    if (flags < 0) return -errno;
    if (flags & O_PATH) return -EBADF;
    if ((access_mode == O_RDONLY && (flags & O_ACCMODE) == O_WRONLY)
        || (access_mode == O_WRONLY && (flags & O_ACCMODE) == O_RDONLY)) return -EBADF;
    if (socket_only) {
        struct sockaddr_storage peer;
        socklen_t length = sizeof(peer);
        if (fstat(source, &info) < 0) return -errno;
        if (!S_ISSOCK(info.st_mode)) return -ENOTSOCK;
        if (getpeername(source, (struct sockaddr *)&peer, &length) < 0) return -errno;
    }
    source = fcntl(source, F_DUPFD_CLOEXEC, 10);
    return source < 0 ? -errno : source;
}

static int copy_string(char destination[ORCA_APPLICATION_MAX_STRING], const char *source)
{
    size_t length;
    if (!source) return -EINVAL;
    length = strnlen(source, ORCA_APPLICATION_MAX_STRING);
    if (length == ORCA_APPLICATION_MAX_STRING) return -E2BIG;
    memcpy(destination, source, length + 1);
    return 0;
}

static int prepare_vectors(struct launch_data *data, const struct orca_application_options *options)
{
    static const char *const allowed[] = {"LANG=", "LC_ALL=", "TZ=", "TERM=", "ORCA_DISPLAY="};
    size_t i, j, environments = 3;
    unsigned seen = 0;
    int result;

    if (options->argument_count > ORCA_APPLICATION_MAX_ARGUMENTS
        || options->environment_count > ORCA_APPLICATION_MAX_ENVIRONMENT) return -E2BIG;
    if ((options->argument_count && !options->arguments)
        || (options->environment_count && !options->environment)) return -EINVAL;
    data->argv[0] = data->metadata.executable;
    for (i = 0; i < options->argument_count; ++i) {
        result = copy_string(data->arguments[i], options->arguments[i]);
        if (result != 0) return result;
        data->argv[i + 1] = data->arguments[i];
    }
    data->argv[i + 1] = NULL;
    strcpy(data->environment[0], "PATH=/usr/bin:/bin");
    strcpy(data->environment[1], "LANG=C");
    (void)snprintf(data->environment[2], sizeof(data->environment[2]), "ORCA_APPLICATION_ID=%s", data->metadata.id);
    for (i = 0; i < options->environment_count; ++i) {
        const char *source = options->environment[i];
        size_t selected = sizeof(allowed) / sizeof(allowed[0]);
        if (!source) return -EINVAL;
        for (j = 0; j < sizeof(allowed) / sizeof(allowed[0]); ++j) {
            if (strncmp(source, allowed[j], strlen(allowed[j])) == 0) { selected = j; break; }
        }
        if (selected == sizeof(allowed) / sizeof(allowed[0]) || (seen & (1u << selected))) return -EINVAL;
        seen |= 1u << selected;
        result = copy_string(data->environment[selected == 0 ? 1 : environments], source);
        if (result != 0) return result;
        for (j = 0; source[j] && j < ORCA_APPLICATION_MAX_STRING; ++j)
            if ((unsigned char)source[j] < 32 || (unsigned char)source[j] > 126) return -EINVAL;
        if (selected != 0) ++environments;
    }
    if (options->ipc_fd >= 0) strcpy(data->environment[environments++], "ORCA_UI_FD=3");
    for (i = 0; i < environments; ++i) data->envp[i] = data->environment[i];
    data->envp[i] = NULL;
    return 0;
}

static void child_error(int descriptor, int error)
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

static void child_launch(struct launch_data *data)
{
    static const struct { int resource; rlim_t maximum; } limits[] = {
        {RLIMIT_AS, 256u * 1024 * 1024}, {RLIMIT_CPU, 30}, {RLIMIT_FSIZE, 16u * 1024 * 1024},
        {RLIMIT_NOFILE, 32}, {RLIMIT_CORE, 0}
    };
    /* RLIMIT_NPROC is shared by the UID. Preserve the inherited account limit.
     * A per-application task budget requires a dedicated cgroup. */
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

static int64_t milliseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int descriptor_ready(int descriptor, unsigned timeout_ms)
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

static void kill_and_reap(pid_t pid)
{
    (void)kill(pid, SIGKILL);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) { }
}

int orca_application_launch(int directory_fd, const struct orca_application_options *options,
                             struct orca_application_process **out)
{
    const struct orca_application_options defaults = {
        .api_version = ORCA_APPLICATION_API_VERSION, .stdin_fd = -1, .stdout_fd = -1,
        .stderr_fd = -1, .ipc_fd = -1
    };
    struct launch_data data;
    struct orca_application_process *process;
    struct sigaction child_action;
    struct stat directory, executable;
    unsigned char magic[4];
    int error_pipe[2] = {-1, -1}, result, null_file = -1, original, sources[4], exec_error;
    ssize_t received;
    size_t i;

    if (!out) return -EINVAL;
    *out = NULL;
    if (!options) options = &defaults;
    if (options->api_version != ORCA_APPLICATION_API_VERSION
        || (options->flags & ~ORCA_APPLICATION_LAB_ALLOW_ROOT)) return -EINVAL;
    if (getuid() != geteuid() || getgid() != getegid()
        || (geteuid() == 0 && !(options->flags & ORCA_APPLICATION_LAB_ALLOW_ROOT))) return -EPERM;
    if (sigaction(SIGCHLD, NULL, &child_action) < 0) return -errno;
    if (child_action.sa_handler == SIG_IGN || (child_action.sa_flags & SA_NOCLDWAIT)) return -EINVAL;
    memset(&data, 0, sizeof(data));
    data.directory = data.executable = data.error_write = -1;
    for (i = 0; i < 4; ++i) data.descriptors[i] = -1;
    result = trusted_directory(directory_fd, &directory);
    if (result != 0) return result;
    result = orca_application_read_metadata(directory_fd, &data.metadata);
    if (result != 0) return result;
    result = prepare_vectors(&data, options);
    if (result != 0) return result;
    data.directory = fcntl(directory_fd, F_DUPFD_CLOEXEC, 10);
    if (data.directory < 0) return -errno;
    original = openat(data.directory, data.metadata.executable, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (original < 0) { result = -errno; goto finish; }
    data.executable = fcntl(original, F_DUPFD_CLOEXEC, 10);
    result = data.executable < 0 ? -errno : 0;
    close(original);
    if (result != 0) goto finish;
    if (fstat(data.executable, &executable) < 0) { result = -errno; goto finish; }
    if (!S_ISREG(executable.st_mode) || !trusted_file(&executable, directory.st_uid)
        || !(executable.st_mode & 0111)) { result = -EACCES; goto finish; }
    do { received = pread(data.executable, magic, sizeof(magic), 0); } while (received < 0 && errno == EINTR);
    if (received != (ssize_t)sizeof(magic) || memcmp(magic, "\177ELF", sizeof(magic)) != 0) {
        result = received < 0 ? -errno : -ENOEXEC;
        goto finish;
    }
    sources[0] = options->stdin_fd;
    sources[1] = options->stdout_fd;
    sources[2] = options->stderr_fd;
    sources[3] = options->ipc_fd;
    for (i = 0; i < 4; ++i) {
        if (sources[i] < -1) { result = -EINVAL; goto finish; }
        if (sources[i] == -1 && i == 3) continue;
        if (sources[i] == -1) {
            if (null_file < 0) null_file = open("/dev/null", O_RDWR | O_CLOEXEC);
            if (null_file < 0) { result = -errno; goto finish; }
            sources[i] = null_file;
        }
        result = duplicate(sources[i], i == 0 ? O_RDONLY : O_WRONLY, i == 3);
        if (result < 0) goto finish;
        data.descriptors[i] = result;
    }
    if (pipe2(error_pipe, O_CLOEXEC) < 0) { result = -errno; goto finish; }
    data.error_write = fcntl(error_pipe[1], F_DUPFD_CLOEXEC, 10);
    if (data.error_write < 0) { result = -errno; goto finish; }
    process = calloc(1, sizeof(*process));
    if (!process) { result = -ENOMEM; goto finish; }
    process->pid = fork();
    if (process->pid == 0) child_launch(&data);
    if (process->pid < 0) { result = -errno; free(process); goto finish; }
    close(data.error_write);
    data.error_write = -1;
    close(error_pipe[1]);
    error_pipe[1] = -1;
    process->pidfd = (int)syscall(SYS_pidfd_open, process->pid, 0u);
    if (process->pidfd < 0) { result = -errno; kill_and_reap(process->pid); free(process); goto finish; }
    result = descriptor_ready(error_pipe[0], 5000);
    if (result == 0) {
        do { received = read(error_pipe[0], &exec_error, sizeof(exec_error)); }
        while (received < 0 && errno == EINTR);
        if (received != 0) result = received == (ssize_t)sizeof(exec_error) && exec_error > 0 ? -exec_error : -EIO;
    }
    if (result != 0) {
        kill_and_reap(process->pid);
        close(process->pidfd);
        free(process);
        goto finish;
    }
    process->result.api_version = ORCA_APPLICATION_API_VERSION;
    process->result.state = ORCA_APPLICATION_RUNNING;
    process->result.exit_code = -1;
    *out = process;
finish:
    if (data.directory >= 0) close(data.directory);
    if (data.executable >= 0) close(data.executable);
    if (data.error_write >= 0) close(data.error_write);
    if (null_file >= 0) close(null_file);
    for (i = 0; i < 4; ++i) if (data.descriptors[i] >= 0) close(data.descriptors[i]);
    for (i = 0; i < 2; ++i) if (error_pipe[i] >= 0) close(error_pipe[i]);
    return result;
}

int orca_application_poll(struct orca_application_process *process, struct orca_application_result *out)
{
    int status;
    pid_t waited;
    if (!process || !out) return -EINVAL;
    if (process->result.state == ORCA_APPLICATION_RUNNING) {
        do { waited = waitpid(process->pid, &status, WNOHANG); } while (waited < 0 && errno == EINTR);
        if (waited < 0) return -errno;
        if (waited > 0) {
            if (WIFEXITED(status)) {
                process->result.state = ORCA_APPLICATION_EXITED;
                process->result.exit_code = WEXITSTATUS(status);
            } else if (WIFSIGNALED(status)) {
                process->result.state = ORCA_APPLICATION_SIGNALED;
                process->result.term_signal = WTERMSIG(status);
            } else return -EIO;
            close(process->pidfd);
            process->pidfd = -1;
        }
    }
    *out = process->result;
    return 0;
}

int orca_application_wait(struct orca_application_process *process, unsigned timeout_ms,
                           struct orca_application_result *out)
{
    int result;
    if (timeout_ms > 5000) return -EINVAL;
    result = orca_application_poll(process, out);
    if (result != 0 || out->state != ORCA_APPLICATION_RUNNING) return result;
    result = descriptor_ready(process->pidfd, timeout_ms);
    if (result != 0) return result;
    return orca_application_poll(process, out);
}

int orca_application_signal(struct orca_application_process *process, int signal_number)
{
    if (!process || signal_number <= 0 || signal_number >= NSIG) return -EINVAL;
    if (process->result.state != ORCA_APPLICATION_RUNNING) return -ESRCH;
    if (syscall(SYS_pidfd_send_signal, process->pidfd, signal_number, NULL, 0u) < 0) return -errno;
    return 0;
}

int orca_application_terminate(struct orca_application_process *process, unsigned grace_ms,
                                struct orca_application_result *out)
{
    int result;
    if (grace_ms > 5000) return -EINVAL;
    result = orca_application_poll(process, out);
    if (result != 0 || out->state != ORCA_APPLICATION_RUNNING) return result;
    result = orca_application_signal(process, SIGTERM);
    if (result != 0 && result != -ESRCH) return result;
    result = orca_application_wait(process, grace_ms, out);
    if (result != -ETIMEDOUT) return result;
    result = orca_application_signal(process, SIGKILL);
    if (result != 0 && result != -ESRCH) return result;
    return orca_application_wait(process, 5000, out);
}

int orca_application_destroy(struct orca_application_process *process)
{
    struct orca_application_result status;
    int result;
    if (!process) return -EINVAL;
    result = orca_application_poll(process, &status);
    if (result != 0) return result;
    if (status.state == ORCA_APPLICATION_RUNNING) return -EBUSY;
    free(process);
    return 0;
}
