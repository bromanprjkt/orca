/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_STORAGE_FDT_H
#define ORCA_TOPAZ_STORAGE_FDT_H

#include "topaz-ufs-fdt.h"

#ifdef __KERNEL__
extern const char *topaz_ufs_rejection;
#endif

struct topaz_noc {
	const char *path;
	const char *compatible;
	unsigned int address, size, clock;
};

static const struct topaz_noc topaz_nocs[] = {
	{ "/soc/interconnect@1880000", "qcom,bengal-system_noc", 0x1880000, 0x5f080, 4 },
	{ "/soc/interconnect@1900000", "qcom,bengal-config_noc", 0x1900000, 0x6200, 28 },
	{ "/soc/interconnect@4480000", "qcom,bengal-bimc", 0x4480000, 0x80000, 6 },
};

static inline int topaz_storage_ldo(const void *fdt, int consumer, const char *name,
				    unsigned int id, unsigned int min_uv, unsigned int max_uv,
				    unsigned int init_uv)
{
	int len, node, resource;
	const fdt32_t *supply = fdt_getprop(fdt, consumer, name, &len);

	if (!supply || len != 4)
		return 0;
	node = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*supply));
	if (node < 0 || !topaz_input_available(fdt, node) ||
	    fdt_node_check_compatible(fdt, node, "qcom,rpm-smd-regulator") ||
	    !topaz_fdt_u32(fdt, node, "qcom,set", 3) ||
	    !topaz_fdt_u32(fdt, node, "qcom,init-voltage", init_uv) ||
	    !topaz_fdt_u32(fdt, node, "regulator-min-microvolt", min_uv) ||
	    !topaz_fdt_u32(fdt, node, "regulator-max-microvolt", max_uv))
		return 0;
	resource = fdt_parent_offset(fdt, node);
	return resource >= 0 &&
	       !fdt_node_check_compatible(fdt, resource, "qcom,rpm-smd-regulator-resource") &&
	       topaz_ufs_names(fdt, resource, "qcom,resource-name", "ldoa", sizeof("ldoa")) &&
	       topaz_fdt_u32(fdt, resource, "qcom,resource-id", id);
}

/* VDDIO is independent of UFS. Unknown panel wiring must neither enable L9
 * nor prevent the storage overlay from being applied.
 */
static inline int topaz_panel_vddio(const void *fdt)
{
	int dsi = fdt_path_offset(fdt, "/soc/qcom,dsi-display-primary");
	int group = fdt_path_offset(fdt, "/soc/dsi_panel_pwr_supply_no_labibb");
	const fdt32_t *panel_ref;
	int panel, entry, len;

	if (dsi < 0 || group < 0 || !topaz_input_available(fdt, dsi) ||
	    fdt_node_check_compatible(fdt, dsi, "qcom,dsi-display") ||
	    !topaz_storage_ldo(fdt, dsi, "vddio-supply", 9, 1504000, 2000000, 1800000))
		return 0;
	panel_ref = fdt_getprop(fdt, dsi, "qcom,dsi-default-panel", &len);
	if (!panel_ref || len != sizeof(*panel_ref))
		return 0;
	panel = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*panel_ref));
	entry = fdt_subnode_offset(fdt, group, "qcom,panel-supply-entry@0");
	return panel >= 0 && entry >= 0 && topaz_input_available(fdt, panel) &&
	       topaz_input_available(fdt, group) && topaz_input_available(fdt, entry) &&
	       fdt_get_phandle(fdt, group) &&
	       topaz_fdt_u32(fdt, panel, "qcom,panel-supply-entries", fdt_get_phandle(fdt, group)) &&
	       topaz_ufs_names(fdt, entry, "qcom,supply-name", "vddio", sizeof("vddio")) &&
	       topaz_fdt_u32(fdt, entry, "qcom,supply-min-voltage", 1800000) &&
	       topaz_fdt_u32(fdt, entry, "qcom,supply-max-voltage", 1800000) &&
	       topaz_fdt_u32(fdt, entry, "qcom,supply-enable-load", 62000);
}

static inline int topaz_enable_panel_vddio(void *dtbo, const void *fdt)
{
	int regs = fdt_node_offset_by_compatible(dtbo, -1, "qcom,rpm-pm6125-regulators");
	int ldo = regs < 0 ? regs : fdt_subnode_offset(dtbo, regs, "l9");

	return ldo >= 0 && topaz_panel_vddio(fdt) &&
	       topaz_ufs_names(dtbo, ldo, "status", "disabled", sizeof("disabled")) &&
	       topaz_fdt_u32(dtbo, ldo, "regulator-min-microvolt", 1800000) &&
	       topaz_fdt_u32(dtbo, ldo, "regulator-max-microvolt", 1800000) &&
	       topaz_fdt_u32(dtbo, ldo, "regulator-system-load", 62000) &&
	       !fdt_nop_property(dtbo, ldo, "status");
}

/* ABL is still scanning out the splash while the storage PHY powers up. */
static inline int topaz_scanout_check(const void *fdt)
{
	unsigned int rpm = topaz_ufs_provider(fdt, "qcom,rpmcc-khaje");
	unsigned int mmrt = topaz_ufs_provider(fdt, "qcom,bengal-mmrt_virt");
	unsigned int bimc = topaz_ufs_provider(fdt, "qcom,bengal-bimc");
	const unsigned int clocks[] = { rpm, 108, rpm, 109 };
	const unsigned int vote[] = { 2400000, 0, 1600000 };
	const unsigned int path[] = { mmrt, 14, bimc, 512, bimc, 0,
				      topaz_ufs_provider(fdt, "qcom,bengal-config_noc"), 530 };
	int bus = fdt_path_offset(fdt, "/soc/interconnect@1");
	int mdp = fdt_path_offset(fdt, "/soc/qcom,mdss_mdp");
	int phy = fdt_path_offset(fdt, "/soc/qcom,mdss_dsi_phy0@5e94400");
	int ctrl = fdt_path_offset(fdt, "/soc/qcom,mdss_dsi_ctrl0@5e94000");

	return rpm && mmrt && bimc && path[6] && bus >= 0 && mdp >= 0 && phy >= 0 && ctrl >= 0 &&
	       fdt_get_phandle(fdt, bus) == mmrt &&
	       topaz_fdt_u32(fdt, bus, "#interconnect-cells", 1) &&
	       topaz_input_cells(fdt, bus, "clocks", clocks, 4) &&
	       topaz_fdt_u32(fdt, bus, "qcom,util-factor", 139) &&
	       !fdt_node_check_compatible(fdt, mdp, "qcom,sde-kms") &&
	       topaz_input_cells(fdt, mdp, "interconnects", path, 8) &&
	       topaz_input_cells(fdt, mdp, "qcom,sde-ib-bw-vote", vote, 3) &&
	       topaz_storage_ldo(fdt, phy, "vdda-0p9-supply", 4, 720000, 1050000, 880000) &&
	       topaz_storage_ldo(fdt, ctrl, "vdda-1p2-supply", 18, 1100000, 1300000, 1232000);
}

static inline int topaz_storage_nocs(const void *fdt, const struct topaz_input_fdt *board)
{
	unsigned int i, rpm = topaz_ufs_provider(fdt, "qcom,rpmcc-khaje");
	static const char names[] = "bus\0bus_a";

	if (!rpm || !board->gcc)
		return 0;
	for (i = 0; i < sizeof(topaz_nocs) / sizeof(*topaz_nocs); i++) {
		const struct topaz_noc *noc = &topaz_nocs[i];
		unsigned int clocks[] = { rpm, noc->clock, rpm, noc->clock + 1,
					  board->gcc, 56, board->gcc, 116 };
		int n = topaz_input_find(fdt, noc->compatible, noc->address, noc->size);

		if (n < 0 || n != fdt_path_offset(fdt, noc->path) ||
		    !topaz_fdt_u32(fdt, n, "#interconnect-cells", 1) ||
		    !topaz_ufs_names(fdt, n, "clock-names", names, sizeof(names)) ||
		    !topaz_input_cells(fdt, n, "clocks", clocks, i ? 4 : 8) ||
		    !fdt_getprop(fdt, n, "qcom,keepalive", NULL) ||
		    (i == 2 && !topaz_fdt_u32(fdt, n, "qcom,util-factor", 153)))
			return 0;
	}
	return 1;
}

static inline const char *topaz_storage_smmu_error(const void *fdt, unsigned int gic)
{
	const unsigned int reg[] = { 0xc600000, 0x80000, 0xc782000, 0x20 };
	const unsigned int handoff[] = { 0x420, 2 };
	const unsigned int path[] = { topaz_ufs_provider(fdt, "qcom,bengal-bimc"), 0,
				      topaz_ufs_provider(fdt, "qcom,bengal-system_noc"), 572 };
	int mmu = fdt_path_offset(fdt, "/soc/apps-smmu@0xc600000"), len;
	int sde = fdt_path_offset(fdt, "/soc/qcom,smmu_sde_unsec_cb");
	unsigned int display[] = { 0, 0x420, 2 };
	const fdt32_t *irq;
	unsigned int i;

	if (mmu < 0 || !gic || topaz_input_irq_parent(fdt, mmu) != gic ||
	    !topaz_input_cells(fdt, mmu, "reg", reg, 4) ||
	    !topaz_input_cells(fdt, mmu, "interconnects", path, 4) ||
	    !topaz_fdt_u32(fdt, mmu, "#global-interrupts", 1) ||
	    fdt_getprop(fdt, mmu, "interrupts-extended", NULL))
		return "SMMU resources";
	if (!topaz_fdt_optional_count(fdt, mmu, "qcom,num-smr-override"))
		return "SMMU stream count";
	if (!topaz_fdt_optional_count(fdt, mmu, "qcom,num-context-banks-override"))
		return "SMMU bank count";
	/* Firmware may omit the handoff hint. The SDE endpoint below and
	 * live SMR/S2CR registers still define which translations survive.
	 */
	if ((fdt_getprop(fdt, mmu, "qcom,handoff-smrs", &len) ||
	     len != -FDT_ERR_NOTFOUND) &&
	    !topaz_input_cells(fdt, mmu, "qcom,handoff-smrs", handoff, 2))
		return "SMMU display handoff";
	display[0] = fdt_get_phandle(fdt, mmu);
	if (!display[0] || sde < 0 || !topaz_input_available(fdt, sde) ||
	    fdt_node_check_compatible(fdt, sde, "qcom,smmu_sde_unsec") ||
	    !topaz_input_cells(fdt, sde, "iommus", display, 3))
		return "SDE stream 0x420";
	irq = fdt_getprop(fdt, mmu, "interrupts", &len);
	if (!irq || len != 65 * 3 * 4)
		return "SMMU IRQ count";
	for (i = 0; i < 65; i++, irq += 3)
		if (fdt32_to_cpu(irq[0]) || fdt32_to_cpu(irq[1]) != (i ? 87 + i : 81) ||
		    fdt32_to_cpu(irq[2]) != 4)
			return "SMMU IRQ map";
	return NULL;
}

static inline const char *topaz_storage_check(const void *fdt, const struct topaz_input_fdt *board,
					       const struct topaz_ufs_fdt *ufs)
{
	const unsigned int irq[] = { 0, 194, 1 };
	unsigned int mbox[2] = {}, gic;
	const char *error;
	int apcs, ram, glink, gdsc, intc;

	if (ufs->host != fdt_path_offset(fdt, "/soc/ufshc@4804000") ||
	    ufs->phy != fdt_path_offset(fdt, "/soc/ufsphy_mem@4807000"))
		return "UFS target paths";
	gdsc = topaz_input_find(fdt, "qcom,gdsc", 0x1445004, 4);
	if (gdsc < 0 || !fdt_get_phandle(fdt, gdsc) ||
	    !topaz_fdt_u32(fdt, ufs->host, "vdd-hba-supply", fdt_get_phandle(fdt, gdsc)) ||
	    !fdt_getprop(fdt, ufs->host, "vdd-hba-fixed-regulator", NULL) ||
	    !topaz_ufs_rail(fdt, ufs->host, "vdd-hba-supply", "gcc_ufs_phy_gdsc"))
		return "UFS GDSC";
	if (!topaz_storage_ldo(fdt, ufs->host, "vcc-supply", 24, 2700000, 3544000, 2960000) ||
	    !topaz_storage_ldo(fdt, ufs->host, "vccq2-supply", 11, 1700000, 1950000, 1800000) ||
	    !topaz_storage_ldo(fdt, ufs->host, "qcom,vddp-ref-clk-supply", 18, 1100000, 1300000, 1232000) ||
	    !topaz_storage_ldo(fdt, ufs->phy, "vdda-phy-supply", 4, 720000, 1050000, 880000) ||
	    !topaz_storage_ldo(fdt, ufs->phy, "vdda-pll-supply", 18, 1100000, 1300000, 1232000))
		return "PM6125 LDO resources";
	if (!topaz_scanout_check(fdt))
		return "ABL display rails or bandwidth";
	if (!topaz_storage_nocs(fdt, board))
		return "Bengal interconnects";
	intc = fdt_path_offset(fdt, "/soc/interrupt-controller@f200000");
	if (intc < 0 || fdt_node_check_compatible(fdt, intc, "arm,gic-v3") ||
	    !topaz_fdt_u32(fdt, intc, "#interrupt-cells", 3))
		return "GIC";
	gic = fdt_get_phandle(fdt, intc);
	error = topaz_storage_smmu_error(fdt, gic);
	if (error)
		return error;
	apcs = topaz_input_find(fdt, "qcom,bengal-apcs-hmss-global", 0xf111000, 0x1000);
	if (apcs < 0 || apcs != fdt_path_offset(fdt, "/soc/mailbox@0f111000") ||
	    !topaz_fdt_u32(fdt, apcs, "#mbox-cells", 1))
		return "APCS mailbox";
	mbox[0] = fdt_get_phandle(fdt, apcs);
	glink = fdt_path_offset(fdt, "/soc/rpm-glink");
	ram = topaz_input_find(fdt, "qcom,rpm-msg-ram", 0x45f0000, 0x7000);
	if (!mbox[0] || glink < 0 || ram < 0 || !fdt_get_phandle(fdt, ram) ||
	    !topaz_input_available(fdt, glink) || fdt_node_check_compatible(fdt, glink, "qcom,glink-rpm") ||
	    fdt_first_subnode(fdt, glink) != -FDT_ERR_NOTFOUND ||
	    !topaz_fdt_u32(fdt, glink, "qcom,rpm-msg-ram", fdt_get_phandle(fdt, ram)) ||
	    topaz_input_irq_parent(fdt, glink) != gic ||
	    !topaz_input_cells(fdt, glink, "interrupts", irq, 3) ||
	    !topaz_input_cells(fdt, glink, "mboxes", mbox, 2))
		return "RPM GLINK";
	return NULL;
}

/* Only local fixups are needed. Do not require symbols in the ABL tree. */
static inline int topaz_storage_overlay(void *dtbo, unsigned int size, unsigned int xo,
				       unsigned int mmrt, unsigned int bimc)
{
	const unsigned int empty[] = { 0, 14, 0, 512 };
	fdt32_t path[] = { cpu_to_fdt32(mmrt), cpu_to_fdt32(14),
			  cpu_to_fdt32(bimc), cpu_to_fdt32(512) };
	int node, symbols;

	if (!xo || !mmrt || !bimc || size < sizeof(struct fdt_header) || fdt_check_header(dtbo) ||
	    fdt_totalsize(dtbo) > size || fdt_path_offset(dtbo, "/__fixups__") != -FDT_ERR_NOTFOUND)
		return 0;
	node = fdt_node_offset_by_compatible(dtbo, -1, "xiaomi,topaz-abl-scanout");
	if (node < 0 || !topaz_input_cells(dtbo, node, "interconnects", empty, 4) ||
	    fdt_setprop_inplace(dtbo, node, "interconnects", path, sizeof(path)))
		return 0;
	node = fdt_node_offset_by_compatible(dtbo, -1, "qcom,rpmcc-sm6225");
	if (node < 0 || !topaz_fdt_u32(dtbo, node, "clocks", 0) ||
	    fdt_setprop_inplace_u32(dtbo, node, "clocks", xo))
		return 0;
	symbols = fdt_path_offset(dtbo, "/__symbols__");
	return symbols == -FDT_ERR_NOTFOUND || (symbols >= 0 && !fdt_nop_node(dtbo, symbols));
}

#endif
