/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_BOOTFB_FDT_H
#define ORCA_TOPAZ_BOOTFB_FDT_H

/* The caller supplies libfdt. No firmware address is accepted from a bootarg. */
#define TOPAZ_FB_BASE 0x5c000000U
#define TOPAZ_FB_RESERVED 0x00f00000U
#define TOPAZ_FB_WIDTH 1080U
#define TOPAZ_FB_HEIGHT 2400U
#define TOPAZ_FB_STRIDE (TOPAZ_FB_WIDTH * 4U)

static inline int topaz_fdt_u32(const void *fdt, int node, const char *name,
			      unsigned int wanted)
{
	const fdt32_t *value;
	int length;

	value = fdt_getprop(fdt, node, name, &length);
	return value && length == 4 && fdt32_to_cpu(*value) == wanted;
}

/* Downstream SMMU overrides reduce hardware counts when present. Their
 * absence selects the hardware count, still bounded by the Topaz driver.
 */
static inline int topaz_fdt_optional_count(const void *fdt, int node, const char *name)
{
	const fdt32_t *value;
	int length;

	value = fdt_getprop(fdt, node, name, &length);
	if (!value)
		return length == -FDT_ERR_NOTFOUND;
	return length == sizeof(*value) && fdt32_to_cpu(*value);
}

static inline int topaz_fdt_available(const void *fdt, int node)
{
	const char *value;
	int length;

	value = fdt_getprop(fdt, node, "status", &length);
	return (!value && length == -FDT_ERR_NOTFOUND) ||
		(length == 5 && !memcmp(value, "okay", 5)) ||
		(length == 3 && !memcmp(value, "ok", 3));
}

static inline int topaz_bootfb_fdt(const void *fdt)
{
	const fdt32_t *value;
	const char *label;
	int length, parent, node, count = 0, found = 0, bit;

	if (!fdt || fdt_check_header(fdt) || fdt_totalsize(fdt) > 0x200000 ||
	    fdt_node_check_compatible(fdt, 0, "qcom,khaje") ||
	    !topaz_fdt_available(fdt, 0))
		return 0;
	value = fdt_getprop(fdt, 0, "qcom,board-id", &length);
	if (!value || length != 8 || fdt32_to_cpu(value[0]) != 0x30022 ||
	    fdt32_to_cpu(value[1]))
		return 0;
	value = fdt_getprop(fdt, 0, "qcom,msm-id", &length);
	if (!value || length < 8 || length % 8)
		return 0;
	while (length > 0) {
		if (fdt32_to_cpu(value[1]) != 0x10000)
			return 0;
		if (fdt32_to_cpu(value[0]) == 518)
			bit = 1;
		else if (fdt32_to_cpu(value[0]) == 586)
			bit = 2;
		else
			return 0;
		if (found & bit)
			return 0;
		found |= bit;
		value += 2;
		length -= 8;
	}
	if (!(found & 1))
		return 0;
	parent = fdt_path_offset(fdt, "/reserved-memory");
	if (parent < 0 || !topaz_fdt_available(fdt, parent) ||
	    !topaz_fdt_u32(fdt, parent, "#address-cells", 2) ||
	    !topaz_fdt_u32(fdt, parent, "#size-cells", 2))
		return 0;
	fdt_for_each_subnode(node, fdt, parent) {
		label = fdt_getprop(fdt, node, "label", &length);
		if (!label || length != sizeof("cont_splash_region") ||
		    memcmp(label, "cont_splash_region", length))
			continue;
		if (!topaz_fdt_available(fdt, node))
			return 0;
		value = fdt_getprop(fdt, node, "reg", &length);
		if (!value || length != 16 || fdt32_to_cpu(value[0]) ||
		    fdt32_to_cpu(value[1]) != TOPAZ_FB_BASE ||
		    fdt32_to_cpu(value[2]) ||
		    fdt32_to_cpu(value[3]) != TOPAZ_FB_RESERVED)
			return 0;
		count++;
	}
	return count == 1;
}

#endif
