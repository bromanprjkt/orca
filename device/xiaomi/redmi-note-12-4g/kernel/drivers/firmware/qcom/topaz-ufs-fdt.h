/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_UFS_FDT_H
#define ORCA_TOPAZ_UFS_FDT_H

#include "topaz-input-fdt.h"

struct topaz_ufs_fdt {
	int host, phy;
	unsigned int phy_id;
};

static inline unsigned int topaz_ufs_provider(const void *fdt, const char *type)
{
	int node = fdt_node_offset_by_compatible(fdt, -1, type);

	if (node < 0 || !topaz_input_available(fdt, node) ||
	    fdt_node_offset_by_compatible(fdt, node, type) != -FDT_ERR_NOTFOUND)
		return 0;
	return fdt_get_phandle(fdt, node);
}

static inline int topaz_ufs_names(const void *fdt, int node, const char *name,
				 const char *expected, int size)
{
	int len;
	const char *names = fdt_getprop(fdt, node, name, &len);

	return names && len == size && !memcmp(names, expected, size);
}

static inline int topaz_ufs_rail(const void *fdt, int node, const char *name,
				const char *rail)
{
	const fdt32_t *supply;
	int provider, len;

	supply = fdt_getprop(fdt, node, name, &len);
	if (!supply || len != 4)
		return 0;
	provider = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*supply));
	if (provider < 0 || !topaz_input_available(fdt, provider))
		return 0;
	return topaz_ufs_names(fdt, provider, "regulator-name", rail, strlen(rail) + 1);
}

/* Only translate the known Khaje binding. Retain all interconnect, SMMU and
 * regulator dependencies. A missing provider must defer the storage probe.
 */
static inline const char *topaz_ufs_check(const void *fdt, const struct topaz_input_fdt *board,
					 struct topaz_ufs_fdt *out)
{
	static const char path_names[] = "ufs-ddr\0cpu-ufs";
	const unsigned int reg[] = { 0x4804000, 0x3000, 0x4810000, 0x8000 };
	const unsigned int irq[] = { 0, 356, 4 };
	unsigned int gpio[] = { board->gpio, 113, 1 };
	unsigned int g = board->gcc, rpm, host_id, reset[2], smmu[] = { 0, 0x100, 0 };
	unsigned int paths[] = { 0, 29, 0, 512, 0, 0, 0, 574 };
	unsigned int clocks[] = { g, 119, g, 115, g, 118, g, 131, g, 121,
				  0, 0, g, 129, g, 125, g, 127 };
	unsigned int phy_clocks[] = { 0, 0, g, 123, g, 117, g, 126, g, 128,
				      g, 130, g, 125, g, 127, g, 129 };
	int host, phy, parent, iommu;

	if (!topaz_bootfb_fdt(fdt) || !g || !board->gpio || !board->xo)
		return "board";
	host = fdt_node_offset_by_compatible(fdt, -1, "qcom,ufshc");
	phy = topaz_input_find(fdt, "qcom,ufs-phy-qmp-v4-khaje", 0x4807000, 0xe00);
	if (host < 0 || phy < 0 || !topaz_input_available(fdt, host) ||
	    fdt_node_offset_by_compatible(fdt, host, "qcom,ufshc") != -FDT_ERR_NOTFOUND)
		return "host or PHY";
	parent = fdt_parent_offset(fdt, board->node[TOPAZ_GCC]);
	if (parent < 0 || fdt_parent_offset(fdt, host) != parent ||
	    fdt_parent_offset(fdt, phy) != parent ||
	    !topaz_input_cells(fdt, host, "reg", reg, 4) ||
	    !topaz_input_cells(fdt, host, "interrupts", irq, 3) ||
	    fdt_getprop(fdt, host, "interrupts-extended", NULL) ||
	    !topaz_input_cells(fdt, host, "reset-gpios", gpio, 3))
		return "host resources";
	host_id = fdt_get_phandle(fdt, host);
	out->phy_id = fdt_get_phandle(fdt, phy);
	reset[0] = host_id;
	reset[1] = 0;
	if (!host_id || !out->phy_id || !topaz_fdt_u32(fdt, host, "phys", out->phy_id) ||
	    !topaz_ufs_names(fdt, host, "phy-names", "ufsphy", sizeof("ufsphy")) ||
	    !topaz_fdt_u32(fdt, host, "#reset-cells", 1) ||
	    !topaz_fdt_u32(fdt, phy, "#phy-cells", 0) ||
	    !topaz_input_cells(fdt, phy, "resets", reset, 2) ||
	    fdt_getprop(fdt, host, "resets", NULL) ||
	    fdt_getprop(fdt, host, "power-domains", NULL) ||
	    fdt_getprop(fdt, phy, "power-domains", NULL) ||
	    !topaz_fdt_u32(fdt, host, "lanes-per-direction", 2) ||
	    !topaz_fdt_u32(fdt, phy, "lanes-per-direction", 2) ||
	    !topaz_fdt_u32(fdt, host, "limit-rx-hs-gear", 3) ||
	    !topaz_fdt_u32(fdt, host, "limit-tx-hs-gear", 3))
		return "PHY wiring";
	rpm = topaz_ufs_provider(fdt, "qcom,rpmcc-khaje");
	clocks[10] = rpm;
	phy_clocks[0] = rpm;
	if (!rpm || !topaz_input_cells(fdt, host, "clocks", clocks, 18) ||
	    !topaz_input_cells(fdt, phy, "clocks", phy_clocks, 18))
		return "clock map";
	if (!topaz_ufs_rail(fdt, host, "vcc-supply", "pm6125_l24") ||
	    !topaz_ufs_rail(fdt, host, "vccq2-supply", "pm6125_l11") ||
	    !topaz_ufs_rail(fdt, phy, "vdda-phy-supply", "pm6125_l4") ||
	    !topaz_ufs_rail(fdt, phy, "vdda-pll-supply", "pm6125_l18"))
		return "PM6125 supplies";
	iommu = fdt_subnode_offset(fdt, parent, "apps-smmu@0xc600000");
	if (iommu < 0 || fdt_node_check_compatible(fdt, iommu, "qcom,qsmmu-v500") ||
	    !topaz_input_available(fdt, iommu) || !topaz_fdt_u32(fdt, iommu, "#iommu-cells", 2))
		return "SMMU";
	smmu[0] = fdt_get_phandle(fdt, iommu);
	paths[0] = topaz_ufs_provider(fdt, "qcom,bengal-system_noc");
	paths[2] = topaz_ufs_provider(fdt, "qcom,bengal-bimc");
	paths[4] = paths[2];
	paths[6] = topaz_ufs_provider(fdt, "qcom,bengal-config_noc");
	if (!smmu[0] || !paths[0] || !paths[2] || !paths[6] ||
	    !topaz_ufs_names(fdt, host, "interconnect-names", path_names, sizeof(path_names)) ||
	    !topaz_input_cells(fdt, host, "iommus", smmu, 3) ||
	    !topaz_input_cells(fdt, host, "interconnects", paths, 8))
		return "DMA or interconnect";
	out->host = host;
	out->phy = phy;
	return NULL;
}

#endif
