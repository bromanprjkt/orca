/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_USB_FDT_H
#define ORCA_TOPAZ_USB_FDT_H

#include "topaz-input-fdt.h"

/* Power rails remain owned by ABL. The upstream PHY controls USB2 link reset. */
enum topaz_usb_node { TOPAZ_USB_WRAPPER, TOPAZ_USB_CORE, TOPAZ_USB_PHY, TOPAZ_USB_NODES };

struct topaz_usb_fdt {
	int node[TOPAZ_USB_NODES];
	unsigned int gcc, gic, phy;
};

static inline int topaz_usb_fdt_check(const void *fdt, struct topaz_usb_fdt *out)
{
	unsigned int clocks[] = { 0, 133, 0, 116, 0, 56, 0, 138, 0, 135 };
	unsigned int irq[] = { 0, 255, 4 };
	unsigned int reg[] = { 0x1613000, 0x110, 0x1612000, 4 };
	const fdt32_t *phys, *interrupts;
	int gcc, phy, gic, length, i;

	if (!topaz_bootfb_fdt(fdt))
		return 0;
	gcc = topaz_input_find(fdt, "qcom,khaje-gcc", 0x1400000, 0x1f0000);
	out->node[TOPAZ_USB_WRAPPER] =
		topaz_input_find(fdt, "qcom,dwc-usb3-msm", 0x4e00000, 0x100000);
	out->node[TOPAZ_USB_CORE] =
		topaz_input_find(fdt, "snps,dwc3", 0x4e00000, 0xe000);
	if (gcc < 0 || out->node[0] < 0 || out->node[1] < 0 ||
	    fdt_parent_offset(fdt, out->node[1]) != out->node[0])
		return 0;
	out->gcc = fdt_get_phandle(fdt, gcc);
	if (!out->gcc)
		return 0;
	for (i = 0; i < 10; i += 2)
		clocks[i] = out->gcc;
	if (!topaz_input_cells(fdt, out->node[0], "clocks", clocks, 10) ||
	    !topaz_input_cells(fdt, out->node[1], "interrupts", irq, 3))
		return 0;
	interrupts = fdt_getprop(fdt, out->node[1], "interrupt-parent", &length);
	if (!interrupts || length != 4)
		return 0;
	out->gic = fdt32_to_cpu(*interrupts);
	gic = fdt_node_offset_by_phandle(fdt, out->gic);
	if (gic < 0 || !topaz_input_available(fdt, gic) ||
	    fdt_node_check_compatible(fdt, gic, "arm,gic-v3") ||
	    !topaz_fdt_u32(fdt, gic, "#interrupt-cells", 3))
		return 0;
	phys = fdt_getprop(fdt, out->node[1], "usb-phy", &length);
	if (!phys || length != 8)
		return 0;
	phy = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(phys[0]));
	if (phy < 0 || !topaz_input_available(fdt, phy) ||
	    fdt_node_check_compatible(fdt, phy, "qcom,usb-hsphy-snps-femto") ||
	    !topaz_input_cells(fdt, phy, "reg", reg, 4))
		return 0;
	out->node[TOPAZ_USB_PHY] = phy;
	out->phy = fdt_get_phandle(fdt, phy);
	if (!out->phy)
		return 0;
	/* No generic PHY binding is overwritten by this legacy handoff. */
	if (fdt_getprop(fdt, out->node[1], "phys", NULL))
		return 0;
	return 1;
}

#endif
