#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/utsname.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#define SESSION_UID 1000
#define SESSION_GID 1000
#define SESSION_DIRECTORY "/run/orca-topaz/session"
#define DT_BASE "/sys/firmware/devicetree/base"

struct inventory {
    const char *prefix;
    const char *rejection;
    unsigned int major, minor;
    char root_block[PATH_MAX];
    char events[4][32];
    dev_t devices[5];
    unsigned int inputs;
    char gpu_paths[2][64];
    dev_t gpu_devices[2];
};

struct grant {
    int descriptor;
    uid_t owner;
    gid_t group;
    mode_t mode;
    int changed;
};

static volatile sig_atomic_t stopping;

static void stop_session(int number)
{
    (void)number;
    stopping = 1;
}

static int path_join(char out[PATH_MAX], const char *left, const char *right)
{
    int length = snprintf(out, PATH_MAX, "%s%s", left, right);

    return length < 0 || length >= PATH_MAX ? -ENAMETOOLONG : 0;
}

static int read_record(const char *path, void *buffer, size_t capacity)
{
    struct stat status;
    size_t done = 0;
    int descriptor = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);

    if (descriptor < 0)
        return -errno;
    if (fstat(descriptor, &status) < 0 || !S_ISREG(status.st_mode)) {
        close(descriptor);
        return -EINVAL;
    }
    while (done < capacity) {
        ssize_t count = read(descriptor, (char *)buffer + done, capacity - done);

        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0) {
            int error = -errno;

            close(descriptor);
            return error;
        }
        if (count == 0) {
            close(descriptor);
            return (int)done;
        }
        done += (size_t)count;
    }
    close(descriptor);
    return -EOVERFLOW;
}

static int read_text(const char *path, char *buffer, size_t capacity)
{
    int length = read_record(path, buffer, capacity - 1);

    if (length < 0)
        return length;
    if (memchr(buffer, '\0', (size_t)length) != NULL)
        return -EINVAL;
    if (length > 0 && buffer[length - 1] == '\n')
        --length;
    buffer[length] = '\0';
    return length;
}

static int exact_text(const char *path, const char *expected)
{
    char value[256];

    return read_text(path, value, sizeof(value)) >= 0 && !strcmp(value, expected);
}

static int property_has(const char *path, const char *wanted)
{
    char values[1024];
    int length = read_record(path, values, sizeof(values));
    size_t offset = 0;
    int matches = 0;

    if (length <= 0 || values[length - 1] != '\0')
        return 0;
    while (offset < (size_t)length) {
        size_t size = strlen(values + offset);

        if (size == 0)
            return 0;
        if (!strcmp(values + offset, wanted))
            ++matches;
        offset += size + 1;
    }
    return matches == 1;
}

static uint32_t be32(const unsigned char *value)
{
    return (uint32_t)value[0] << 24 | (uint32_t)value[1] << 16 |
           (uint32_t)value[2] << 8 | value[3];
}

static int exact_cells(const char *path, const uint32_t *wanted, size_t count)
{
    unsigned char cells[32];
    int length = read_record(path, cells, sizeof(cells));

    if (length < 0 || (size_t)length != count * 4)
        return 0;
    for (size_t index = 0; index < count; ++index)
        if (be32(cells + index * 4) != wanted[index])
            return 0;
    return 1;
}

static int decimal(const char *value, unsigned int *number)
{
    unsigned int result = 0;

    if (*value == '\0' || (value[0] == '0' && value[1] != '\0'))
        return 0;
    for (; *value; ++value) {
        if (*value < '0' || *value > '9' || result > (UINT_MAX - (*value - '0')) / 10)
            return 0;
        result = result * 10 + (unsigned int)(*value - '0');
    }
    *number = result;
    return 1;
}

static int device_number(const char *value, unsigned int *major_number, unsigned int *minor_number)
{
    char major_text[16];
    const char *colon = strchr(value, ':');
    size_t length;

    if (colon == NULL || (length = (size_t)(colon - value)) >= sizeof(major_text))
        return 0;
    memcpy(major_text, value, length);
    major_text[length] = '\0';
    return decimal(major_text, major_number) && decimal(colon + 1, minor_number);
}

static int has_line(const char *text, const char *wanted)
{
    size_t length = strlen(wanted);

    for (const char *line = text; line && *line; line = strchr(line, '\n')) {
        if (*line == '\n')
            ++line;
        if (!strncmp(line, wanted, length) && (line[length] == '\n' || line[length] == '\0'))
            return 1;
    }
    return 0;
}

static int resolve_beneath(const char *path, const char *base, char result[PATH_MAX])
{
    char canonical[PATH_MAX];
    size_t length;

    if (realpath(path, result) == NULL || realpath(base, canonical) == NULL)
        return 0;
    length = strlen(canonical);
    return !strncmp(result, canonical, length) && result[length] == '/';
}

static int requested(const char *prefix)
{
    char path[PATH_MAX], command[4096], *save, *token;
    int count = 0;

    if (path_join(path, prefix, "/proc/cmdline") || read_text(path, command, sizeof(command)) < 0)
        return -1;
    for (token = strtok_r(command, " \t\n", &save); token; token = strtok_r(NULL, " \t\n", &save)) {
        if (!strncmp(token, "orca.native_topaz_lab=", 22)) {
            if (strcmp(token, "orca.native_topaz_lab=1") || ++count != 1)
                return -1;
        }
        if (!strcmp(token, "orca.native_ui_lab=1"))
            return -1;
    }
    return count;
}

static int check_board(struct inventory *inventory)
{
    const uint32_t board[] = { 0x30022, 0 }, address[] = { 8 };
    char base[PATH_MAX], path[PATH_MAX], soc[PATH_MAX], bus[PATH_MAX];
    unsigned char ids[24];
    DIR *parents;
    struct dirent *parent;
    int length, seen = 0, matches = 0;
    /* The downstream Khaje /soc already has 266 nodes, before properties and
     * ORCA overlays. Keep the scan bounded while covering the complete board.
     */
    unsigned int budget = 1024;

    if (path_join(base, inventory->prefix, DT_BASE) || path_join(path, base, "/compatible") ||
        !property_has(path, "qcom,khaje") || path_join(path, base, "/qcom,board-id") ||
        !exact_cells(path, board, 2) || path_join(path, base, "/qcom,msm-id"))
        return 0;
    length = read_record(path, ids, sizeof(ids));
    if (length != 8 && length != 16)
        return 0;
    for (int index = 0; index < length; index += 8) {
        unsigned int id = be32(ids + index), bit = id == 518 ? 1u : id == 586 ? 2u : 0u;

        if (be32(ids + index + 4) != 0x10000 || bit == 0 || (seen & (int)bit))
            return 0;
        seen |= (int)bit;
    }
    if (!(seen & 1) || path_join(soc, base, "/soc") || (parents = opendir(soc)) == NULL)
        return 0;
    while ((parent = readdir(parents)) != NULL) {
        DIR *children;
        struct dirent *child;

        if (!strcmp(parent->d_name, ".") || !strcmp(parent->d_name, ".."))
            continue;
        if (budget == 0 || snprintf(bus, sizeof(bus), "%s/%s/i2c@4a90000", soc, parent->d_name) >= PATH_MAX) {
            matches = -1;
            break;
        }
        --budget;
        children = opendir(bus);
        if (children == NULL)
            continue;
        while ((child = readdir(children)) != NULL) {
            char node[PATH_MAX];

            if (child->d_name[0] == '.')
                continue;
            if (budget == 0 || snprintf(node, sizeof(node), "%s/%s", bus, child->d_name) >= PATH_MAX) {
                matches = -1;
                break;
            }
            --budget;
            if (!path_join(path, node, "/compatible") && property_has(path, "st,st21nfc")) {
                if (path_join(path, node, "/reg") || !exact_cells(path, address, 1)) {
                    matches = -1;
                    break;
                }
                ++matches;
            }
        }
        closedir(children);
        if (matches < 0)
            break;
    }
    closedir(parents);
    return matches == 1;
}

static int check_root(struct inventory *inventory, int require_read_only)
{
    char path[PATH_MAX], devices[PATH_MAX], text[65536], *line, *save;
    char number[32] = "", filesystem[32], root[128], mountpoint[128], options[256];
    char uevent[2048], expected[64], controller[PATH_MAX], driver[PATH_MAX];
    int roots = 0, read_only = 0;
    unsigned int partition;
    struct stat status;

    inventory->rejection = "profile";
    if (path_join(path, inventory->prefix, "/etc/orca-profile") || !exact_text(path, "topaz-native"))
        return 0;
    inventory->rejection = "board";
    if (!check_board(inventory))
        return 0;
    inventory->rejection = "root-mountinfo";
    if (path_join(path, inventory->prefix, "/proc/self/mountinfo") ||
        read_text(path, text, sizeof(text)) < 0)
        return 0;
    for (line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char current[32], source[128], super[256], *separator;

        inventory->rejection = "root-mountinfo";
        if (sscanf(line, "%*u %*u %31s %127s %127s %255s", current, root, mountpoint, options) != 4)
            return 0;
        if (strcmp(mountpoint, "/"))
            continue;
        inventory->rejection = "root-filesystem";
        separator = strstr(line, " - ");
        if (++roots != 1 || strcmp(root, "/") || separator == NULL ||
            sscanf(separator, " - %31s %127s %255s", filesystem, source, super) != 3 ||
            strcmp(filesystem, "ext4") ||
            (strncmp(options, "ro,", 3) && strcmp(options, "ro") &&
             strncmp(options, "rw,", 3) && strcmp(options, "rw")))
            return 0;
        read_only = options[1] == 'o';
        if (strncmp(super, read_only ? "ro" : "rw", 2) || (super[2] && super[2] != ','))
            return 0;
        memcpy(number, current, strlen(current) + 1);
    }
    inventory->rejection = "root-device";
    /* UFS uses the SCSI block layer. Extended partitions receive dynamic dev_t
     * numbers, including major 259. Bind the number to sysfs and stat("/")
     * below instead of assuming the legacy SCSI major.
     */
    if (roots != 1 || (require_read_only && !read_only) ||
        !device_number(number, &inventory->major, &inventory->minor) || inventory->major == 0 ||
        major(makedev(inventory->major, inventory->minor)) != inventory->major ||
        minor(makedev(inventory->major, inventory->minor)) != inventory->minor ||
        path_join(devices, inventory->prefix, "/sys/devices") ||
        snprintf(path, sizeof(path), "%s/sys/dev/block/%s", inventory->prefix, number) >= PATH_MAX ||
        !resolve_beneath(path, devices, inventory->root_block))
        return 0;
    inventory->rejection = "root-ufs-path";
    {
        char *component = strstr(inventory->root_block + strlen(devices), "/4804000.");
        char *end = component == NULL ? NULL : strchr(component + 1, '/');

        if (end == NULL || strstr(end, "/block/sd") == NULL)
            return 0;
        memcpy(controller, inventory->root_block, (size_t)(end - inventory->root_block));
        controller[end - inventory->root_block] = '\0';
    }
    inventory->rejection = "root-ufs-driver";
    if (path_join(path, controller, "/driver") ||
        path_join(driver, inventory->prefix, "/sys/bus/platform/drivers/ufshcd-qcom") ||
        realpath(path, controller) == NULL || realpath(driver, path) == NULL || strcmp(controller, path))
        return 0;
    inventory->rejection = "root-partition";
    if (path_join(path, inventory->root_block, "/partition") ||
        read_text(path, expected, sizeof(expected)) < 0 || !decimal(expected, &partition) || partition == 0 ||
        path_join(path, inventory->root_block, "/dev") || !exact_text(path, number) ||
        path_join(path, inventory->root_block, "/uevent") || read_text(path, uevent, sizeof(uevent)) < 0 ||
        !has_line(uevent, "DEVTYPE=partition") || !has_line(uevent, "PARTNAME=userdata"))
        return 0;
    snprintf(expected, sizeof(expected), "PARTN=%u", partition);
    if (!has_line(uevent, expected))
        return 0;
    inventory->rejection = "root-stat";
    if (inventory->prefix[0] == '\0' &&
        (stat("/", &status) < 0 || major(status.st_dev) != inventory->major ||
         minor(status.st_dev) != inventory->minor))
        return 0;
    inventory->rejection = NULL;
    return 1;
}

static int class_device(const struct inventory *inventory, const char *relative, dev_t *device)
{
    char path[PATH_MAX], text[64];
    unsigned int major_number, minor_number;

    if (path_join(path, inventory->prefix, relative) || read_text(path, text, sizeof(text)) < 0 ||
        !device_number(text, &major_number, &minor_number))
        return 0;
    *device = makedev(major_number, minor_number);
    return major(*device) == major_number && minor(*device) == minor_number;
}

static int supplier(const struct inventory *inventory, const char *node,
                     const char *wanted_driver, const char *wanted_compatible, char of_node[PATH_MAX])
{
    char path[PATH_MAX], driver[PATH_MAX], expected[PATH_MAX], base[PATH_MAX];

    if (path_join(path, node, "/driver") || realpath(path, driver) == NULL ||
        path_join(path, inventory->prefix, wanted_driver) || realpath(path, expected) == NULL ||
        strcmp(driver, expected) || path_join(path, node, "/of_node") ||
        path_join(base, inventory->prefix, DT_BASE) || !resolve_beneath(path, base, of_node) ||
        path_join(path, of_node, "/compatible") || !property_has(path, wanted_compatible))
        return 0;
    return 1;
}

static int check_display_memory(const struct inventory *inventory, const char *platform_name)
{
    char path[PATH_MAX], text[65536], *line, *save;
    unsigned int matches = 0;

    /* Platform devices have no resource sysfs attribute. simpledrm claims
     * the platform framebuffer in the standard kernel I/O memory inventory.
     */
    if (path_join(path, inventory->prefix, "/proc/iomem") ||
        read_text(path, text, sizeof(text)) < 0)
        return 0;
    for (line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        unsigned long long first, last;
        char owner[64], extra;

        if (sscanf(line, " %llx-%llx : %63s %c", &first, &last, owner, &extra) == 3 &&
            first == 0x5c000000ULL && last == 0x5cefffffULL) {
            unsigned int bit = !strcmp(owner, platform_name) ? 1u : !strcmp(owner, "simpledrm") ? 2u : 0u;

            if (matches & bit)
                return 0;
            matches |= bit;
        }
    }
    return matches != 0;
}

static int check_display(struct inventory *inventory)
{
    char path[PATH_MAX], node[PATH_MAX], base[PATH_MAX], actual[PATH_MAX], expected[PATH_MAX];

    if (path_join(path, inventory->prefix, "/sys/class/graphics/fb0/name") ||
        !exact_text(path, "simpledrmdrmfb") ||
        path_join(path, inventory->prefix, "/sys/class/graphics/fb0/virtual_size") ||
        !exact_text(path, "1080,2400") ||
        path_join(path, inventory->prefix, "/sys/class/graphics/fb0/bits_per_pixel") || !exact_text(path, "32") ||
        !class_device(inventory, "/sys/class/graphics/fb0/dev", &inventory->devices[0]) ||
        inventory->devices[0] != makedev(29, 0) ||
        path_join(path, inventory->prefix, "/sys/class/graphics/fb0/device") ||
        path_join(base, inventory->prefix, "/sys/devices") || !resolve_beneath(path, base, node) ||
        path_join(path, node, "/driver") || realpath(path, actual) == NULL ||
        path_join(path, inventory->prefix, "/sys/bus/platform/drivers/simple-framebuffer") ||
        realpath(path, expected) == NULL || strcmp(actual, expected))
        return 0;
    /* topaz-bootfb.c registers platform data with this reservation and no of_node. */
    return check_display_memory(inventory, strrchr(node, '/') + 1);
}

static int input_kind(struct inventory *inventory, const char *event)
{
    char path[PATH_MAX], input[PATH_MAX], parent[PATH_MAX], base[PATH_MAX], of_node[PATH_MAX], name[128];
    const uint32_t touch_address[] = { 0x38 }, power_code[] = { 116 }, resin_code[] = { 114 };
    char *end;

    if (snprintf(path, sizeof(path), "%s/sys/class/input/%s/device/name", inventory->prefix, event) >= PATH_MAX ||
        read_text(path, name, sizeof(name)) < 0)
        return 0;
    if (strcmp(name, "Topaz FTS") && strcmp(name, "pm8941_pwrkey") && strcmp(name, "pm8941_resin"))
        return 0;
    if (snprintf(path, sizeof(path), "%s/sys/class/input/%s/device", inventory->prefix, event) >= PATH_MAX ||
        path_join(base, inventory->prefix, "/sys/devices") || !resolve_beneath(path, base, input))
        return -1;
    memcpy(parent, input, strlen(input) + 1);
    end = strrchr(parent, '/');
    if (end == NULL)
        return -1;
    *end = '\0';
    end = strrchr(parent, '/');
    if (end == NULL || strncmp(end + 1, "input", 5))
        return -1;
    *end = '\0';
    if (!strcmp(name, "Topaz FTS")) {
        if (!supplier(inventory, parent, "/sys/bus/i2c/drivers/topaz-fts", "xiaomi,topaz-fts", of_node) ||
            strstr(parent, "/4a88000.") == NULL || strstr(of_node, "/i2c@4a88000/") == NULL ||
            path_join(path, of_node, "/reg") || !exact_cells(path, touch_address, 1))
            return -1;
        return 1;
    }
    if (!supplier(inventory, parent, "/sys/bus/platform/drivers/pm8941-pwrkey",
                  !strcmp(name, "pm8941_pwrkey") ? "qcom,pm8941-pwrkey" : "qcom,pm8941-resin", of_node) ||
        strstr(parent, "/1c40000.") == NULL ||
        path_join(path, of_node, "/linux,code") ||
        !exact_cells(path, !strcmp(name, "pm8941_pwrkey") ? power_code : resin_code, 1))
        return -1;
    /* Both downstream qcom,power-on@800 and upstream pon@800 retain the PON address. */
    end = strrchr(of_node, '/');
    if (end == NULL)
        return -1;
    *end = '\0';
    if (path_join(path, of_node, "/reg"))
        return -1;
    {
        const uint32_t pon_address[] = { 0x800 };
        if (!exact_cells(path, pon_address, 1))
            return -1;
    }
    return !strcmp(name, "pm8941_pwrkey") ? 2 : 3;
}

static int check_inputs(struct inventory *inventory)
{
    char path[PATH_MAX];
    DIR *directory;
    struct dirent *entry;
    unsigned int budget = 128, seen = 0;

    if (path_join(path, inventory->prefix, "/sys/class/input") || (directory = opendir(path)) == NULL)
        return 0;
    while ((entry = readdir(directory)) != NULL) {
        unsigned int event, bit;
        int kind;
        dev_t device;

        if (strncmp(entry->d_name, "event", 5))
            continue;
        if (budget-- == 0 || !decimal(entry->d_name + 5, &event) || event > 255) {
            seen = 0;
            break;
        }
        kind = input_kind(inventory, entry->d_name);
        if (kind == 0)
            continue;
        bit = kind > 0 ? 1u << kind : 0;
        if (kind < 0 || (seen & bit) || inventory->inputs >= 4 ||
            snprintf(path, sizeof(path), "/sys/class/input/%s/dev", entry->d_name) >= PATH_MAX ||
            !class_device(inventory, path, &device) || major(device) != 13 || minor(device) != event + 64) {
            seen = 0;
            break;
        }
        seen |= bit;
        snprintf(inventory->events[inventory->inputs], sizeof(inventory->events[0]), "/dev/input/event%u", event);
        inventory->devices[1 + inventory->inputs++] = device;
    }
    closedir(directory);
    return (seen & 6) == 6;
}

static int check_gpu(struct inventory *inventory)
{
    char path[PATH_MAX], node[PATH_MAX], base[PATH_MAX], actual[PATH_MAX], expected[PATH_MAX];
    char display[PATH_MAX], gpu_driver[PATH_MAX];
    DIR *directory;
    struct dirent *entry;
    unsigned int found = 0, budget = 64;

    memset(inventory->gpu_paths, 0, sizeof(inventory->gpu_paths));
    if (path_join(path, inventory->prefix, "/sys/class/graphics/fb0/device") ||
        path_join(base, inventory->prefix, "/sys/devices") || !resolve_beneath(path, base, display) ||
        path_join(path, inventory->prefix, "/sys/bus/platform/drivers/adreno") ||
        realpath(path, gpu_driver) == NULL ||
        path_join(path, inventory->prefix, "/sys/class/drm") || (directory = opendir(path)) == NULL)
        return 0;
    while ((entry = readdir(directory)) != NULL) {
        unsigned int number, slot, bit;
        const char *digits;
        dev_t device;

        if (!strncmp(entry->d_name, "renderD", 7)) { slot = 0; digits = entry->d_name + 7; }
        else if (!strncmp(entry->d_name, "card", 4)) { slot = 1; digits = entry->d_name + 4; }
        else continue;
        /* Connector entries such as card0-DSI-1 are not DRM device nodes. */
        if (strchr(digits, '-'))
            continue;
        if (budget == 0 || !decimal(digits, &number)) { found = 0; break; }
        --budget;
        if ((slot == 0 && (number < 128 || number > 191)) || (slot == 1 && number > 63))
            continue;
        if (snprintf(path, sizeof(path), "%s/sys/class/drm/%s/device",
                     inventory->prefix, entry->d_name) >= PATH_MAX || !resolve_beneath(path, base, node) ||
            path_join(path, node, "/driver") || realpath(path, actual) == NULL)
            continue;
        if (slot == 1) {
            if (strcmp(node, display))
                continue;
        } else {
            const char *component = strrchr(node, '/');
            if (strcmp(actual, gpu_driver) || component == NULL || strncmp(component, "/5900000.", 9) ||
                path_join(path, node, "/of_node") || path_join(expected, inventory->prefix, DT_BASE) ||
                !resolve_beneath(path, expected, actual) || path_join(path, actual, "/compatible") ||
                !property_has(path, "qcom,adreno-610.1"))
                continue;
        }
        bit = 1u << slot;
        if ((found & bit) || snprintf(path, sizeof(path), "/sys/class/drm/%s/dev", entry->d_name) >= PATH_MAX ||
            !class_device(inventory, path, &device) || major(device) != 226 || minor(device) != number ||
            snprintf(inventory->gpu_paths[slot], sizeof(inventory->gpu_paths[slot]),
                     "/dev/dri/%s", entry->d_name) >= (int)sizeof(inventory->gpu_paths[slot])) {
            found = 0;
            break;
        }
        inventory->gpu_devices[slot] = device;
        found |= bit;
    }
    closedir(directory);
    if (found != 3)
        memset(inventory->gpu_paths, 0, sizeof(inventory->gpu_paths));
    return found == 3;
}

static int account_records(char *passwd_text, char *group_text)
{
    char *line, *save;
    unsigned int uid, gid;
    int found = 0, found_group = 0;

    for (line = strtok_r(passwd_text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *fields[7], *cursor = line;
        for (unsigned int index = 0; index < 7; ++index) {
            fields[index] = strsep(&cursor, ":");
            if (fields[index] == NULL)
                return 0;
        }
        if (cursor != NULL || !*fields[0] || !decimal(fields[2], &uid) || !decimal(fields[3], &gid))
            return 0;
        if (!strcmp(fields[0], "orca") || uid == SESSION_UID) {
            if (++found != 1 || strcmp(fields[0], "orca") || uid != SESSION_UID || gid != SESSION_GID ||
                strcmp(fields[5], "/home/orca") ||
                (strcmp(fields[6], "/bin/false") && strcmp(fields[6], "/sbin/nologin")))
                return 0;
        }
    }
    for (line = strtok_r(group_text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *fields[4], *cursor = line;
        for (unsigned int index = 0; index < 4; ++index) {
            fields[index] = strsep(&cursor, ":");
            if (fields[index] == NULL)
                return 0;
        }
        if (cursor != NULL || !*fields[0] || !decimal(fields[2], &gid))
            return 0;
        if (!strcmp(fields[0], "orca") || gid == SESSION_GID) {
            if (++found_group != 1 || strcmp(fields[0], "orca") || gid != SESSION_GID)
                return 0;
        }
    }
    return found == 1 && found_group == 1;
}

static int check_account(const char *prefix)
{
    char passwd_text[16384], group_text[16384], path[PATH_MAX];
    if (path_join(path, prefix, "/etc/passwd") || read_text(path, passwd_text, sizeof(passwd_text)) < 0 ||
        path_join(path, prefix, "/etc/group") || read_text(path, group_text, sizeof(group_text)) < 0)
        return 0;
    return account_records(passwd_text, group_text);
}

static int pin_device(const char *path, dev_t wanted, int flags, struct grant *grant)
{
    struct stat status;

    grant->descriptor = open(path, flags | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW | O_NOCTTY);
    if (grant->descriptor < 0)
        return -errno;
    if (fstat(grant->descriptor, &status) < 0 || !S_ISCHR(status.st_mode) || status.st_rdev != wanted ||
        status.st_uid != 0 || status.st_mode & (S_ISUID | S_ISGID | 0022))
        return -EACCES;
    grant->owner = status.st_uid;
    grant->group = status.st_gid;
    grant->mode = status.st_mode & 0777;
    return 0;
}

static int device_attributes(struct grant *grants, unsigned int count)
{
    struct fb_var_screeninfo framebuffer;
    struct fb_fix_screeninfo fixed;

    if (ioctl(grants[0].descriptor, FBIOGET_VSCREENINFO, &framebuffer) < 0 ||
        ioctl(grants[0].descriptor, FBIOGET_FSCREENINFO, &fixed) < 0 ||
        framebuffer.xres != 1080 || framebuffer.yres != 2400 || framebuffer.bits_per_pixel != 32 ||
        fixed.type != FB_TYPE_PACKED_PIXELS || fixed.visual != FB_VISUAL_TRUECOLOR ||
        memcmp(fixed.id, "simpledrmdrmfb", 13))
        return 0;
    for (unsigned int index = 1; index < count; ++index) {
        int version;

        if (ioctl(grants[index].descriptor, (int)EVIOCGVERSION, &version) < 0)
            return 0;
    }
    return 1;
}

static int trusted_directory(const char *path, uid_t owner)
{
    struct stat status;

    return lstat(path, &status) == 0 && S_ISDIR(status.st_mode) && status.st_uid == owner &&
           !(status.st_mode & 0022);
}

static int prepare_runtime(void)
{
    struct stat status;
    int parent, lock, session;

    if (!trusted_directory("/run", 0) ||
        (mkdir("/run/orca-topaz", 0711) < 0 && errno != EEXIST) ||
        !trusted_directory("/run/orca-topaz", 0))
        return -1;
    parent = open("/run/orca-topaz", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (parent < 0)
        return -1;
    if (fstat(parent, &status) < 0 || !S_ISDIR(status.st_mode) || status.st_uid != 0 ||
        status.st_mode & 0022 || fchmod(parent, 0711) < 0) {
        close(parent);
        return -1;
    }
    lock = openat(parent, "session.lock", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0 || fstat(lock, &status) < 0 || !S_ISREG(status.st_mode) || status.st_uid != 0 ||
        status.st_nlink != 1 || (status.st_mode & 0777) != 0600 || flock(lock, LOCK_EX | LOCK_NB) < 0)
        goto fail;
    if (mkdirat(parent, "session", 0700) < 0 && errno != EEXIST)
        goto fail;
    session = openat(parent, "session", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (session < 0)
        goto fail;
    if (fstat(session, &status) < 0 || (status.st_uid != 0 && status.st_uid != SESSION_UID) ||
        fchown(session, SESSION_UID, SESSION_GID) < 0 || fchmod(session, 0700) < 0) {
        close(session);
        goto fail;
    }
    close(session);
    close(parent);
    return lock;
fail:
    if (lock >= 0)
        close(lock);
    close(parent);
    return -1;
}

static int drop_privileges(void)
{
    uid_t real_uid, effective_uid, saved_uid;
    gid_t real_gid, effective_gid, saved_gid;

    if (prctl(PR_SET_KEEPCAPS, 0L, 0L, 0L, 0L) < 0 || setgroups(0, NULL) < 0 ||
        setresgid(SESSION_GID, SESSION_GID, SESSION_GID) < 0 ||
        setresuid(SESSION_UID, SESSION_UID, SESSION_UID) < 0 ||
        prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) < 0 ||
        getresuid(&real_uid, &effective_uid, &saved_uid) < 0 ||
        getresgid(&real_gid, &effective_gid, &saved_gid) < 0 || getgroups(0, NULL) != 0 ||
        real_uid != SESSION_UID || effective_uid != SESSION_UID || saved_uid != SESSION_UID ||
        real_gid != SESSION_GID || effective_gid != SESSION_GID || saved_gid != SESSION_GID ||
        prctl(PR_GET_NO_NEW_PRIVS, 0L, 0L, 0L, 0L) != 1)
        return -1;
    return 0;
}

static int await_exec(int descriptor, pid_t child)
{
    struct pollfd pending = { .fd = descriptor, .events = POLLIN };
    siginfo_t ended = { 0 };
    int result, child_error;
    ssize_t count;
    do {
        result = poll(&pending, 1, 3000);
    } while (result < 0 && errno == EINTR && !stopping);
    if (result <= 0 || stopping)
        return -1;
    do {
        count = read(descriptor, &child_error, sizeof(child_error));
    } while (count < 0 && errno == EINTR);
    if (count != 0 || waitid(P_PID, (id_t)child, &ended, WEXITED | WNOHANG | WNOWAIT) < 0 ||
        ended.si_pid == child)
        return -1;
    return 0;
}

static int run_session(struct inventory *inventory)
{
    struct grant grants[7] = { 0 };
    char gpu_render[96], gpu_card[96];
    char *arguments[24] = { "/usr/bin/orca-compositor", "--socket", SESSION_DIRECTORY "/display",
        "--width", "1080", "--height", "2400", "--fbdev", "/dev/fb0" };
    char *environment[] = { "PATH=/usr/bin:/bin", "HOME=/home/orca", "USER=orca", "LOGNAME=orca",
        "LANG=C", "XDG_RUNTIME_DIR=" SESSION_DIRECTORY, NULL, NULL, NULL };
    struct stat status;
    struct sigaction action = { .sa_handler = stop_session };
    unsigned int count = 1 + inventory->inputs, argument = 9;
    int lock = -1, executable = -1, result = 1, child_status = 0;
    int startup[2] = { -1, -1 };
    int console = -1, console_mode = -1, console_changed = 0;
    const char *stage = "account";
    pid_t child = -1, supervisor = getpid();

    for (unsigned int index = 0; index < 7; ++index)
        grants[index].descriptor = -1;
    if (!check_account(inventory->prefix) || !trusted_directory("/dev", 0) || !trusted_directory("/dev/input", 0))
        goto done;
    stage = "executable";
    executable = open("/usr/bin/orca-compositor", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (executable < 0 || fstat(executable, &status) < 0 || !S_ISREG(status.st_mode) ||
        status.st_uid != 0 || !(status.st_mode & 0111) || status.st_mode & (0022 | S_ISUID | S_ISGID))
        goto done;
    stage = "framebuffer-access";
    if (pin_device("/dev/fb0", inventory->devices[0], O_RDWR, &grants[0]) != 0)
        goto done;
    stage = "input-access";
    for (unsigned int index = 0; index < inventory->inputs; ++index) {
        if (pin_device(inventory->events[index], inventory->devices[index + 1], O_RDONLY, &grants[index + 1]) != 0)
            goto done;
        arguments[argument++] = "--input";
        arguments[argument++] = inventory->events[index];
    }
    arguments[argument++] = "--shell";
    arguments[argument++] = "/usr/bin/orca-system-ui";
    arguments[argument] = NULL;
    stage = "device-attributes";
    if (!device_attributes(grants, count))
        goto done;
    stage = "runtime-directory";
    if ((lock = prepare_runtime()) < 0)
        goto done;
    /* GPU access is optional. Retain the checked fbdev path on any failure. */
    if (check_gpu(inventory) && trusted_directory("/dev/dri", 0)) {
        int available = 1;
        for (unsigned int index = 0; index < 2; ++index)
            if (pin_device(inventory->gpu_paths[index], inventory->gpu_devices[index],
                           O_RDWR, &grants[count + index]) != 0)
                available = 0;
        /* Linux DRM_IOCTL_DROP_MASTER. The compositor acquires its own master. */
        if (available && ioctl(grants[count + 1].descriptor, _IO('d', 0x1f), 0) < 0)
            available = 0;
        if (available) {
            snprintf(gpu_render, sizeof(gpu_render), "ORCA_GPU_RENDER_NODE=%s", inventory->gpu_paths[0]);
            snprintf(gpu_card, sizeof(gpu_card), "ORCA_GPU_KMS_CARD=%s", inventory->gpu_paths[1]);
            environment[6] = gpu_render;
            environment[7] = gpu_card;
            count += 2;
        } else {
            for (unsigned int index = 0; index < 2; ++index) {
                if (grants[count + index].descriptor >= 0)
                    close(grants[count + index].descriptor);
                grants[count + index].descriptor = -1;
            }
            fputs("ORCA_NATIVE_GPU_FALLBACK stage=device-access renderer=cpu\n", stderr);
        }
    }
    stage = "console";
    console = open("/dev/tty0", O_RDWR | O_NOCTTY | O_NOFOLLOW | O_CLOEXEC);
    if (console < 0 || fstat(console, &status) < 0 || !S_ISCHR(status.st_mode) ||
        status.st_rdev != makedev(4, 0) || ioctl(console, KDGETMODE, &console_mode) < 0)
        goto done;
    if (console_mode != KD_GRAPHICS) {
        if (ioctl(console, KDSETMODE, KD_GRAPHICS) < 0)
            goto done;
        console_changed = 1;
    }
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    stage = "device-permissions";
    for (unsigned int index = 0; index < count; ++index) {
        grants[index].changed = 1;
        if (fchown(grants[index].descriptor, 0, SESSION_GID) < 0 ||
            fchmod(grants[index].descriptor, index == 0 || index > inventory->inputs ? 0660 : 0440) < 0)
            goto done;
    }
    stage = "exec";
    if (stopping || pipe2(startup, O_CLOEXEC) < 0)
        goto done;
    fflush(NULL);
    child = fork();
    if (child == 0) {
        struct rlimit core_limit = { 0, 0 }, file_limit = { 64, 64 };
        int null_input, child_error;

        close(startup[0]);
        sigaction(SIGTERM, &(struct sigaction){ .sa_handler = SIG_DFL }, NULL);
        sigaction(SIGINT, &(struct sigaction){ .sa_handler = SIG_DFL }, NULL);
        sigaction(SIGHUP, &(struct sigaction){ .sa_handler = SIG_DFL }, NULL);
        if (getppid() != supervisor || setpgid(0, 0) < 0 ||
            setrlimit(RLIMIT_CORE, &core_limit) < 0 || setrlimit(RLIMIT_NOFILE, &file_limit) < 0 ||
            chdir(SESSION_DIRECTORY) < 0)
            goto child_failed;
        null_input = open("/dev/null", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (null_input < 0 || dup2(null_input, STDIN_FILENO) < 0 || drop_privileges() < 0 ||
            prctl(PR_SET_PDEATHSIG, SIGTERM) < 0 || getppid() != supervisor)
            goto child_failed;
        /* Retain only the executable and startup channel through exec setup. */
        if ((executable != 3 && dup3(executable, 3, O_CLOEXEC) < 0) ||
            dup3(startup[1], 4, O_CLOEXEC) < 0)
            goto child_failed;
        startup[1] = 4;
        if (syscall(SYS_close_range, 5u, ~0u, 0u) < 0)
            goto child_failed;
        fexecve(3, arguments, environment);
child_failed:
        child_error = errno ? errno : EACCES;
        if (write(startup[1], &child_error, sizeof(child_error)) < 0)
            _exit(126);
        _exit(125);
    }
    if (child < 0)
        goto done;
    close(startup[1]);
    startup[1] = -1;
    setpgid(child, child);
    if (await_exec(startup[0], child) != 0)
        goto done;
    close(startup[0]);
    startup[0] = -1;
    puts("ORCA_NATIVE_TOPAZ_PROCESS_STARTED uid=1000 gid=1000 renderer=auto fallback=cpu lock=unauthenticated-prototype");
    fflush(stdout);
    stage = "process-exit";
    while (!stopping) {
        siginfo_t ended = { 0 };
        int waited = waitid(P_PID, (id_t)child, &ended, WEXITED | WNOWAIT);
        if (waited == 0 && ended.si_pid == child) {
            result = ended.si_code == CLD_EXITED && ended.si_status == 0 ? 0 : 1;
            break;
        }
        if (waited < 0 && errno != EINTR)
            break;
    }
    if (stopping)
        result = 0;
done:
    if (result != 0)
        fprintf(stderr, "ORCA_NATIVE_TOPAZ_REJECT reason=%s\n", stage);
    if (child > 0) {
        /* Keep the leader unreaped while addressing its process group. */
        kill(-child, SIGTERM);
        for (unsigned int index = 0; index < 100; ++index) {
            siginfo_t ended = { 0 };
            int waited = waitid(P_PID, (id_t)child, &ended, WEXITED | WNOHANG | WNOWAIT);
            if ((waited == 0 && ended.si_pid == child) || (waited < 0 && errno == ECHILD))
                break;
            usleep(20000);
        }
        kill(-child, SIGKILL);
        while (waitpid(child, &child_status, 0) < 0 && errno == EINTR)
            continue;
    }
    if (console_changed && ioctl(console, KDSETMODE, console_mode) < 0) {
        fputs("ORCA_NATIVE_TOPAZ_CONSOLE_RESTORE_FAILED\n", stderr);
        result = 1;
    }
    if (console >= 0)
        close(console);
    for (unsigned int index = 0; index < count; ++index) {
        if (grants[index].changed) {
            int revoke = fchmod(grants[index].descriptor, 0600);
            int owner = fchown(grants[index].descriptor, grants[index].owner, grants[index].group);
            int mode = fchmod(grants[index].descriptor, grants[index].mode);
            if (revoke < 0 || owner < 0 || mode < 0) {
                fputs("ORCA_NATIVE_TOPAZ_PERMISSION_RESTORE_FAILED\n", stderr);
                result = 1;
            }
        }
        if (grants[index].descriptor >= 0)
            close(grants[index].descriptor);
    }
    if (executable >= 0)
        close(executable);
    if (lock >= 0)
        close(lock);
    if (startup[0] >= 0)
        close(startup[0]);
    if (startup[1] >= 0)
        close(startup[1]);
    return result;
}

int main(int argc, char **argv)
{
    struct inventory inventory = { .prefix = "" };
    struct utsname system;
    int run, root_only, fixture = 0;

    if (argc == 2 && !strcmp(argv[1], "--help")) {
        puts("orca-topaz-session --requested | --check-root | --check-session | --run");
        puts("Read-only host inventory uses --check-root or --check-session --fixture DIR.");
        return 0;
    }
    if (argc != 2 && argc != 4)
        return 2;
    run = !strcmp(argv[1], "--run");
    root_only = !strcmp(argv[1], "--check-root");
    if (argc == 4) {
        if (run || strcmp(argv[2], "--fixture") || argv[3][0] != '/' ||
            (!root_only && strcmp(argv[1], "--check-session") && strcmp(argv[1], "--requested")))
            return 2;
        inventory.prefix = argv[3];
        fixture = 1;
    }
    if (!strcmp(argv[1], "--requested")) {
        int opt_in = requested(inventory.prefix);

        return opt_in < 0 ? 1 : opt_in == 0 ? 3 : 0;
    }
    if (!run && !root_only && strcmp(argv[1], "--check-session"))
        return 2;
    if (!fixture && (geteuid() != 0 || uname(&system) < 0 || strcmp(system.machine, "aarch64") ||
                     strstr(system.release, "-orca") == NULL)) {
        fputs("ORCA_NATIVE_TOPAZ_REJECT reason=execution-context\n", stderr);
        return 1;
    }
    if (!check_root(&inventory, root_only)) {
        fprintf(stderr, "ORCA_NATIVE_TOPAZ_REJECT reason=%s\n", inventory.rejection);
        return 1;
    }
    if (root_only) {
        puts(fixture ? "ORCA_TOPAZ_FIXTURE_ROOT_CHECKED" : "ORCA_NATIVE_TOPAZ_ROOT_CHECKED");
        return 0;
    }
    {
        int opt_in = requested(inventory.prefix);

        if (opt_in != 1)
            return opt_in == 0 ? 3 : 1;
    }
    if (!check_display(&inventory)) {
        fputs("ORCA_NATIVE_TOPAZ_REJECT reason=display\n", stderr);
        return 1;
    }
    if (!check_inputs(&inventory)) {
        fputs("ORCA_NATIVE_TOPAZ_REJECT reason=input\n", stderr);
        return 1;
    }
    if (!check_account(inventory.prefix)) {
        fputs("ORCA_NATIVE_TOPAZ_REJECT reason=account\n", stderr);
        return 1;
    }
    if (fixture || !run) {
        printf("%s framebuffer=fb0 inputs=%u gpu_nodes=%s\n", fixture ? "ORCA_TOPAZ_FIXTURE_SESSION_CHECKED" :
               "ORCA_NATIVE_TOPAZ_SESSION_CHECKED", inventory.inputs, check_gpu(&inventory) ? "available" : "unavailable");
        return 0;
    }
    return run_session(&inventory);
}
