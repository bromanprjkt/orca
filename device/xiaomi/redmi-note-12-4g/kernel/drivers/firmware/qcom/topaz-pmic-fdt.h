/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_PMIC_FDT_H
#define ORCA_TOPAZ_PMIC_FDT_H

#include "topaz-keys-fdt.h"

/* PM6125 uses the same ADC5 die-temperature channel in both trees. */
#define TOPAZ_PMIC_DIE_TEMP 6

struct topaz_pmic_fdt {
	int adc, thermal;
	unsigned int adc_id, spmi;
};

static inline int topaz_pmic_child(const void *fdt, int pmic, const char *compatible,
				   unsigned int address)
{
	int node, found = -1;

	fdt_for_each_subnode(node, fdt, pmic) {
		if (fdt_node_check_compatible(fdt, node, compatible) ||
		    !topaz_input_available(fdt, node))
			continue;
		if (found >= 0 || !topaz_fdt_u32(fdt, node, "reg", address))
			return -1;
		found = node;
	}
	return found;
}

static inline int topaz_pmic_irq(const void *fdt, int node, unsigned int spmi,
				 unsigned int peripheral, unsigned int type)
{
	const unsigned int irq[] = { 0, peripheral, 0, type };

	return !fdt_getprop(fdt, node, "interrupts-extended", NULL) &&
		(!fdt_getprop(fdt, node, "interrupt-parent", NULL) ||
		 topaz_fdt_u32(fdt, node, "interrupt-parent", spmi)) &&
		topaz_input_cells(fdt, node, "interrupts", irq, 4);
}

static inline const char *topaz_pmic_check(const void *fdt, struct topaz_pmic_fdt *out)
{
	const unsigned int unity[] = { 1, 1 };
	struct topaz_keys_fdt keys = {};
	const char *name;
	unsigned int channel[2];
	int die, pmic, length;

	/* The key adapter establishes the active SPMI route before discovery. */
	if (!topaz_keys_fdt_check(fdt, &keys))
		return "PM6125 SPMI route";
	pmic = keys.node[TOPAZ_KEY_PMIC];
	out->spmi = keys.spmi;
	out->adc = topaz_pmic_child(fdt, pmic, "qcom,spmi-adc5", 0x3100);
	if (out->adc < 0 ||
	    !topaz_fdt_u32(fdt, out->adc, "#address-cells", 1) ||
	    !topaz_fdt_u32(fdt, out->adc, "#size-cells", 0) ||
	    !topaz_fdt_u32(fdt, out->adc, "#io-channel-cells", 1) ||
	    !topaz_pmic_irq(fdt, out->adc, keys.spmi, 0x31, 1))
		return "PM6125 ADC5 resources";
	out->adc_id = fdt_get_phandle(fdt, out->adc);
	if (!out->adc_id || fdt_node_offset_by_phandle(fdt, out->adc_id) != out->adc)
		return "PM6125 ADC5 phandle";
	die = topaz_key_child(fdt, out->adc, NULL, "reg", TOPAZ_PMIC_DIE_TEMP);
	if (die < 0 || !topaz_input_cells(fdt, die, "qcom,pre-scaling", unity, 2))
		return "PM6125 ADC5 die channel";
	out->thermal = topaz_pmic_child(fdt, pmic, "qcom,spmi-temp-alarm", 0x2400);
	if (out->thermal < 0 ||
	    !topaz_fdt_u32(fdt, out->thermal, "#thermal-sensor-cells", 0) ||
	    (!topaz_pmic_irq(fdt, out->thermal, keys.spmi, 0x24, 3) &&
	     !topaz_pmic_irq(fdt, out->thermal, keys.spmi, 0x24, 1)))
		return "PM6125 temperature alarm resources";
	channel[0] = out->adc_id;
	channel[1] = TOPAZ_PMIC_DIE_TEMP;
	if (fdt_getprop(fdt, out->thermal, "io-channels", NULL) &&
	    !topaz_input_cells(fdt, out->thermal, "io-channels", channel, 2))
		return "PM6125 temperature ADC link";
	name = fdt_getprop(fdt, out->thermal, "io-channel-names", &length);
	if (name && (length != sizeof("thermal") || memcmp(name, "thermal", sizeof("thermal"))))
		return "PM6125 temperature ADC name";
	return NULL;
}

#endif
