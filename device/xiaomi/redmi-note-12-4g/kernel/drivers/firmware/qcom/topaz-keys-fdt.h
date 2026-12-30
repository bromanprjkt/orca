/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_KEYS_FDT_H
#define ORCA_TOPAZ_KEYS_FDT_H

#include "topaz-input-fdt.h"

enum topaz_key_node {
	TOPAZ_KEY_SPMI, TOPAZ_KEY_PMIC, TOPAZ_KEY_PON, TOPAZ_KEY_POWER,
	TOPAZ_KEY_RESIN, TOPAZ_KEY_GPIO, TOPAZ_KEY_BUTTONS, TOPAZ_KEY_NODES
};

struct topaz_keys_fdt {
	int node[TOPAZ_KEY_NODES];
	unsigned int gic, spmi, gpio;
};

static inline int topaz_keys_fdt_check(const void *fdt, struct topaz_keys_fdt *out)
{
	const unsigned int regions[] = { 0x1c40000, 0x1100, 0x1e00000, 0x2000000,
		0x3e00000, 0x100000, 0x3f00000, 0xa0000, 0x1c0a000, 0x26000 };
	const unsigned int pmic_reg[] = { 0, 0 }, mpm_irq[] = { 86, 4 };
	const unsigned int pon_irqs[] = { 0, 8, 0, 3, 0, 8, 1, 3 };
	const fdt32_t *value;
	unsigned int gpio[3];
	int spmi, pmic, pon, controller, mpm, node, volume, count = 0, length;

	if (!topaz_bootfb_fdt(fdt))
		return 0;
	spmi = fdt_node_offset_by_compatible(fdt, -1, "qcom,spmi-pmic-arb");
	if (spmi < 0 || !topaz_input_available(fdt, spmi) ||
	    !topaz_input_cells(fdt, spmi, "reg", regions, 10) ||
	    !topaz_fdt_u32(fdt, spmi, "qcom,ee", 0) ||
	    !topaz_fdt_u32(fdt, spmi, "qcom,channel", 0) ||
	    !topaz_fdt_u32(fdt, spmi, "#interrupt-cells", 4))
		return 0;
	value = fdt_getprop(fdt, spmi, "interrupts-extended", &length);
	if (!value || length != 12 ||
	    fdt32_to_cpu(value[1]) != mpm_irq[0] || fdt32_to_cpu(value[2]) != mpm_irq[1])
		return 0;
	mpm = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(value[0]));
	if (mpm < 0 || fdt_node_check_compatible(fdt, mpm, "qcom,mpm-khaje"))
		return 0;
	value = fdt_getprop(fdt, mpm, "interrupt-parent", &length);
	if (!value || length != 4)
		return 0;
	out->gic = fdt32_to_cpu(*value);
	controller = fdt_node_offset_by_phandle(fdt, out->gic);
	if (controller < 0 || !topaz_input_available(fdt, controller) ||
	    fdt_node_check_compatible(fdt, controller, "arm,gic-v3") ||
	    !topaz_fdt_u32(fdt, controller, "#interrupt-cells", 3))
		return 0;
	out->spmi = fdt_get_phandle(fdt, spmi);
	pmic = fdt_subnode_offset(fdt, spmi, "qcom,pm6125@0");
	if (!out->spmi || pmic < 0 || !topaz_input_available(fdt, pmic) ||
	    fdt_node_check_compatible(fdt, pmic, "qcom,spmi-pmic") ||
	    !topaz_input_cells(fdt, pmic, "reg", pmic_reg, 2))
		return 0;
	pon = fdt_subnode_offset(fdt, pmic, "qcom,power-on@800");
	if (pon < 0 || !topaz_input_available(fdt, pon) ||
	    fdt_node_check_compatible(fdt, pon, "qcom,qpnp-power-on") ||
	    !topaz_fdt_u32(fdt, pon, "reg", 0x800) ||
	    !topaz_input_cells(fdt, pon, "interrupts", pon_irqs, 8))
		return 0;
	out->node[TOPAZ_KEY_SPMI] = spmi;
	out->node[TOPAZ_KEY_PMIC] = pmic;
	out->node[TOPAZ_KEY_PON] = pon;
	out->node[TOPAZ_KEY_POWER] = fdt_subnode_offset(fdt, pon, "qcom,pon_1");
	out->node[TOPAZ_KEY_RESIN] = fdt_subnode_offset(fdt, pon, "qcom,pon_2");
	if (out->node[TOPAZ_KEY_POWER] < 0 || out->node[TOPAZ_KEY_RESIN] < 0 ||
	    !topaz_fdt_u32(fdt, out->node[TOPAZ_KEY_POWER], "linux,code", 116) ||
	    !topaz_fdt_u32(fdt, out->node[TOPAZ_KEY_RESIN], "linux,code", 114))
		return 0;
	node = fdt_node_offset_by_compatible(fdt, -1, "qcom,pm6125-gpio");
	if (node < 0 || fdt_parent_offset(fdt, node) != pmic ||
	    !topaz_input_available(fdt, node) || !topaz_fdt_u32(fdt, node, "reg", 0xc000) ||
	    !topaz_fdt_u32(fdt, node, "#gpio-cells", 2) ||
	    !topaz_fdt_u32(fdt, node, "#interrupt-cells", 2))
		return 0;
	out->node[TOPAZ_KEY_GPIO] = node;
	out->gpio = fdt_get_phandle(fdt, node);
	if (!out->gpio)
		return 0;
	gpio[0] = out->gpio;
	gpio[1] = 5;
	gpio[2] = 1;
	node = -1;
	while ((node = fdt_node_offset_by_compatible(fdt, node, "gpio-keys")) >= 0) {
		if (!topaz_input_available(fdt, node))
			continue;
		volume = fdt_subnode_offset(fdt, node, "vol_up");
		if (volume < 0 || !topaz_fdt_u32(fdt, volume, "linux,code", 115) ||
		    !topaz_input_cells(fdt, volume, "gpios", gpio, 3))
			continue;
		out->node[TOPAZ_KEY_BUTTONS] = node;
		count++;
	}
	return count == 1;
}

#endif
