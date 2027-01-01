/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_FDT_LOG_H
#define ORCA_TOPAZ_FDT_LOG_H

#include <linux/kernel.h>

/* Bounded resource diagnostics. Callers select nodes and public resource fields. */
static inline void __init topaz_fdt_log_properties(const void *fdt, const char *group,
						  int node)
{
	static const char * const fields[] = {
		"reg", "clocks", "interrupts", "interrupts-extended", "interrupt-parent",
		"usb-phy", "#address-cells", "#size-cells",
		"#iommu-cells", "#global-interrupts",
		"qcom,num-smr-override", "qcom,num-context-banks-override",
	};
	const fdt32_t *value;
	char line[224];
	int size, length, i, j;

	if (!fdt || fdt_check_header(fdt) || node < 0)
		return;
	for (i = 0; i < ARRAY_SIZE(fields); i++) {
		value = fdt_getprop(fdt, node, fields[i], &length);
		if (!value || length <= 0 || length % 4)
			continue;
		size = scnprintf(line, sizeof(line), "%s %.64s %s", group,
				 fdt_get_name(fdt, node, NULL), fields[i]);
		for (j = 0; j < length / 4 && j < 16; j++)
			size += scnprintf(line + size, sizeof(line) - size, " %x",
					  fdt32_to_cpu(value[j]));
		pr_info("ORCA Topaz DT %s\n", line);
	}
}

static inline void __init topaz_fdt_log_node(const void *fdt, const char *group,
					    const char *compatible)
{
	int node;

	if (!fdt || fdt_check_header(fdt))
		return;
	node = fdt_node_offset_by_compatible(fdt, -1, compatible);
	if (node < 0)
		pr_info("ORCA Topaz DT %s %s not found\n", group, compatible);
	else
		topaz_fdt_log_properties(fdt, group, node);
}

static inline void __init topaz_fdt_log_path(const void *fdt, const char *group,
					    const char *path)
{
	int node;

	if (!fdt || fdt_check_header(fdt))
		return;
	node = fdt_path_offset(fdt, path);
	if (node < 0)
		pr_info("ORCA Topaz DT %s node not found\n", group);
	else
		topaz_fdt_log_properties(fdt, group, node);
}

#endif
