/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>

#include "phy-qcom-snps-femto-v2-tuning.h"

int main(void)
{
	unsigned int reference[] = { 0xa6, 0x6c, 0x85, 0x70, 0x16, 0x74 };
	unsigned int copy[8], value, offset, i;

	assert(qcom_snps_hsphy_valid_override(reference, 6));
	assert(!qcom_snps_hsphy_valid_override(NULL, 6));
	assert(!qcom_snps_hsphy_valid_override(reference, 0));
	assert(!qcom_snps_hsphy_valid_override(reference, 5));
	assert(!qcom_snps_hsphy_valid_override(reference, 10));
	for (offset = 0; offset < 0x120; offset++) {
		copy[0] = 0xff;
		copy[1] = offset;
		assert(qcom_snps_hsphy_valid_override(copy, 2) ==
		       (offset >= 0x6c && offset <= 0x78 && offset % 4 == 0));
	}
	for (value = 0; value < 0x200; value++) {
		copy[0] = value;
		copy[1] = 0x6c;
		assert(qcom_snps_hsphy_valid_override(copy, 2) == (value <= 0xff));
	}
	for (i = 0; i < 8; i += 2) {
		copy[i] = 0;
		copy[i + 1] = 0x6c + 2 * i;
	}
	assert(qcom_snps_hsphy_valid_override(copy, 8));
	copy[7] = copy[1];
	assert(!qcom_snps_hsphy_valid_override(copy, 8));
	puts("Khaje Femto tuning bounds passed");
	return 0;
}
