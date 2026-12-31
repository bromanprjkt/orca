/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_SMMU_H
#define ORCA_TOPAZ_SMMU_H

/* The verified Khaje application SMMU has at most 50 accessible stream
 * groups and 48 context banks. The GPU has its own, smaller SMMU.
 */
#define TOPAZ_APPS_GROUPS 50U
#define TOPAZ_APPS_BANKS 48U
#define TOPAZ_GPU_GROUPS 4U
#define TOPAZ_GPU_BANKS 5U

/* Apply both firmware restrictions and the known accessible register
 * window. Neither an absent override nor a larger value expands it.
 */
static inline unsigned int topaz_smmu_limit(unsigned int hardware, unsigned int maximum,
					  unsigned int firmware)
{
	unsigned int count = hardware < maximum ? hardware : maximum;

	return count < firmware ? count : firmware;
}

struct topaz_smmu_plan {
	unsigned long long streams;
	unsigned long long banks;
	int scratch;
};

/* Only keep an existing translated display stream. Firmware may describe
 * 0x420 and 0x422 as one masked entry or two individual entries. Never
 * extend a translation to other clients or manufacture a missing entry.
 */
static inline int topaz_smmu_record(struct topaz_smmu_plan *plan, unsigned int idx,
				    unsigned int valid, unsigned int translated,
				    unsigned int id, unsigned int mask,
				    unsigned int bank, unsigned int banks)
{
	if (idx >= TOPAZ_APPS_GROUPS || !banks || banks > TOPAZ_APPS_BANKS)
		return -EINVAL;
	if (!valid) {
		plan->scratch = idx;
		return 0;
	}
	if (!translated || ((id ^ 0x420U) & ~(mask | 2U)))
		return 0;
	if ((mask & ~2U) || bank >= banks)
		return -EINVAL;
	plan->streams |= 1ULL << idx;
	plan->banks |= 1ULL << bank;
	return 0;
}

static inline int topaz_smmu_free_bank(const struct topaz_smmu_plan *plan,
				       unsigned int first, unsigned int count)
{
	if (count > TOPAZ_APPS_BANKS)
		return -EINVAL;
	while (count > first) {
		count--;
		if (!(plan->banks & (1ULL << count)))
			return count;
	}
	return -ENOSPC;
}

#endif
