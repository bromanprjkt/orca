/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _QCOM_SNPS_FEMTO_V2_TUNING_H
#define _QCOM_SNPS_FEMTO_V2_TUNING_H

/* Legacy Khaje tuples contain a byte value followed by its register offset. */
static inline int qcom_snps_hsphy_valid_override(const unsigned int *seq,
						 unsigned int count)
{
	unsigned int i, offset, used = 0;

	if (!seq || !count || count > 8 || count % 2)
		return 0;
	for (i = 0; i < count; i += 2) {
		offset = seq[i + 1];
		if (seq[i] > 0xff || offset < 0x6c || offset > 0x78 || offset % 4)
			return 0;
		offset = (offset - 0x6c) / 4;
		if (used & (1U << offset))
			return 0;
		used |= 1U << offset;
	}
	return 1;
}

#endif
