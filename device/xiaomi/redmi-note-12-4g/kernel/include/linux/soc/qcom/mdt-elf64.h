/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef QCOM_MDT_ELF64_H
#define QCOM_MDT_ELF64_H

#ifdef __KERNEL__
#include <linux/types.h>
typedef __u64 qcom_mdt64_u64;
typedef __u32 qcom_mdt64_u32;
#else
#include <stddef.h>
#include <stdint.h>
typedef uint64_t qcom_mdt64_u64;
typedef uint32_t qcom_mdt64_u32;
#endif

/* Qualcomm split MDT metadata retains the original ELF header and hash bytes. */
#define QCOM_MDT64_HEADER_SIZE 64
#define QCOM_MDT64_PHDR_SIZE 56
/* Split segments use the device firmware namespace .b00 through .b99. */
#define QCOM_MDT64_MAX_SEGMENTS 100
#define QCOM_MDT64_LOAD 1
#define QCOM_MDT64_TYPE_MASK (7U << 24)
#define QCOM_MDT64_TYPE_HASH (2U << 24)
#define QCOM_MDT64_RELOCATABLE (1U << 27)

struct qcom_mdt64_segment {
	qcom_mdt64_u64 offset, paddr, filesz, memsz;
	qcom_mdt64_u32 type, flags;
};

struct qcom_mdt64_image {
	const unsigned char *data;
	size_t size, header_size, hash_size;
	qcom_mdt64_u64 phoff, min_addr, max_addr, reloc_base;
	unsigned int count, hash_segment;
	int split, relocatable;
};

static inline qcom_mdt64_u64 qcom_mdt64_le(const unsigned char *data, unsigned int bytes)
{
	qcom_mdt64_u64 value = 0;
	unsigned int i;

	for (i = 0; i < bytes; i++)
		value |= (qcom_mdt64_u64)data[i] << (8 * i);
	return value;
}

static inline int qcom_mdt64_range(qcom_mdt64_u64 offset, qcom_mdt64_u64 size, qcom_mdt64_u64 limit)
{
	return offset <= limit && size <= limit - offset;
}

static inline void qcom_mdt64_segment(const struct qcom_mdt64_image *image,
				      unsigned int index, struct qcom_mdt64_segment *segment)
{
	const unsigned char *data = image->data + image->phoff + index * QCOM_MDT64_PHDR_SIZE;

	segment->type = qcom_mdt64_le(data, 4);
	segment->flags = qcom_mdt64_le(data + 4, 4);
	segment->offset = qcom_mdt64_le(data + 8, 8);
	segment->paddr = qcom_mdt64_le(data + 24, 8);
	segment->filesz = qcom_mdt64_le(data + 32, 8);
	segment->memsz = qcom_mdt64_le(data + 40, 8);
}

static inline int qcom_mdt64_loadable(const struct qcom_mdt64_segment *segment)
{
	return segment->type == QCOM_MDT64_LOAD && segment->memsz &&
	       (segment->flags & QCOM_MDT64_TYPE_MASK) != QCOM_MDT64_TYPE_HASH;
}

/* Validate every range before PAS sees metadata or any carveout is mapped. */
static inline int qcom_mdt64_parse(const unsigned char *data, size_t size,
				  qcom_mdt64_u64 mem_phys, qcom_mdt64_u64 mem_size,
				  struct qcom_mdt64_image *image)
{
	struct qcom_mdt64_segment segment, earlier, header, hash;
	qcom_mdt64_u64 shoff, shsize, phend, end;
	unsigned int shnum, shentsize, i, j, loadable = 0;

	if (!data || !image || size < QCOM_MDT64_HEADER_SIZE || !mem_phys || !mem_size ||
	    !qcom_mdt64_range(mem_phys, mem_size, ~(qcom_mdt64_u64)0) ||
	    data[0] != 0x7f || data[1] != 0x45 || data[2] != 0x4c || data[3] != 0x46 ||
	    data[4] != 2 || data[5] != 1 || data[6] != 1 ||
	    qcom_mdt64_le(data + 20, 4) != 1 ||
	    qcom_mdt64_le(data + 52, 2) != QCOM_MDT64_HEADER_SIZE ||
	    qcom_mdt64_le(data + 54, 2) != QCOM_MDT64_PHDR_SIZE)
		return 0;
	image->data = data;
	image->size = size;
	image->phoff = qcom_mdt64_le(data + 32, 8);
	image->count = qcom_mdt64_le(data + 56, 2);
	if (image->count < 2 || image->count > QCOM_MDT64_MAX_SEGMENTS ||
	    image->phoff < QCOM_MDT64_HEADER_SIZE ||
	    !qcom_mdt64_range(image->phoff, (qcom_mdt64_u64)image->count * QCOM_MDT64_PHDR_SIZE, size))
		return 0;
	phend = image->phoff + (qcom_mdt64_u64)image->count * QCOM_MDT64_PHDR_SIZE;
	shoff = qcom_mdt64_le(data + 40, 8);
	shentsize = qcom_mdt64_le(data + 58, 2);
	shnum = qcom_mdt64_le(data + 60, 2);
	shsize = (qcom_mdt64_u64)shnum * QCOM_MDT64_HEADER_SIZE;
	if ((shentsize || shnum) &&
	    (shentsize != QCOM_MDT64_HEADER_SIZE || !qcom_mdt64_range(shoff, shsize, size)))
		return 0;
	image->min_addr = ~(qcom_mdt64_u64)0;
	image->max_addr = 0;
	image->hash_segment = 0;
	image->split = 0;
	image->relocatable = 0;
	for (i = 0; i < image->count; i++) {
		qcom_mdt64_segment(image, i, &segment);
		if (!qcom_mdt64_range(segment.offset, segment.filesz, ~(qcom_mdt64_u64)0))
			return 0;
		if (segment.filesz && !qcom_mdt64_range(segment.offset, segment.filesz, size))
			image->split = 1;
		if ((segment.flags & QCOM_MDT64_TYPE_MASK) == QCOM_MDT64_TYPE_HASH) {
			if (!i || image->hash_segment || !segment.filesz)
				return 0;
			image->hash_segment = i;
			continue;
		}
		if (segment.type != QCOM_MDT64_LOAD)
			continue;
		if (segment.filesz > segment.memsz ||
		    !qcom_mdt64_range(segment.paddr, segment.memsz, ~(qcom_mdt64_u64)0))
			return 0;
		if (!qcom_mdt64_loadable(&segment))
			continue;
		end = segment.paddr + segment.memsz;
		if (!qcom_mdt64_range(end, 4095, ~(qcom_mdt64_u64)0))
			return 0;
		for (j = 0; j < i; j++) {
			qcom_mdt64_segment(image, j, &earlier);
			if (qcom_mdt64_loadable(&earlier) &&
			    segment.paddr < earlier.paddr + earlier.memsz && earlier.paddr < end)
				return 0;
		}
		if (segment.paddr < image->min_addr)
			image->min_addr = segment.paddr;
		end = (end + 4095) & ~(qcom_mdt64_u64)4095;
		if (end > image->max_addr)
			image->max_addr = end;
		image->relocatable |= !!(segment.flags & QCOM_MDT64_RELOCATABLE);
		loadable++;
	}
	if (!loadable || !image->hash_segment)
		return 0;
	qcom_mdt64_segment(image, 0, &header);
	qcom_mdt64_segment(image, image->hash_segment, &hash);
	if (header.type == QCOM_MDT64_LOAD || header.filesz < phend ||
	    header.filesz > size || hash.filesz > mem_size ||
	    !qcom_mdt64_range(header.filesz, hash.filesz, mem_size) ||
	    !qcom_mdt64_range(header.filesz, hash.filesz, (size_t)-1))
		return 0;
	image->header_size = header.filesz;
	image->hash_size = hash.filesz;
	image->reloc_base = image->relocatable ? image->min_addr : mem_phys;
	if (image->relocatable && image->max_addr - image->min_addr > mem_size)
		return 0;
	for (i = 0; i < image->count; i++) {
		qcom_mdt64_segment(image, i, &segment);
		if (qcom_mdt64_loadable(&segment) &&
		    (segment.paddr < image->reloc_base ||
		     !qcom_mdt64_range(segment.paddr - image->reloc_base, segment.memsz, mem_size)))
			return 0;
	}
	return 1;
}

#endif
