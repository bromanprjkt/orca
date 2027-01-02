#define _GNU_SOURCE
#include "../../graphics/native/output.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

static int opened, closed, set_count, mode, failure, regular, wrong_device;

int __wrap_open(const char *path, int flags, ...)
{
    assert(strcmp(path, "/dev/tty0") == 0);
    assert(flags == (O_RDWR | O_NOCTTY | O_CLOEXEC | O_NOFOLLOW));
    ++opened;
    if (failure == 1) { errno = EACCES; return -1; }
    return 42;
}

int __wrap_fstat(int descriptor, struct stat *status)
{
    assert(descriptor == 42);
    if (failure == 2) { errno = EIO; return -1; }
    memset(status, 0, sizeof(*status));
    status->st_mode = regular ? S_IFREG : S_IFCHR;
    status->st_rdev = makedev(4, wrong_device ? 1 : 0);
    return 0;
}

int __wrap_ioctl(int descriptor, unsigned long request, ...)
{
    va_list arguments;
    assert(descriptor == 42);
    va_start(arguments, request);
    if (request == KDGETMODE) {
        *va_arg(arguments, int *) = mode;
        va_end(arguments);
        if (failure == 3) { errno = ENOTTY; return -1; }
        return 0;
    }
    assert(request == KDSETMODE);
    int next = va_arg(arguments, int);
    va_end(arguments);
    ++set_count;
    if (failure == 4) { errno = EPERM; return -1; }
    mode = next;
    return 0;
}

int __wrap_close(int descriptor)
{
    assert(descriptor == 42);
    ++closed;
    return 0;
}

static void finish(struct orca_output *output)
{
    output->mapping = NULL; /* The fixture does not map a device. */
    orca_output_close(output);
}

int main(void)
{
    struct orca_output output = { .file = -1 };
    assert(orca_output_console(&output, "/dev/tty0") == -EINVAL);
    output.mapping = (unsigned char *)1;
    assert(orca_output_console(&output, NULL) == -EINVAL);
    assert(orca_output_console(&output, "/tmp/tty0") == -EINVAL);
    assert(opened == 0 && closed == 0);
    mode = KD_TEXT;
    assert(orca_output_console(&output, "/dev/tty0") == 0);
    assert(mode == KD_GRAPHICS && set_count == 1 && opened == 1 && closed == 0);
    assert(orca_output_console(&output, "/dev/tty0") == -EINVAL);
    finish(&output);
    assert(mode == KD_TEXT && set_count == 2 && closed == 1);
    finish(&output);
    assert(set_count == 2 && closed == 1);

    output.mapping = (unsigned char *)1;
    mode = KD_GRAPHICS;
    assert(orca_output_console(&output, "/dev/tty0") == 0);
    finish(&output);
    assert(mode == KD_GRAPHICS && set_count == 2 && closed == 2);

    const int errors[] = {0, EACCES, EIO, ENOTTY, EPERM};
    for (failure = 1; failure <= 4; ++failure) {
        int previous_closed = closed;
        output.mapping = (unsigned char *)1;
        mode = KD_TEXT;
        assert(orca_output_console(&output, "/dev/tty0") == -errors[failure]);
        assert(!output.console_active && mode == KD_TEXT);
        assert(closed == previous_closed + (failure != 1));
    }
    failure = 0;
    for (unsigned int index = 0; index < 2; ++index) {
        int previous_sets = set_count;
        regular = index == 0;
        wrong_device = index == 1;
        assert(orca_output_console(&output, "/dev/tty0") == -ENODEV);
        assert(!output.console_active && set_count == previous_sets);
    }
    puts("ORCA virtual console ownership passed");
    return 0;
}
