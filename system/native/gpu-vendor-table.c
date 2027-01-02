/* Read-only liblp metadata reader for one device-local vendor partition.
 * Format references are pinned in build/firmware/native-tools.json.
 * Checksums detect corruption. PAS still authenticates the ZAP shader.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/fs.h>
#include <openssl/evp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_METADATA (1024u * 1024u)
#define MAX_EXTENTS 128u
#define MAX_DEVICE_BYTES (UINT64_C(8) * 1024 * 1024 * 1024 * 1024)

_Static_assert(sizeof(int) == 4, "Linux ioctl request width");

struct geometry { uint32_t maximum, slots, block; };
struct table { uint32_t offset, count, size; };
struct extent { uint64_t start, size; };
struct result { struct extent extents[MAX_EXTENTS]; uint32_t count; };

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t le64(const uint8_t *p)
{
    return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32;
}

static int zeros(const uint8_t *p, size_t length)
{
    for (size_t i = 0; i < length; ++i)
        if (p[i])
            return 0;
    return 1;
}

static int checksum(uint8_t *bytes, size_t size, size_t offset, const uint8_t *wanted)
{
    uint8_t saved[32], actual[32];
    unsigned int length = 0;
    int okay;

    if (offset != SIZE_MAX) {
        if (offset > size || size - offset < 32)
            return 0;
        memcpy(saved, bytes + offset, 32);
        memset(bytes + offset, 0, 32);
    }
    okay = EVP_Digest(bytes, size, actual, &length, EVP_sha256(), NULL) == 1 && length == 32;
    if (offset != SIZE_MAX)
        memcpy(bytes + offset, saved, 32);
    return okay && memcmp(actual, wanted, 32) == 0;
}

static int read_at(int fd, uint64_t device_size, uint64_t offset, uint8_t *bytes, size_t count)
{
    if (offset > device_size || count > device_size - offset)
        return 0;
    while (count) {
        ssize_t done = pread(fd, bytes, count, (off_t)offset);
        if (done < 0 && errno == EINTR)
            continue;
        if (done <= 0)
            return 0;
        bytes += done;
        offset += (uint64_t)done;
        count -= (size_t)done;
    }
    return 1;
}

static int geometry_at(int fd, uint64_t size, uint64_t offset, struct geometry *geometry)
{
    uint8_t bytes[52], expected[32];

    if (!read_at(fd, size, offset, bytes, sizeof(bytes)) || le32(bytes) != 0x616c4467u ||
        le32(bytes + 4) != sizeof(bytes))
        return 0;
    memcpy(expected, bytes + 8, 32);
    if (!checksum(bytes, sizeof(bytes), 8, expected))
        return 0;
    geometry->maximum = le32(bytes + 40);
    geometry->slots = le32(bytes + 44);
    geometry->block = le32(bytes + 48);
    return geometry->maximum >= 512 && geometry->maximum <= MAX_METADATA &&
           geometry->maximum % 512 == 0 && geometry->slots >= 1 && geometry->slots <= 4 &&
           geometry->block >= 512 && geometry->block <= 65536 &&
           (geometry->block & (geometry->block - 1)) == 0 &&
           UINT64_C(12288) + (uint64_t)geometry->maximum * geometry->slots * 2 < size;
}

static int valid_name(const uint8_t *name)
{
    size_t length = 0;
    while (length < 36 && name[length]) {
        uint8_t byte = name[length++];
        if (!((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
              (byte >= '0' && byte <= '9') || byte == '_'))
            return 0;
    }
    return length > 0 && (length == 36 || zeros(name + length, 36 - length));
}

static int equals_name(const uint8_t *bytes, const char *name)
{
    size_t length = strlen(name);
    return length < 36 && !memcmp(bytes, name, length) && zeros(bytes + length, 36 - length);
}

static int table_descriptors(const uint8_t *header, uint32_t total, struct table tables[4])
{
    static const uint32_t sizes[] = { 52, 24, 48, 64 };
    static const uint32_t limits[] = { 128, 4096, 128, 1 };
    uint64_t sum = 0;
    for (unsigned int i = 0; i < 4; ++i) {
        const uint8_t *record = header + 80 + i * 12;
        struct table *table = &tables[i];
        uint64_t bytes;
        table->offset = le32(record);
        table->count = le32(record + 4);
        table->size = le32(record + 8);
        bytes = (uint64_t)table->count * table->size;
        if (!table->count || table->count > limits[i] || table->size != sizes[i] ||
            table->offset > total || bytes > total - table->offset)
            return 0;
        for (unsigned int j = 0; j < i; ++j) {
            uint64_t end = (uint64_t)tables[j].offset + (uint64_t)tables[j].count * tables[j].size;
            if (table->offset < end && (uint64_t)table->offset + bytes > tables[j].offset)
                return 0;
        }
        sum += bytes;
    }
    return sum == total;
}

static int parse_tables(const uint8_t *bytes, const struct table tables[4],
                        const struct geometry *geometry, uint64_t device_size,
                        const char *partition, struct result *result)
{
    const uint8_t *block = bytes + tables[3].offset, *selected = NULL;
    uint64_t first = le64(block), limit = device_size / 512;
    uint64_t reserved = UINT64_C(12288) + (uint64_t)geometry->maximum * geometry->slots * 2;

    if (le64(block + 16) != device_size || !equals_name(block + 24, "super") ||
        le32(block + 60) != 0 || first < (reserved + 511) / 512 || first >= limit)
        return 0;
    for (uint32_t i = 0; i < tables[2].count; ++i) {
        const uint8_t *group = bytes + tables[2].offset + (size_t)i * 48;
        if (!valid_name(group) || le32(group + 36) & ~1u || le64(group + 40) > device_size)
            return 0;
    }
    for (uint32_t i = 0; i < tables[0].count; ++i) {
        const uint8_t *record = bytes + tables[0].offset + (size_t)i * 52;
        uint32_t start = le32(record + 40), count = le32(record + 44);
        if (!valid_name(record) || le32(record + 36) & ~15u || start > tables[1].count ||
            count > tables[1].count - start || le32(record + 48) >= tables[2].count)
            return 0;
        for (uint32_t j = 0; j < i; ++j)
            if (!memcmp(record, bytes + tables[0].offset + (size_t)j * 52, 36))
                return 0;
        if (equals_name(record, partition))
            selected = record;
    }
    if (selected == NULL || le32(selected + 36) != 1)
        return 0;
    result->count = le32(selected + 44);
    if (!result->count || result->count > MAX_EXTENTS)
        return 0;
    {
        uint64_t logical = 0;
        for (uint32_t i = 0; i < result->count; ++i) {
            uint32_t index = le32(selected + 40) + i;
            const uint8_t *record = bytes + tables[1].offset + (size_t)index * 24;
            struct extent *extent = &result->extents[i];
            extent->size = le64(record);
            extent->start = le64(record + 12);
            if (!extent->size || le32(record + 8) != 0 || le32(record + 20) != 0 ||
                extent->start < first || extent->start >= limit || extent->size > limit - extent->start ||
                logical > limit || extent->size > limit - logical ||
                extent->size % (geometry->block / 512) || extent->start % (geometry->block / 512))
                return 0;
            for (uint32_t j = 0; j < i; ++j)
                if (extent->start < result->extents[j].start + result->extents[j].size &&
                    extent->start + extent->size > result->extents[j].start)
                    return 0;
            logical += extent->size;
        }
    }
    return 1;
}

static int metadata_at(int fd, uint64_t size, uint64_t offset, const struct geometry *geometry,
                       const char *partition, struct result *result)
{
    uint8_t header[256], expected[32], *bytes = NULL;
    struct table tables[4];
    uint32_t header_size, table_size;
    uint16_t minor;
    int okay = 0;
    if (!read_at(fd, size, offset, header, 128) || le32(header) != 0x414c5030u ||
        le16(header + 4) != 10 || (minor = le16(header + 6)) > 2)
        return 0;
    header_size = le32(header + 8);
    if (header_size != (minor < 2 ? 128u : 256u) ||
        !read_at(fd, size, offset, header, header_size) ||
        (minor >= 2 && (le32(header + 128) & ~1u || !zeros(header + 132, 124))))
        return 0;
    memcpy(expected, header + 12, 32);
    table_size = le32(header + 44);
    if (!checksum(header, header_size, 12, expected) || header_size > geometry->maximum ||
        table_size > geometry->maximum - header_size || !table_descriptors(header, table_size, tables))
        return 0;
    bytes = malloc(table_size);
    if (bytes == NULL)
        return 0;
    if (read_at(fd, size, offset + header_size, bytes, table_size) &&
        checksum(bytes, table_size, SIZE_MAX, header + 48))
        okay = parse_tables(bytes, tables, geometry, size, partition, result);
    free(bytes);
    return okay;
}

static int device_path(const char *value)
{
    const char *next;
    if (strncmp(value, "/dev/sd", 7))
        return 0;
    next = value + 7;
    if (*next < 'a' || *next > 'z')
        return 0;
    while (*next >= 'a' && *next <= 'z')
        ++next;
    if (*next < '1' || *next > '9')
        return 0;
    while (*next >= '0' && *next <= '9')
        ++next;
    return *next == '\0';
}

int main(int argc, char **argv)
{
    struct geometry geometry;
    struct result result;
    struct stat status;
    const char *partition, *path, *backing;
    uint64_t size, logical = 0;
    unsigned int slot;
    int descriptor = -1, okay = 0, fixture;
    if (argc != 4 || (strcmp(argv[1], "--slot=0") && strcmp(argv[1], "--slot=1")) ||
        (strcmp(argv[2], "--partition=vendor_a") && strcmp(argv[2], "--partition=vendor_b")))
        return 2;
    slot = (unsigned int)(argv[1][7] - '0');
    partition = argv[2] + 12;
    fixture = !strncmp(argv[3], "--image=", 8);
    if (!fixture && strncmp(argv[3], "--device=", 9))
        return 2;
    path = argv[3] + (fixture ? 8 : 9);
    backing = fixture ? "/dev/sda1" : path;
    if (!*path || (!fixture && !device_path(path)))
        return 2;
    descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (descriptor < 0 || fstat(descriptor, &status) < 0)
        goto done;
    if (fixture) {
        if (!S_ISREG(status.st_mode) || status.st_size < 0)
            goto done;
        size = (uint64_t)status.st_size;
    } else if (!S_ISBLK(status.st_mode) || ioctl(descriptor, (int)BLKGETSIZE64, &size) < 0) {
        goto done;
    }
    if (size < 16384 || size > MAX_DEVICE_BYTES || size % 512 ||
        (!geometry_at(descriptor, size, 4096, &geometry) && !geometry_at(descriptor, size, 8192, &geometry)) ||
        slot >= geometry.slots)
        goto done;
    for (unsigned int copy = 0; copy < 2; ++copy) {
        uint64_t offset = UINT64_C(12288) + (uint64_t)geometry.maximum *
                          (slot + copy * geometry.slots);
        if (metadata_at(descriptor, size, offset, &geometry, partition, &result)) {
            okay = 1;
            break;
        }
    }
    if (okay) {
        for (uint32_t i = 0; i < result.count; ++i) {
            printf("%" PRIu64 " %" PRIu64 " linear %s %" PRIu64 "\n", logical,
                   result.extents[i].size, backing, result.extents[i].start);
            logical += result.extents[i].size;
        }
        okay = fflush(stdout) == 0;
    }
done:
    if (descriptor >= 0)
        close(descriptor);
    if (!okay)
        fputs("ORCA native GPU vendor metadata unavailable\n", stderr);
    return okay ? 0 : 1;
}
