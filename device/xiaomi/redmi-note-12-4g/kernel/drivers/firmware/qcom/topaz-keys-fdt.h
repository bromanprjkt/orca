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
	const char *error;
};

static inline int topaz_key_child(const void *fdt, int parent, const char *compatible,
				  const char *property, unsigned int value)
{
	int node, found = -1;

	fdt_for_each_subnode(node, fdt, parent) {
		if (!topaz_input_available(fdt, node) ||
		    (compatible && fdt_node_check_compatible(fdt, node, compatible)) ||
		    !topaz_fdt_u32(fdt, node, property, value))
			continue;
		if (found >= 0)
			return -1;
		found = node;
	}
	return found;
}

static inline int topaz_keys_pmic(const void *fdt, int parent)
{
	const unsigned int sid[] = { 0, 0 };
	int node, found = -1;

	fdt_for_each_subnode(node, fdt, parent) {
		if (!topaz_input_available(fdt, node) ||
		    fdt_node_check_compatible(fdt, node, "qcom,spmi-pmic") ||
		    (!topaz_input_cells(fdt, node, "reg", sid, 2) &&
		     !topaz_input_cells(fdt, node, "reg", sid, 1)))
			continue;
		if (found >= 0)
			return -1;
		found = node;
	}
	return found;
}

static inline int topaz_keys_fdt_check(const void *fdt, struct topaz_keys_fdt *out)
{
	const unsigned int regions[] = { 0x1c40000, 0x1100, 0x1e00000, 0x2000000,
		0x3e00000, 0x100000, 0x3f00000, 0xa0000, 0x1c0a000, 0x26000 };
	const unsigned int pon_irqs[] = { 0, 8, 0, 3, 0, 8, 1, 3 };
	const unsigned int pon_irqs_reversed[] = { 0, 8, 1, 3, 0, 8, 0, 3 };
	const fdt32_t *value;
	unsigned int gpio[3];
	int spmi, pmic, pon, controller, mpm, node, volume, count = 0, length;

	out->error = "board identity";
	if (!topaz_bootfb_fdt(fdt))
		return 0;
	out->error = "SPMI resources";
	spmi = fdt_node_offset_by_compatible(fdt, -1, "qcom,spmi-pmic-arb");
	if (spmi < 0 || !topaz_input_available(fdt, spmi) ||
	    !topaz_input_cells(fdt, spmi, "reg", regions, 10) ||
	    !topaz_fdt_u32(fdt, spmi, "qcom,ee", 0) ||
	    !topaz_fdt_u32(fdt, spmi, "qcom,channel", 0) ||
	    !topaz_fdt_u32(fdt, spmi, "#interrupt-cells", 4))
		return 0;
	out->error = "SPMI interrupt route";
	value = fdt_getprop(fdt, spmi, "interrupts-extended", &length);
	if (!value)
		return 0;
	if (length == 12 && fdt32_to_cpu(value[1]) == 86 &&
	    fdt32_to_cpu(value[2]) == 4) {
		mpm = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(value[0]));
		if (mpm < 0 || fdt_node_check_compatible(fdt, mpm, "qcom,mpm-khaje"))
			return 0;
		out->error = "MPM GIC parent";
		out->gic = topaz_input_irq_parent(fdt, mpm);
	} else if (length == 16 && !fdt32_to_cpu(value[1]) &&
		   fdt32_to_cpu(value[2]) == 183 && fdt32_to_cpu(value[3]) == 4) {
		out->gic = fdt32_to_cpu(value[0]);
	} else {
		return 0;
	}
	controller = fdt_node_offset_by_phandle(fdt, out->gic);
	if (controller < 0 || !topaz_input_available(fdt, controller) ||
	    fdt_node_check_compatible(fdt, controller, "arm,gic-v3") ||
	    !topaz_fdt_u32(fdt, controller, "#interrupt-cells", 3))
		return 0;
	out->spmi = fdt_get_phandle(fdt, spmi);
	out->error = "PM6125 child";
	pmic = topaz_keys_pmic(fdt, spmi);
	if (!out->spmi || pmic < 0)
		return 0;
	pon = topaz_key_child(fdt, pmic, "qcom,qpnp-power-on", "reg", 0x800);
	out->error = "PM6125 PON resources";
	if (pon < 0)
		return 0;
	if (!topaz_input_cells(fdt, pon, "interrupts", pon_irqs, 8) &&
	    !topaz_input_cells(fdt, pon, "interrupts", pon_irqs_reversed, 8))
		return 0;
	out->node[TOPAZ_KEY_SPMI] = spmi;
	out->node[TOPAZ_KEY_PMIC] = pmic;
	out->node[TOPAZ_KEY_PON] = pon;
	out->node[TOPAZ_KEY_POWER] = topaz_key_child(fdt, pon, NULL, "linux,code", 116);
	out->node[TOPAZ_KEY_RESIN] = topaz_key_child(fdt, pon, NULL, "linux,code", 114);
	out->error = "power/resin key codes";
	if (out->node[TOPAZ_KEY_POWER] < 0 || out->node[TOPAZ_KEY_RESIN] < 0 ||
	    !topaz_fdt_u32(fdt, out->node[TOPAZ_KEY_POWER], "linux,code", 116) ||
	    !topaz_fdt_u32(fdt, out->node[TOPAZ_KEY_RESIN], "linux,code", 114))
		return 0;
	node = topaz_key_child(fdt, pmic, "qcom,pm6125-gpio", "reg", 0xc000);
	out->error = "PM6125 GPIO controller";
	if (node < 0 || fdt_parent_offset(fdt, node) != pmic ||
	    !topaz_input_available(fdt, node) || !topaz_fdt_u32(fdt, node, "reg", 0xc000) ||
	    !topaz_fdt_u32(fdt, node, "#gpio-cells", 2) ||
	    !topaz_fdt_u32(fdt, node, "#interrupt-cells", 2))
		return 0;
	out->node[TOPAZ_KEY_GPIO] = node;
	out->gpio = fdt_get_phandle(fdt, node);
	out->error = "PM6125 GPIO phandle";
	if (!out->gpio)
		return 0;
	gpio[0] = out->gpio;
	gpio[1] = 5;
	gpio[2] = 1;
	node = -1;
	out->error = "volume-up GPIO5";
	while ((node = fdt_node_offset_by_compatible(fdt, node, "gpio-keys")) >= 0) {
		if (!topaz_input_available(fdt, node))
			continue;
		volume = topaz_key_child(fdt, node, NULL, "linux,code", 115);
		if (volume < 0 ||
		    !topaz_input_cells(fdt, volume, "gpios", gpio, 3))
			continue;
		out->node[TOPAZ_KEY_BUTTONS] = node;
		count++;
	}
	if (count != 1)
		return 0;
	out->error = NULL;
	return 1;
}

#endif
