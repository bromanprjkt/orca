/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TEST_XZ_CONFIG_H
#define ORCA_TEST_XZ_CONFIG_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <linux/xz.h>

#define XZ_INTERNAL_CRC32 1
#define XZ_DEC_ARM64
#define XZ_DEC_DYNALLOC
#define kmalloc_obj(type) malloc(sizeof(type))
#define kfree(ptr) free(ptr)
#define vmalloc(size) malloc(size)
#define vfree(ptr) free(ptr)
#define memeq(a, b, size) (memcmp(a, b, size) == 0)
#define memzero(ptr, size) memset(ptr, 0, size)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define fallthrough __attribute__((fallthrough))

static inline uint32_t get_unaligned_le32(const void *ptr)
{
	const uint8_t *p = ptr;

	return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
	       (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline void put_unaligned_le32(uint32_t value, void *ptr)
{
	uint8_t *p = ptr;

	p[0] = value;
	p[1] = value >> 8;
	p[2] = value >> 16;
	p[3] = value >> 24;
}

#define get_le32(ptr) get_unaligned_le32(ptr)
#endif
