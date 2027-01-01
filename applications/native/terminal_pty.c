#define _GNU_SOURCE
#include "terminal.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

struct terminal_pty {
    int master;
    pid_t child;
    pid_t foreground;
    unsigned char pending[TERMINAL_PENDING_MAX];
    size_t pending_count;
};

static int above_stdio(int descriptor)
{
    int result;
    if (descriptor < 0 || descriptor >= 3)
        return descriptor;
    result = fcntl(descriptor, F_DUPFD_CLOEXEC, 3);
    close(descriptor);
    return result;
}

static void child_fail(int error_fd, int error)
{
    ssize_t ignored = write(error_fd, &error, sizeof(error));
    (void)ignored;
    _exit(127);
}

static void child_shell(const char *slave_path, int error_fd, pid_t parent, char *home)
{
    struct termios attributes;
    struct sigaction action;
    struct rlimit core = { 0, 0 };
    sigset_t mask;
    char *arguments[] = { "/bin/sh", "-i", NULL };
    char *environment[] = { "PATH=/usr/bin:/bin", "TERM=dumb", "LANG=C", "LC_ALL=C",
                            "SHELL=/bin/sh", "PS1=$ ", home, NULL };
    int slave, saved_error;
    if (setsid() < 0 || prctl(PR_SET_PDEATHSIG, SIGHUP, 0L, 0L, 0L) < 0 ||
        prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) < 0 || setrlimit(RLIMIT_CORE, &core) < 0)
        child_fail(error_fd, errno);
    if (getppid() != parent)
        child_fail(error_fd, ECANCELED);
    slave = above_stdio(open(slave_path, O_RDWR | O_NOCTTY | O_CLOEXEC));
    if (slave < 0)
        child_fail(error_fd, errno);
    if (ioctl(slave, TIOCSCTTY, 0) < 0 || tcgetattr(slave, &attributes) < 0)
        child_fail(error_fd, errno);
    attributes.c_iflag = ICRNL | IXON;
    attributes.c_oflag = OPOST | ONLCR;
    attributes.c_cflag = CS8 | CREAD;
    attributes.c_lflag = ISIG | ICANON | ECHO | ECHOE | ECHOK;
    attributes.c_cc[VINTR] = 3;
    attributes.c_cc[VQUIT] = 28;
    attributes.c_cc[VERASE] = 127;
    attributes.c_cc[VKILL] = 21;
    attributes.c_cc[VEOF] = 4;
    attributes.c_cc[VSUSP] = 26;
    attributes.c_cc[VSTART] = 17;
    attributes.c_cc[VSTOP] = 19;
    attributes.c_cc[VMIN] = 1;
    attributes.c_cc[VTIME] = 0;
    if (tcsetattr(slave, TCSANOW, &attributes) < 0 || tcsetpgrp(slave, getpid()) < 0 ||
        dup2(slave, STDIN_FILENO) < 0 || dup2(slave, STDOUT_FILENO) < 0 || dup2(slave, STDERR_FILENO) < 0)
        child_fail(error_fd, errno);
    close(slave);
    /* Keep only the exec-status descriptor above standard IO. */
    if (error_fd != 3) {
        if (dup3(error_fd, 3, O_CLOEXEC) < 0)
            child_fail(error_fd, errno);
        close(error_fd);
        error_fd = 3;
    }
    if (syscall(SYS_close_range, 4u, ~0u, 0u) < 0)
        child_fail(error_fd, errno);
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    for (int number = 1; number < NSIG; ++number)
        if (number != SIGKILL && number != SIGSTOP)
            sigaction(number, &action, NULL);
    sigemptyset(&mask);
    if (sigprocmask(SIG_SETMASK, &mask, NULL) < 0)
        child_fail(error_fd, errno);
    umask(077);
    /* HOME is bounded and selected before fork. If unavailable, stay local. */
    if (chdir(home + 5) < 0 && chdir("/") < 0)
        child_fail(error_fd, errno);
    execve(arguments[0], arguments, environment);
    saved_error = errno;
    child_fail(error_fd, saved_error);
}

static void stop_failed_child(pid_t child)
{
    int status;
    kill(child, SIGKILL);
    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
}

int terminal_pty_open(unsigned columns, unsigned rows, struct terminal_pty **out)
{
    struct terminal_pty *terminal;
    struct winsize dimensions;
    struct pollfd ready;
    struct passwd account, *found = NULL;
    char slave[PATH_MAX], home[PATH_MAX + 6];
    char account_buffer[4096];
    const char *directory;
    pid_t parent = getpid();
    int status_pipe[2] = { -1, -1 }, result, child_error = EIO;
    ssize_t count;
    if (out == NULL)
        return -EINVAL;
    *out = NULL;
    if (geteuid() == 0 || getuid() != geteuid() || getgid() != getegid())
        return -EPERM;
    if (columns == 0 || columns > TERMINAL_COLUMNS_MAX || rows == 0 || rows > TERMINAL_ROWS_MAX)
        return -EINVAL;
    terminal = calloc(1, sizeof(*terminal));
    if (terminal == NULL)
        return -ENOMEM;
    terminal->master = above_stdio(posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC | O_NONBLOCK));
    if (terminal->master < 0) {
        result = -errno;
        goto failed;
    }
    if (grantpt(terminal->master) < 0 || unlockpt(terminal->master) < 0) {
        result = -errno;
        goto failed;
    }
    result = ptsname_r(terminal->master, slave, sizeof(slave));
    if (result != 0) {
        result = -result;
        goto failed;
    }
    dimensions = (struct winsize){ .ws_row = (unsigned short)rows, .ws_col = (unsigned short)columns };
    if (ioctl(terminal->master, TIOCSWINSZ, &dimensions) < 0 || pipe2(status_pipe, O_CLOEXEC) < 0) {
        result = -errno;
        goto failed;
    }
    for (unsigned index = 0; index < 2; ++index) {
        status_pipe[index] = above_stdio(status_pipe[index]);
        if (status_pipe[index] < 0) {
            result = -errno;
            goto failed;
        }
    }
    directory = getenv("HOME");
    if (directory == NULL || directory[0] != '/' || strnlen(directory, PATH_MAX) >= PATH_MAX) {
        directory = "/";
        if (getpwuid_r(geteuid(), &account, account_buffer, sizeof(account_buffer), &found) == 0 &&
            found != NULL && found->pw_dir != NULL && found->pw_dir[0] == '/' &&
            strnlen(found->pw_dir, PATH_MAX) < PATH_MAX)
            directory = found->pw_dir;
    }
    snprintf(home, sizeof(home), "HOME=%s", directory);
    terminal->child = fork();
    if (terminal->child < 0) {
        result = -errno;
        goto failed;
    }
    if (terminal->child == 0) {
        close(status_pipe[0]);
        child_shell(slave, status_pipe[1], parent, home);
    }
    close(status_pipe[1]);
    status_pipe[1] = -1;
    ready = (struct pollfd){ .fd = status_pipe[0], .events = POLLIN };
    do {
        result = poll(&ready, 1, 2000);
    } while (result < 0 && errno == EINTR);
    if (result <= 0) {
        result = result == 0 ? -ETIMEDOUT : -errno;
        stop_failed_child(terminal->child);
        goto failed;
    }
    do {
        count = read(status_pipe[0], &child_error, sizeof(child_error));
    } while (count < 0 && errno == EINTR);
    if (count != 0) {
        result = count == (ssize_t)sizeof(child_error) ? -child_error : -EIO;
        stop_failed_child(terminal->child);
        goto failed;
    }
    close(status_pipe[0]);
    *out = terminal;
    return 0;
failed:
    if (terminal->master >= 0)
        close(terminal->master);
    for (unsigned index = 0; index < 2; ++index)
        if (status_pipe[index] >= 0)
            close(status_pipe[index]);
    free(terminal);
    return result;
}

int terminal_pty_descriptor(const struct terminal_pty *terminal)
{
    return terminal == NULL ? -1 : terminal->master;
}

pid_t terminal_pty_child(const struct terminal_pty *terminal)
{
    return terminal == NULL ? -1 : terminal->child;
}

ssize_t terminal_pty_read(struct terminal_pty *terminal, void *data, size_t size)
{
    ssize_t count;
    if (terminal == NULL || data == NULL || size == 0 || size > TERMINAL_OUTPUT_CHUNK)
        return -EINVAL;
    if (terminal->master < 0)
        return -EPIPE;
    count = read(terminal->master, data, size);
    if (count < 0)
        return errno == EIO ? 0 : -errno;
    return count;
}

int terminal_pty_flush(struct terminal_pty *terminal)
{
    ssize_t count;
    if (terminal == NULL || terminal->master < 0)
        return -EINVAL;
    if (terminal->pending_count == 0)
        return 0;
    count = write(terminal->master, terminal->pending, terminal->pending_count);
    if (count < 0)
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -errno;
    memmove(terminal->pending, terminal->pending + count, terminal->pending_count - (size_t)count);
    terminal->pending_count -= (size_t)count;
    return 0;
}

int terminal_pty_send(struct terminal_pty *terminal, const void *data, size_t size)
{
    const unsigned char *bytes = data;
    if (terminal == NULL || (data == NULL && size != 0) || terminal->master < 0)
        return -EINVAL;
    if (size > TERMINAL_INPUT_CHUNK)
        return -E2BIG;
    for (size_t index = 0; index < size; ++index) {
        unsigned char byte = bytes[index];
        if (!((byte >= 32 && byte <= 126) || byte == 3 || byte == 4 || byte == 8 || byte == 9 ||
              byte == 10 || byte == 12 || byte == 13 || byte == 21 || byte == 23 || byte == 27 || byte == 127))
            return -EILSEQ;
    }
    if (size > sizeof(terminal->pending) - terminal->pending_count)
        return -ENOBUFS;
    if (size > 0)
        memcpy(terminal->pending + terminal->pending_count, bytes, size);
    terminal->pending_count += size;
    return terminal_pty_flush(terminal);
}

int terminal_pty_interrupt(struct terminal_pty *terminal)
{
    static const unsigned char interrupt = 3;
    if (terminal == NULL)
        return -EINVAL;
    terminal->pending_count = 0;
    return terminal_pty_send(terminal, &interrupt, 1);
}

int terminal_pty_poll(struct terminal_pty *terminal, struct terminal_exit *out)
{
    siginfo_t information;
    if (terminal == NULL || out == NULL)
        return -EINVAL;
    *out = (struct terminal_exit){ 0, -1, 0 };
    memset(&information, 0, sizeof(information));
    if (waitid(P_PID, (id_t)terminal->child, &information, WEXITED | WNOHANG | WNOWAIT) < 0)
        return -errno;
    if (information.si_pid != 0) {
        out->exited = 1;
        if (information.si_code == CLD_EXITED)
            out->exit_code = information.si_status;
        else
            out->signal_number = information.si_status;
    }
    return 0;
}

static void group_signal(pid_t group, int number)
{
    if (group > 1 && group != getpgrp())
        kill(-group, number);
}

static int session_signal(struct terminal_pty *terminal, int number)
{
    DIR *directory = opendir("/proc");
    struct dirent *entry;
    unsigned scanned = 0;
    int result = 0;
    group_signal(terminal->foreground, number);
    group_signal(terminal->child, number);
    if (directory == NULL)
        return -errno;
    for (;;) {
        char path[64], record[512], *end, *fields;
        long pid, parent, group, session;
        char state;
        int descriptor;
        ssize_t count;
        errno = 0;
        entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0)
                result = -errno;
            break;
        }
        if (++scanned > 4096) {
            result = -EOVERFLOW;
            break;
        }
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9')
            continue;
        errno = 0;
        pid = strtol(entry->d_name, &end, 10);
        if (*end != 0 || errno != 0 || pid < 2 || pid > INT_MAX)
            continue;
        snprintf(path, sizeof(path), "/proc/%ld/stat", pid);
        descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (descriptor < 0)
            continue;
        count = read(descriptor, record, sizeof(record) - 1);
        close(descriptor);
        if (count <= 0)
            continue;
        record[count] = 0;
        fields = strrchr(record, ')');
        if (fields == NULL || sscanf(fields + 1, " %c %ld %ld %ld", &state, &parent, &group, &session) != 4)
            continue;
        if (session == terminal->child && group > 1 && group <= INT_MAX)
            group_signal((pid_t)group, number);
    }
    closedir(directory);
    return result;
}

int terminal_pty_close(struct terminal_pty *terminal)
{
    struct timespec pause = { .tv_sec = 0, .tv_nsec = 10000000 };
    int result = 0, status;
    if (terminal == NULL)
        return -EINVAL;
    if (terminal->master >= 0) {
        terminal->foreground = tcgetpgrp(terminal->master);
        result = session_signal(terminal, SIGHUP);
        close(terminal->master);
        terminal->master = -1;
        terminal->pending_count = 0;
    }
    for (unsigned step = 0; step < 100; ++step) {
        siginfo_t information;
        if (step == 10 || step == 20) {
            int error = session_signal(terminal, step == 10 ? SIGTERM : SIGKILL);
            if (result == 0)
                result = error;
        }
        memset(&information, 0, sizeof(information));
        if (waitid(P_PID, (id_t)terminal->child, &information, WEXITED | WNOHANG | WNOWAIT) < 0) {
            int error = errno;
            if (error == EINTR)
                continue;
            free(terminal);
            return -error;
        }
        /* Retain the session PID through the last group sweep. */
        if (information.si_pid != 0 && step >= 20) {
            pid_t waited;
            do {
                waited = waitpid(terminal->child, &status, 0);
            } while (waited < 0 && errno == EINTR);
            if (waited < 0 && result == 0)
                result = -errno;
            free(terminal);
            return result;
        }
        nanosleep(&pause, NULL);
    }
    return -ETIMEDOUT;
}
