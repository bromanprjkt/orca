/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_USB_FDT_H
#define ORCA_TOPAZ_USB_FDT_H

#include "topaz-storage-fdt.h"

/* The upstream PHY controls USB2 link reset. */
enum topaz_usb_node { TOPAZ_USB_WRAPPER, TOPAZ_USB_CORE, TOPAZ_USB_PHY, TOPAZ_USB_NODES };

struct topaz_usb_fdt {
	int node[TOPAZ_USB_NODES];
	unsigned int gcc, gic, phy;
	const char *error;
};

static inline int topaz_usb_core(const void *fdt, int parent)
{
	unsigned int reg[] = { 0x4e00000, 0xe000 };
	int node, found = -1;

	fdt_for_each_subnode(node, fdt, parent) {
		if (fdt_node_check_compatible(fdt, node, "snps,dwc3") ||
		    !topaz_input_available(fdt, node))
			continue;
		reg[1] = 0xe000;
		if (!topaz_input_cells(fdt, node, "reg", reg, 2)) {
			/* The standard DWC3 register resource may end after OTG. */
			reg[1] = 0xcd00;
			if (!topaz_input_cells(fdt, node, "reg", reg, 2))
				return -1;
		}
		if (found >= 0)
			return -1;
		found = node;
	}
	return found;
}

static inline int topaz_usb_clocks(const void *fdt, int node, unsigned int gcc)
{
	const unsigned int ids[] = { 133, 116, 56, 138, 135 };
	const fdt32_t *value;
	unsigned int i, j, seen = 0;
	int length;

	value = fdt_getprop(fdt, node, "clocks", &length);
	if (!value || length != 10 * sizeof(*value))
		return 0;
	for (i = 0; i < 10; i += 2) {
		if (fdt32_to_cpu(value[i]) != gcc)
			return 0;
		for (j = 0; j < 5; j++)
			if (fdt32_to_cpu(value[i + 1]) == ids[j])
				break;
		if (j == 5 || seen & (1U << j))
			return 0;
		seen |= 1U << j;
	}
	return seen == 0x1f;
}

/* Match both USB paths used by the upstream wrapper. The downstream IPA
 * path between them is not part of the CDC peripheral.
 */
static inline int topaz_usb_storage_check(const void *fdt, const struct topaz_usb_fdt *usb)
{
	unsigned int snoc = topaz_ufs_provider(fdt, "qcom,bengal-system_noc");
	unsigned int bimc = topaz_ufs_provider(fdt, "qcom,bengal-bimc");
	unsigned int cnoc = topaz_ufs_provider(fdt, "qcom,bengal-config_noc");
	int apps = fdt_path_offset(fdt, "/soc/apps-smmu@0xc600000");
	unsigned int smmu = apps >= 0 ? fdt_get_phandle(fdt, apps) : 0;
	const unsigned int paths[] = { snoc, 28, bimc, 512, snoc, 28, cnoc, 536,
				       bimc, 0, cnoc, 558 };
	const unsigned int stream[] = { smmu, 0x120, 0 };
	const char names[] = "usb-ddr\0usb-ipa\0ddr-usb";
	int wrapper = usb->node[TOPAZ_USB_WRAPPER], phy = usb->node[TOPAZ_USB_PHY];

	return snoc && bimc && cnoc && smmu &&
	       !fdt_node_check_compatible(fdt, apps, "qcom,qsmmu-v500") &&
	       topaz_input_cells(fdt, usb->node[TOPAZ_USB_CORE], "iommus", stream, 3) &&
	       topaz_input_cells(fdt, wrapper, "interconnects", paths, 12) &&
	       topaz_ufs_names(fdt, wrapper, "interconnect-names", names, sizeof(names)) &&
	       topaz_storage_ldo(fdt, phy, "vdd-supply", 4, 720000, 1050000, 880000) &&
	       topaz_storage_ldo(fdt, phy, "vdda18-supply", 12, 1620000, 1980000, 1800000) &&
	       topaz_storage_ldo(fdt, phy, "vdda33-supply", 15, 2700000, 3544000, 3080000);
}

static inline int topaz_usb_fdt_check(const void *fdt, struct topaz_usb_fdt *out)
{
	unsigned int irq[] = { 0, 255, 4 };
	unsigned int reg[] = { 0x1613000, 0x110, 0x1612000, 4 };
	const fdt32_t *phys;
	int gcc, phy, gic, length;

	out->error = "board identity";
	if (!topaz_bootfb_fdt(fdt))
		return 0;
	out->error = "wrapper/core resources";
	gcc = topaz_input_find(fdt, "qcom,khaje-gcc", 0x1400000, 0x1f0000);
	out->node[TOPAZ_USB_WRAPPER] =
		topaz_input_find(fdt, "qcom,dwc-usb3-msm", 0x4e00000, 0x100000);
	if (gcc < 0 || out->node[TOPAZ_USB_WRAPPER] < 0 ||
	    !topaz_fdt_u32(fdt, out->node[TOPAZ_USB_WRAPPER], "#address-cells", 1) ||
	    !topaz_fdt_u32(fdt, out->node[TOPAZ_USB_WRAPPER], "#size-cells", 1))
		return 0;
	out->node[TOPAZ_USB_CORE] = topaz_usb_core(fdt, out->node[TOPAZ_USB_WRAPPER]);
	if (out->node[TOPAZ_USB_CORE] < 0)
		return 0;
	out->gcc = fdt_get_phandle(fdt, gcc);
	out->error = "GCC phandle";
	if (!out->gcc)
		return 0;
	out->error = "wrapper clocks";
	if (!topaz_usb_clocks(fdt, out->node[TOPAZ_USB_WRAPPER], out->gcc))
		return 0;
	out->error = "core IRQ255";
	if (!topaz_input_cells(fdt, out->node[TOPAZ_USB_CORE], "interrupts", irq, 3))
		return 0;
	out->error = "GIC interrupt parent";
	out->gic = topaz_input_irq_parent(fdt, out->node[1]);
	gic = fdt_node_offset_by_phandle(fdt, out->gic);
	if (gic < 0 || !topaz_input_available(fdt, gic) ||
	    fdt_node_check_compatible(fdt, gic, "arm,gic-v3") ||
	    !topaz_fdt_u32(fdt, gic, "#interrupt-cells", 3))
		return 0;
	out->error = "USB2 PHY reference";
	phys = fdt_getprop(fdt, out->node[1], "usb-phy", &length);
	if (!phys || (length != 4 && length != 8))
		return 0;
	phy = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(phys[0]));
	out->error = "Femto PHY resources";
	if (phy < 0 || !topaz_input_available(fdt, phy) ||
	    fdt_node_check_compatible(fdt, phy, "qcom,usb-hsphy-snps-femto") ||
	    (!topaz_input_cells(fdt, phy, "reg", reg, 4) &&
	     !topaz_input_cells(fdt, phy, "reg", reg, 2)))
		return 0;
	out->node[TOPAZ_USB_PHY] = phy;
	out->phy = fdt_get_phandle(fdt, phy);
	out->error = "Femto PHY phandle";
	if (!out->phy)
		return 0;
	/* No generic PHY binding is overwritten by this legacy handoff. */
	out->error = "generic PHY already assigned";
	if (fdt_getprop(fdt, out->node[1], "phys", NULL))
		return 0;
	out->error = NULL;
	return 1;
}

#endif
