#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

extern char **environ;

static void report_limit(const char *name, int resource)
{
    struct rlimit limit;
    if (getrlimit(resource, &limit) != 0) exit(80);
    printf("limit.%s=%llu\n", name, (unsigned long long)limit.rlim_cur);
}

int main(int argc, char **argv)
{
    char cwd[4096], text[256];
    int i;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1 && strcmp(argv[1], "exit") == 0) return argc > 2 ? atoi(argv[2]) : 0;
    if (argc > 1 && (strcmp(argv[1], "wait") == 0 || strcmp(argv[1], "ignore-term") == 0)) {
        if (strcmp(argv[1], "ignore-term") == 0 && signal(SIGTERM, SIG_IGN) == SIG_ERR) return 81;
        printf("pid=%ld\nready=1\n", (long)getpid());
        for (;;) pause();
    }
    if (argc > 1 && strcmp(argv[1], "ipc") == 0) {
        ssize_t count;
        if (write(3, "from-app", 8) != 8) return 82;
        count = read(3, text, sizeof(text) - 1);
        if (count < 0) return 83;
        text[count] = 0;
        printf("reply=%s\n", text);
    }
    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        if (!fgets(text, sizeof(text), stdin)) return 84;
        printf("input=%s", text);
        fputs("stderr=separate\n", stderr);
    }
    if (!getcwd(cwd, sizeof(cwd))) return 85;
    printf("pid=%ld\nppid=%ld\nsid=%ld\ncwd=%s\n", (long)getpid(), (long)getppid(),
           (long)getsid(0), cwd);
    printf("no_new_privs=%d\numask=%03o\n", prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0),
           (unsigned)umask(077));
    for (i = 0; i < argc; ++i) printf("argv.%d=%s\n", i, argv[i]);
    for (i = 0; environ[i]; ++i) printf("env.%s\n", environ[i]);
    for (i = 0; i < 64; ++i) {
        errno = 0;
        if (fcntl(i, F_GETFD) >= 0 || errno != EBADF) printf("fd=%d\n", i);
    }
    report_limit("as", RLIMIT_AS);
    report_limit("cpu", RLIMIT_CPU);
    report_limit("fsize", RLIMIT_FSIZE);
    report_limit("nofile", RLIMIT_NOFILE);
    report_limit("nproc", RLIMIT_NPROC);
    report_limit("core", RLIMIT_CORE);
    return 0;
}
