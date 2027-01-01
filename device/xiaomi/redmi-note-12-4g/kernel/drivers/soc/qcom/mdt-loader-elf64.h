/* SPDX-License-Identifier: GPL-2.0-only */
/* Qualcomm Peripheral Image Loader, ELF64 PAS path.
 * Copyright (C) 2016 Linaro Ltd
 * Copyright (C) 2015 Sony Mobile Communications Inc
 * Copyright (c) 2012-2013, 2021 The Linux Foundation. All rights reserved.
 */
#ifndef QCOM_MDT_LOADER_ELF64_H
#define QCOM_MDT_LOADER_ELF64_H

#include <linux/soc/qcom/mdt-elf64.h>

/* The caller retains the PAS context and performs auth-and-reset unchanged. */
static int qcom_mdt64_split_segment(struct device *dev, const char *firmware,
				    unsigned int index, void *buffer, size_t size)
{
	const struct firmware *segment;
	size_t length = strlen(firmware);
	char *name;
	int ret;

	if (length < 4 || index >= QCOM_MDT64_MAX_SEGMENTS ||
	    (strcmp(firmware + length - 4, ".mdt") && strcmp(firmware + length - 4, ".mbn")))
		return -EINVAL;
	name = kstrdup(firmware, GFP_KERNEL);
	if (!name)
		return -ENOMEM;
	snprintf(name + length - 3, 4, "b%02u", index);
	ret = request_firmware_into_buf(&segment, name, dev, buffer, size);
	kfree(name);
	if (ret)
		return ret;
	ret = segment->size == size ? 0 : -EINVAL;
	release_firmware(segment);
	return ret;
}

static int qcom_mdt64_pas_load(struct qcom_pas_context *ctx, const struct firmware *fw,
			       const char *firmware, phys_addr_t *reloc_base)
{
	struct qcom_mdt64_segment segment, hash;
	struct qcom_mdt64_image image;
	void __iomem *memory;
	unsigned char *metadata;
	size_t metadata_size;
	unsigned int i;
	void *target;
	int ret;

	if (!ctx || !fw || !firmware ||
	    !qcom_mdt64_parse(fw->data, fw->size, ctx->mem_phys, ctx->mem_size, &image))
		return -EINVAL;
	qcom_mdt64_segment(&image, image.hash_segment, &hash);
	metadata_size = image.header_size + image.hash_size;
	metadata = kmalloc(metadata_size, GFP_KERNEL);
	if (!metadata)
		return -ENOMEM;
	memcpy(metadata, fw->data, image.header_size);
	if (metadata_size == fw->size) {
		memcpy(metadata + image.header_size, fw->data + image.header_size, image.hash_size);
		ret = 0;
	} else if (qcom_mdt64_range(hash.offset, hash.filesz, fw->size)) {
		memcpy(metadata + image.header_size, fw->data + hash.offset, image.hash_size);
		ret = 0;
	} else {
		ret = qcom_mdt64_split_segment(ctx->dev, firmware, image.hash_segment,
					      metadata + image.header_size, image.hash_size);
	}
	if (!ret)
		ret = qcom_pas_init_image(ctx->pas_id, metadata, metadata_size, ctx);
	kfree(metadata);
	if (ret)
		return ret;
	if (image.relocatable) {
		ret = qcom_pas_mem_setup(ctx->pas_id, ctx->mem_phys, image.max_addr - image.min_addr);
		if (ret)
			return ret;
	}
	memory = qcom_pas_ctx_map(ctx);
	if (!memory)
		return -ENOMEM;
	ret = 0;
	for (i = 0; i < image.count; i++) {
		qcom_mdt64_segment(&image, i, &segment);
		if (!qcom_mdt64_loadable(&segment))
			continue;
		target = (__force void *)memory + (segment.paddr - image.reloc_base);
		if (segment.filesz && image.split) {
			ret = qcom_mdt64_split_segment(ctx->dev, firmware, i, target, segment.filesz);
			if (ret)
				break;
		} else if (segment.filesz) {
			memcpy(target, fw->data + segment.offset, segment.filesz);
		}
		if (segment.memsz > segment.filesz)
			memset(target + segment.filesz, 0, segment.memsz - segment.filesz);
	}
	iounmap(memory);
	if (!ret && reloc_base)
		*reloc_base = image.reloc_base;
	return ret;
}

#endif
