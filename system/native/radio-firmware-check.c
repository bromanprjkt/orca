/* SPDX-License-Identifier: GPL-2.0-only */
/* Read-only preflight for the same ELF64 format consumed by the PAS loader. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <linux/soc/qcom/mdt-elf64.h>

#define TOPAZ_MODEM_SIZE 0x6900000U
#define TOPAZ_RESERVED_LIMIT 256

static int read_exact(int descriptor, void *buffer, size_t length)
{
	unsigned char *bytes = buffer, extra;
	ssize_t count;

	while (length) {
		count = read(descriptor, bytes, length);
		if (count < 0 && errno == EINTR)
			continue;
		if (count <= 0)
			return 0;
		bytes += count;
		length -= count;
	}
	do {
		count = read(descriptor, &extra, 1);
	} while (count < 0 && errno == EINTR);
	return count == 0;
}

static int property(int directory, const char *name, void *bytes, size_t size)
{
	int descriptor = openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	int valid;

	if (descriptor < 0)
		return 0;
	valid = read_exact(descriptor, bytes, size);
	close(descriptor);
	return valid;
}

static uint32_t big_endian_32(const unsigned char bytes[4])
{
	return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
	       (uint32_t)bytes[2] << 8 | bytes[3];
}

static int reservation(const char *tree, uint64_t *base)
{
	unsigned char handle[4], candidate[4], reg[16], cells[4], empty;
	int root = -1, reserved = -1, node, count = 0, matches = 0, valid = 0;
	struct dirent *entry;
	DIR *directory = NULL;

	root = open(tree, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
	if (root < 0 || !property(root, "soc/remoteproc-mss@6080000/memory-region", handle, sizeof(handle)) ||
	    !big_endian_32(handle))
		goto out;
	reserved = openat(root, "reserved-memory", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
	if (reserved < 0 || !property(reserved, "#address-cells", cells, sizeof(cells)) ||
	    big_endian_32(cells) != 2 || !property(reserved, "#size-cells", cells, sizeof(cells)) ||
	    big_endian_32(cells) != 2)
		goto out;
	directory = fdopendir(dup(reserved));
	if (!directory)
		goto out;
	for (;;) {
		errno = 0;
		entry = readdir(directory);
		if (!entry) {
			if (errno)
				goto out;
			break;
		}
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;
		if (++count > TOPAZ_RESERVED_LIMIT)
			goto out;
		node = openat(reserved, entry->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
		if (node < 0)
			continue;
		if (!property(node, "phandle", candidate, sizeof(candidate)) &&
		    !property(node, "linux,phandle", candidate, sizeof(candidate))) {
			close(node);
			continue;
		}
		if (memcmp(handle, candidate, sizeof(handle))) {
			close(node);
			continue;
		}
		if (!property(node, "reg", reg, sizeof(reg)) || !property(node, "no-map", &empty, 0)) {
			close(node);
			goto out;
		}
		close(node);
		if (++matches != 1 || big_endian_32(reg + 8) ||
		    big_endian_32(reg + 12) != TOPAZ_MODEM_SIZE)
			goto out;
		*base = (uint64_t)big_endian_32(reg) << 32 | big_endian_32(reg + 4);
		if (!*base || (*base & 4095) || *base > UINT64_MAX - TOPAZ_MODEM_SIZE)
			goto out;
	}
	valid = matches == 1;
out:
	if (directory)
		closedir(directory);
	if (reserved >= 0)
		close(reserved);
	if (root >= 0)
		close(root);
	return valid && matches == 1;
}

static unsigned char *metadata(int directory, size_t *size)
{
	struct stat status;
	unsigned char *bytes = NULL;
	int descriptor = openat(directory, "modem.mdt", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);

	if (descriptor < 0)
		return NULL;
	if (fstat(descriptor, &status) || !S_ISREG(status.st_mode) ||
	    status.st_size <= 0 || status.st_size > TOPAZ_MODEM_SIZE)
		goto out;
	*size = status.st_size;
	bytes = malloc(*size);
	if (bytes && !read_exact(descriptor, bytes, *size)) {
		free(bytes);
		bytes = NULL;
	}
out:
	close(descriptor);
	return bytes;
}

static int split_segment(int directory, unsigned int index, uint64_t size)
{
	struct stat status;
	char name[16];
	int descriptor, valid;

	if (index >= QCOM_MDT64_MAX_SEGMENTS || !size || size > TOPAZ_MODEM_SIZE)
		return 0;
	snprintf(name, sizeof(name), "modem.b%02u", index);
	descriptor = openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (descriptor < 0)
		return 0;
	valid = !fstat(descriptor, &status) && S_ISREG(status.st_mode) &&
		status.st_size >= 0 && (uint64_t)status.st_size == size;
	close(descriptor);
	return valid;
}

static int complete_image(int directory, const unsigned char *bytes, size_t size, uint64_t base)
{
	struct qcom_mdt64_image image;
	struct qcom_mdt64_segment hash, segment;
	unsigned int index;

	if (!qcom_mdt64_parse(bytes, size, base, TOPAZ_MODEM_SIZE, &image))
		return 0;
	qcom_mdt64_segment(&image, image.hash_segment, &hash);
	if (image.header_size + image.hash_size != size &&
	    !qcom_mdt64_range(hash.offset, hash.filesz, size) &&
	    !split_segment(directory, image.hash_segment, image.hash_size))
		return 0;
	if (!image.split)
		return 1;
	for (index = 0; index < image.count; index++) {
		qcom_mdt64_segment(&image, index, &segment);
		if (qcom_mdt64_loadable(&segment) && segment.filesz &&
		    !split_segment(directory, index, segment.filesz))
			return 0;
	}
	return 1;
}

int main(int argc, char **argv)
{
	unsigned char *bytes;
	uint64_t base = 0;
	size_t size = 0;
	int directory, valid;

	if (argc != 3 || !reservation(argv[2], &base)) {
		fputs("ORCA modem reservation validation failed\n", stderr);
		return 1;
	}
	directory = open(argv[1], O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
	if (directory < 0)
		return 1;
	bytes = metadata(directory, &size);
	valid = bytes && complete_image(directory, bytes, size, base);
	free(bytes);
	close(directory);
	if (!valid) {
		fputs("ORCA modem metadata or split files incomplete\n", stderr);
		return 1;
	}
	puts("ORCA modem loader metadata and split file sizes validated");
	return 0;
}
