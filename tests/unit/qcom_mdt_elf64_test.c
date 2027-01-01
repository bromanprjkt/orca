/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/soc/qcom/mdt-elf64.h>

#define __iomem
#define __force
#define GFP_KERNEL 0
typedef uint64_t phys_addr_t;
struct device { int unused; };
struct firmware { size_t size; const unsigned char *data; };
struct qcom_pas_context { struct device *dev; unsigned int pas_id; phys_addr_t mem_phys; size_t mem_size; };

static unsigned char data[8192], memory[65536], expected_metadata[512];
static struct device device;
static struct qcom_pas_context context = { &device, 4, 0x4ab00000, sizeof(memory) };
static unsigned int init_calls, setup_calls, map_calls, unmap_calls, read_calls;
static size_t expected_size;
static int failure;
enum { FAIL_INIT = 1, FAIL_SETUP, FAIL_MAP, FAIL_READ, FAIL_SHORT };

static void *kmalloc(size_t size, int flags)
{
	(void)flags;
	return malloc(size);
}

static char *kstrdup(const char *text, int flags)
{
	(void)flags;
	return strdup(text);
}

#define kfree free

static int request_firmware_into_buf(const struct firmware **firmware, const char *name,
				     struct device *dev, void *target, size_t size)
{
	static struct firmware result;
	unsigned int index;
	const char *suffix = strrchr(name, 46);

	assert(dev == &device && suffix && strlen(suffix) == 4);
	assert(sscanf(suffix, ".b%2u", &index) == 1);
	assert(index == 1 || index == 2);
	read_calls++;
	if (failure == FAIL_READ)
		return -ENOENT;
	memset(target, index == 1 ? 0xa5 : 0x5a, size);
	result.size = size - (failure == FAIL_SHORT);
	result.data = target;
	*firmware = &result;
	return 0;
}

static void release_firmware(const struct firmware *firmware)
{
	assert(firmware);
}

static int qcom_pas_init_image(unsigned int pas_id, const void *metadata, size_t size,
			       struct qcom_pas_context *ctx)
{
	assert(ctx == &context && pas_id == 4);
	assert(size == expected_size && !memcmp(metadata, expected_metadata, size));
	init_calls++;
	return failure == FAIL_INIT ? -EACCES : 0;
}

static int qcom_pas_mem_setup(unsigned int pas_id, phys_addr_t base, size_t size)
{
	assert(pas_id == 4 && base == context.mem_phys && size == 4096);
	setup_calls++;
	return failure == FAIL_SETUP ? -EIO : 0;
}

static void *qcom_pas_ctx_map(struct qcom_pas_context *ctx)
{
	assert(ctx == &context);
	map_calls++;
	return failure == FAIL_MAP ? NULL : memory;
}

static void iounmap(void *mapping)
{
	assert(mapping == memory);
	unmap_calls++;
}

#include "mdt-loader-elf64.h"

static void put(unsigned int offset, uint64_t value, unsigned int bytes)
{
	unsigned int i;

	assert(offset + bytes <= sizeof(data));
	for (i = 0; i < bytes; i++)
		data[offset + i] = value >> (8 * i);
}

static unsigned int ph(unsigned int index)
{
	return QCOM_MDT64_HEADER_SIZE + index * QCOM_MDT64_PHDR_SIZE;
}

static void prepare(unsigned int count)
{
	unsigned int header = ph(count);

	memset(data, 0, sizeof(data));
	memset(memory, 0xcc, sizeof(memory));
	data[0] = 0x7f; data[1] = 0x45; data[2] = 0x4c; data[3] = 0x46;
	data[4] = 2; data[5] = 1; data[6] = 1;
	put(20, 1, 4);
	put(32, QCOM_MDT64_HEADER_SIZE, 8);
	put(52, QCOM_MDT64_HEADER_SIZE, 2);
	put(54, QCOM_MDT64_PHDR_SIZE, 2);
	put(56, count, 2);
	put(ph(0) + 32, header, 8);
	put(ph(1), QCOM_MDT64_LOAD, 4);
	put(ph(1) + 4, QCOM_MDT64_TYPE_HASH, 4);
	put(ph(1) + 8, header, 8);
	put(ph(1) + 32, 32, 8);
	put(ph(1) + 40, 32, 8);
	put(ph(2), QCOM_MDT64_LOAD, 4);
	put(ph(2) + 4, QCOM_MDT64_RELOCATABLE, 4);
	put(ph(2) + 8, 4096, 8);
	put(ph(2) + 24, 0x100000000ULL, 8);
	put(ph(2) + 32, 16, 8);
	put(ph(2) + 40, 32, 8);
	memset(data + header, 0xa5, 32);
	memset(data + 4096, 0x5a, 16);
	init_calls = setup_calls = map_calls = unmap_calls = read_calls = 0;
	failure = 0;
}

static int valid(size_t size)
{
	struct qcom_mdt64_image image;

	return qcom_mdt64_parse(data, size, context.mem_phys, context.mem_size, &image);
}

static void metadata(unsigned int count)
{
	expected_size = ph(count) + 32;
	assert(expected_size <= sizeof(expected_metadata));
	memcpy(expected_metadata, data, expected_size);
}

static void check_loader(void)
{
	const struct firmware fw = { sizeof(data), data };
	struct firmware split = { ph(3) + 32, data };
	phys_addr_t relocation = 0;
	unsigned int i;

	prepare(3);
	metadata(3);
	assert(!qcom_mdt64_pas_load(&context, &fw, "qcom/xiaomi/topaz/modem.mdt", &relocation));
	assert(init_calls == 1 && setup_calls == 1 && map_calls == 1 && unmap_calls == 1 && !read_calls);
	assert(relocation == 0x100000000ULL);
	for (i = 0; i < sizeof(memory); i++)
		assert(memory[i] == (i < 16 ? 0x5a : i < 32 ? 0 : 0xcc));
	prepare(3);
	metadata(3);
	assert(!qcom_mdt64_pas_load(&context, &split, "modem.mdt", NULL));
	assert(read_calls == 1 && init_calls == 1 && unmap_calls == 1);
	prepare(3);
	metadata(3);
	split.size = ph(3);
	assert(!qcom_mdt64_pas_load(&context, &split, "modem.mdt", NULL));
	assert(read_calls == 2 && init_calls == 1);
	for (i = FAIL_INIT; i <= FAIL_SHORT; i++) {
		prepare(3);
		metadata(3);
		failure = i;
		assert(qcom_mdt64_pas_load(&context, &split, "modem.mdt", NULL) < 0);
		assert(map_calls == (i == FAIL_MAP));
		assert(!unmap_calls);
		if (i == FAIL_READ || i == FAIL_SHORT)
			assert(!init_calls && !setup_calls);
	}
	prepare(3);
	metadata(3);
	failure = FAIL_READ;
	split.size = ph(3) + 32;
	assert(qcom_mdt64_pas_load(&context, &split, "modem.mdt", NULL) == -ENOENT);
	assert(init_calls == 1 && unmap_calls == 1);
	prepare(3);
	metadata(3);
	assert(qcom_mdt64_pas_load(&context, &split, "modem.bin", NULL) == -EINVAL);
	assert(qcom_mdt64_split_segment(&device, "x", 1, memory, 1) == -EINVAL);
	assert(qcom_mdt64_split_segment(&device, "modem.mdt", 100, memory, 1) == -EINVAL);
}

static void check_parser(void)
{
	static const struct { unsigned int offset, bytes; uint64_t value; } invalid[] = {
		{ 0, 1, 0 }, { 4, 1, 1 }, { 5, 1, 2 }, { 6, 1, 0 }, { 20, 4, 0 },
		{ 32, 8, ~0ULL }, { 32, 8, 32 }, { 52, 2, 52 }, { 54, 2, 32 },
		{ 56, 2, 0 }, { 56, 2, 101 }, { 58, 2, 32 }, { 60, 2, 100 },
		{ 40, 8, ~0ULL },
	};
	struct qcom_mdt64_image image;
	unsigned int i;

	prepare(3);
	assert(valid(sizeof(data)) && valid(ph(3) + 32));
	for (i = 0; i < ph(3); i++)
		assert(!valid(i));
	for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		prepare(3);
		put(invalid[i].offset, invalid[i].value, invalid[i].bytes);
		if (invalid[i].offset == 40) { put(58, 64, 2); put(60, 1, 2); }
		assert(!valid(sizeof(data)));
	}
	prepare(3);
	assert(!qcom_mdt64_parse(NULL, sizeof(data), 1, sizeof(memory), &image));
	assert(!qcom_mdt64_parse(data, sizeof(data), 0, sizeof(memory), &image));
	assert(!qcom_mdt64_parse(data, sizeof(data), ~0ULL - 4, 8, &image));
	assert(!qcom_mdt64_parse(data, sizeof(data), 1, 0, &image));
	assert(!qcom_mdt64_parse(data, sizeof(data), 1, sizeof(memory), NULL));
	prepare(3); put(ph(0), 1, 4); assert(!valid(sizeof(data)));
	prepare(3); put(ph(0) + 32, 64, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(0) + 32, sizeof(data) + 1, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(1) + 4, 0, 4); assert(!valid(sizeof(data)));
	prepare(3); put(ph(1) + 32, 0, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(1) + 32, ~0ULL, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 4, QCOM_MDT64_TYPE_HASH, 4); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2), 0, 4); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 8, ~0ULL - 8, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 24, ~0ULL - 8, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 24, ~0ULL - 4090, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 32, 33, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 40, sizeof(memory) + 1, 8); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 4, 0, 4); assert(!valid(sizeof(data)));
	prepare(3); put(ph(2) + 4, 0, 4); put(ph(2) + 24, context.mem_phys, 8);
	assert(valid(sizeof(data)));
	prepare(4);
	memcpy(data + ph(3), data + ph(2), QCOM_MDT64_PHDR_SIZE);
	put(ph(3) + 24, 0x100000010ULL, 8);
	assert(!valid(sizeof(data)));
	put(ph(3) + 24, 0x100000020ULL, 8);
	assert(valid(sizeof(data)));
	put(ph(3) + 24, 0x100010000ULL, 8);
	assert(!valid(sizeof(data)));
	/* Deliberately unaligned firmware input must retain the same bounds. */
	prepare(3);
	memmove(data + 1, data, ph(3) + 32);
	assert(qcom_mdt64_parse(data + 1, ph(3) + 32, context.mem_phys, context.mem_size, &image));
}

int main(void)
{
	check_parser();
	check_loader();
	puts("MDT ELF64 parser and PAS loading tests passed");
	return 0;
}
