#define _POSIX_C_SOURCE 200809L
#include "../../framework/include/orca/power.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void clear_snapshot(struct orca_power_snapshot *out)
{
    memset(out, 0, sizeof(*out));
    out->api_version = ORCA_POWER_API_VERSION;
    out->capacity_percent = -1;
    out->voltage_mv = -1;
    out->cycle_count = -1;
}

static int whitespace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static int attribute(int directory, const char *name, char value[32])
{
    int file = openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    struct stat info;
    ssize_t count;
    size_t begin = 0, end;
    int saved;

    if (file < 0) return -errno;
    if (fstat(file, &info) < 0) {
        saved = errno;
        close(file);
        return -saved;
    }
    if (!S_ISREG(info.st_mode)) {
        close(file);
        return -EINVAL;
    }
    do { count = read(file, value, 32); } while (count < 0 && errno == EINTR);
    saved = errno;
    close(file);
    if (count < 0) return -saved;
    if (count == 0 || count >= 32 || memchr(value, 0, (size_t)count)) return -EINVAL;
    end = (size_t)count;
    while (begin < end && whitespace(value[begin])) ++begin;
    while (end > begin && whitespace(value[end - 1])) --end;
    memmove(value, value + begin, end - begin);
    value[end - begin] = 0;
    return 0;
}

static int equals(int directory, const char *name, const char *expected)
{
    char value[32];
    return attribute(directory, name, value) == 0 && strcmp(value, expected) == 0;
}

static int number(int directory, const char *name, int maximum)
{
    char value[32];
    int result = 0;
    size_t i;

    if (attribute(directory, name, value) != 0 || !value[0]) return -1;
    if (value[0] == '0' && value[1]) return -1;
    for (i = 0; value[i]; ++i) {
        int digit = value[i] - '0';
        if (digit < 0 || digit > 9 || result > (maximum - digit) / 10) return -1;
        result = result * 10 + digit;
        if (result > maximum) return -1;
    }
    return result;
}

static uint32_t status(int directory)
{
    char value[32];
    if (attribute(directory, "status", value) != 0) return ORCA_CHARGE_UNKNOWN;
    if (strcmp(value, "Charging") == 0) return ORCA_CHARGE_CHARGING;
    if (strcmp(value, "Full") == 0) return ORCA_CHARGE_FULL;
    if (strcmp(value, "Discharging") == 0) return ORCA_CHARGE_DISCHARGING;
    if (strcmp(value, "Not charging") == 0) return ORCA_CHARGE_NOT_CHARGING;
    return ORCA_CHARGE_UNKNOWN;
}

int orca_power_read(const char *supply_directory, struct orca_power_snapshot *out)
{
    DIR *directory;
    struct dirent *entry;
    unsigned entries = 0, packs = 0;
    uint32_t usb_status = ORCA_CHARGE_UNKNOWN;
    int result = 0;

    if (!out) return -EINVAL;
    clear_snapshot(out);
    if (!supply_directory || !supply_directory[0]) return -EINVAL;
    directory = opendir(supply_directory);
    if (!directory) return -errno;
    for (;;) {
        int supply, present, voltage;
        char value[32];
        errno = 0;
        entry = readdir(directory);
        if (!entry) {
            if (errno) result = -errno;
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (++entries > 128) { result = -EOVERFLOW; break; }
        /* Following a class symlink is required for the Linux sysfs ABI. */
        supply = openat(dirfd(directory), entry->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (supply < 0) continue;
        if (strcmp(entry->d_name, "topaz-usb") == 0 && equals(supply, "type", "USB")) {
            uint32_t candidate = status(supply);
            int online = number(supply, "online", 1);
            if ((online == 1 && (candidate == ORCA_CHARGE_CHARGING || candidate == ORCA_CHARGE_FULL
                                || candidate == ORCA_CHARGE_NOT_CHARGING))
                || (online == 0 && candidate == ORCA_CHARGE_DISCHARGING)) usb_status = candidate;
            close(supply);
            continue;
        }
        present = attribute(supply, "present", value);
        if (!equals(supply, "type", "Battery") || equals(supply, "scope", "Device")
            || (present != -ENOENT && (present != 0 || strcmp(value, "1") != 0))) {
            close(supply);
            continue;
        }
        ++packs;
        if (packs > 1) { close(supply); continue; }
        out->state = ORCA_POWER_SINGLE_BATTERY;
        out->capacity_percent = number(supply, "capacity", 100);
        out->cycle_count = number(supply, "cycle_count", 65535);
        voltage = number(supply, "voltage_now", 6000000);
        if (voltage >= 1000000) out->voltage_mv = voltage / 1000;
        out->status = status(supply);
        close(supply);
    }
    closedir(directory);
    if (result != 0 || packs > 1) {
        clear_snapshot(out);
        if (packs > 1 && result == 0) out->state = ORCA_POWER_AMBIGUOUS;
        return result;
    }
    if (!packs) return 0;
    if (out->status == ORCA_CHARGE_UNKNOWN) out->status = usb_status;
    if (out->capacity_percent >= 0) out->valid |= ORCA_POWER_CAPACITY;
    if (out->voltage_mv >= 0) out->valid |= ORCA_POWER_VOLTAGE;
    if (out->cycle_count >= 0) out->valid |= ORCA_POWER_CYCLES;
    if (out->status != ORCA_CHARGE_UNKNOWN) out->valid |= ORCA_POWER_STATUS;
    return 0;
}
