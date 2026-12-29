/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_PROBE_FRAMEBUFFER_H
#define ORCA_PROBE_FRAMEBUFFER_H

/* libfdt and the kernel's handoff validator are supplied by the caller. */
static inline int probe_framebuffer(const void *fdt)
{
	const fdt32_t *reg;
	int parent, node, length, count = 0;

	if (!fdt || fdt_check_header(fdt) || fdt_totalsize(fdt) > 0x200000 ||
	    fdt_node_check_compatible(fdt, 0, "qcom,khaje") ||
	    !topaz_fdt_available(fdt, 0))
		return 0;
	parent = fdt_path_offset(fdt, "/reserved-memory");
	if (parent < 0 || !topaz_fdt_available(fdt, parent) ||
	    !topaz_fdt_u32(fdt, parent, "#address-cells", 2) ||
	    !topaz_fdt_u32(fdt, parent, "#size-cells", 2))
		return 0;
	fdt_for_each_subnode(node, fdt, parent) {
		reg = fdt_getprop(fdt, node, "reg", &length);
		if (!reg || length != 16 || fdt32_to_cpu(reg[0]) ||
		    fdt32_to_cpu(reg[1]) != TOPAZ_FB_BASE ||
		    fdt32_to_cpu(reg[2]) ||
		    fdt32_to_cpu(reg[3]) != TOPAZ_FB_RESERVED)
			continue;
		if (!topaz_fdt_available(fdt, node))
			return 0;
		count++;
	}
	return node == -FDT_ERR_NOTFOUND && count == 1;
}

#endif
