/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_GPU_FDT_H
#define ORCA_TOPAZ_GPU_FDT_H

#include "topaz-ufs-fdt.h"

/* Only accept a symbol that still names the inspected, live resource. */
static inline int topaz_gpu_symbol(const void *fdt, const char *name, const char *path)
{
	int symbols = fdt_path_offset(fdt, "/__symbols__");
	int node = fdt_path_offset(fdt, path);
	unsigned int id;

	if (symbols < 0 || node < 0 || !topaz_input_available(fdt, node) ||
	    !topaz_ufs_names(fdt, symbols, name, path, strlen(path) + 1))
		return -1;
	id = fdt_get_phandle(fdt, node);
	return id && fdt_node_offset_by_phandle(fdt, id) == node ? node : -1;
}

static inline int topaz_gpu_rail(const void *fdt, int cc, const char *property,
				const char *rail, const char *resource)
{
	const fdt32_t *supply;
	int parent;

	if (!topaz_ufs_rail(fdt, cc, property, rail))
		return 0;
	supply = fdt_getprop(fdt, cc, property, NULL);
	parent = fdt_parent_offset(fdt, fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*supply)));
	return parent >= 0 && topaz_fdt_u32(fdt, parent, "qcom,resource-id", 0) &&
	       topaz_ufs_names(fdt, parent, "qcom,resource-name", resource, strlen(resource) + 1);
}

static inline const char *topaz_gpu_check(const void *fdt, const struct topaz_input_fdt *board)
{
	static const unsigned int zap_reg[] = { 0, 0x55615000, 0, 0x2000 };
	static const unsigned int mmu_reg[] = { 0x59a0000, 0x10000, 0x59c2000, 0x20 };
	static const unsigned int mmu_irq[] = {
		0, 163, 4, 0, 167, 4, 0, 168, 4, 0, 169, 4, 0, 170, 4,
		0, 171, 4, 0, 172, 4, 0, 173, 4, 0, 174, 4,
	};
	static const unsigned int bin_reg[] = { 0x6006, 2 }, bits[] = { 5, 8 };
	static const unsigned int irq[] = { 0, 194, 1 };
	static const char names[] = "bi_tcxo\0gpll0_out_main\0gpll0_out_main_div";
	unsigned int gcc = board->gcc, cc_clks[] = { 0, 0, gcc, 73, gcc, 74 };
	unsigned int mmu_clks[] = { gcc, 76, gcc, 77, 0, 0, 0, 12 }, mbox[2] = { 0, 0 };
	int gpu, cc, mmu, bin, zap, apcs, glink, ram, gic, len;

	gpu = topaz_gpu_symbol(fdt, "msm_gpu", "/soc/qcom,kgsl-3d0@5900000");
	if (gpu < 0 || fdt_getprop(fdt, gpu, "compatible", NULL) ||
	    fdt_getprop(fdt, gpu, "reg", NULL) || fdt_first_subnode(fdt, gpu) != -FDT_ERR_NOTFOUND ||
	    fdt_path_offset(fdt, "/soc/gmu@596a000") != -FDT_ERR_NOTFOUND ||
	    fdt_path_offset(fdt, "/soc/gpu@5900000") != -FDT_ERR_NOTFOUND)
		return "GPU node already owned or missing";
	zap = topaz_gpu_symbol(fdt, "pil_gpu_mem", "/reserved-memory/gpu_region@55615000");
	if (zap < 0 || !topaz_input_cells(fdt, zap, "reg", zap_reg, 4) ||
	    !fdt_getprop(fdt, zap, "no-map", &len) || len || fdt_getprop(fdt, zap, "reusable", NULL))
		return "ZAP reservation";
	bin = topaz_gpu_symbol(fdt, "gpu_speed_bin", "/soc/qfprom@1b40000/gpu_speed_bin@6006");
	if (bin < 0 || fdt_parent_offset(fdt, bin) != topaz_input_find(fdt, "qcom,qfprom", 0x1b40000, 0x7000) ||
	    !fdt_getprop(fdt, fdt_parent_offset(fdt, bin), "read-only", NULL) ||
	    !topaz_input_cells(fdt, bin, "reg", bin_reg, 2) || !topaz_input_cells(fdt, bin, "bits", bits, 2))
		return "QFPROM speed bin";
	cc = topaz_gpu_symbol(fdt, "gpucc", "/soc/clock-controller@5990000");
	cc_clks[0] = topaz_ufs_provider(fdt, "qcom,rpmcc-khaje");
	if (cc < 0 || cc != topaz_input_find(fdt, "qcom,khaje-gpucc", 0x5990000, 0x9000) ||
	    topaz_gpu_symbol(fdt, "gcc", "/soc/clock-controller@1400000") != board->node[TOPAZ_GCC] ||
	    topaz_gpu_symbol(fdt, "xo_board", "/soc/clocks/xo_board") != board->node[TOPAZ_XO] ||
	    !cc_clks[0] || !topaz_input_cells(fdt, cc, "clocks", cc_clks, 6) ||
	    !topaz_ufs_names(fdt, cc, "clock-names", names, sizeof(names)) ||
	    !topaz_fdt_u32(fdt, cc, "#clock-cells", 1) || fdt_getprop(fdt, cc, "power-domains", NULL))
		return "GPUCC clocks";
	if (!topaz_gpu_rail(fdt, cc, "vdd_cx-supply", "pm6125_s3_level", "rwcx") ||
	    !topaz_gpu_rail(fdt, cc, "vdd_mx-supply", "pm6125_s5_level", "rwmx"))
		return "RPM CX/MX";
	gic = topaz_gpu_symbol(fdt, "intc", "/soc/interrupt-controller@f200000");
	if (gic < 0 || fdt_node_check_compatible(fdt, gic, "arm,gic-v3") ||
	    !topaz_fdt_u32(fdt, gic, "#interrupt-cells", 3))
		return "GIC";
	mmu = topaz_gpu_symbol(fdt, "kgsl_smmu", "/soc/kgsl-smmu@0x59a0000");
	mmu_clks[4] = mmu_clks[6] = fdt_get_phandle(fdt, cc);
	if (mmu < 0 || fdt_node_check_compatible(fdt, mmu, "qcom,qsmmu-v500") ||
	    fdt_node_check_compatible(fdt, mmu, "qcom,adreno-smmu") ||
	    !topaz_fdt_u32(fdt, mmu, "#iommu-cells", 2) || !topaz_fdt_u32(fdt, mmu, "#global-interrupts", 1) ||
	    topaz_input_irq_parent(fdt, mmu) != fdt_get_phandle(fdt, gic) ||
	    !topaz_input_cells(fdt, mmu, "reg", mmu_reg, 4) ||
	    !topaz_input_cells(fdt, mmu, "interrupts", mmu_irq, 27) ||
	    !topaz_input_cells(fdt, mmu, "clocks", mmu_clks, 8))
		return "GPU SMMU";
	apcs = topaz_gpu_symbol(fdt, "apcs_glb", "/soc/mailbox@0f111000");
	glink = fdt_path_offset(fdt, "/soc/rpm-glink");
	ram = topaz_input_find(fdt, "qcom,rpm-msg-ram", 0x45f0000, 0x7000);
	if (apcs < 0 || apcs != topaz_input_find(fdt, "qcom,bengal-apcs-hmss-global", 0xf111000, 0x1000) ||
	    !topaz_fdt_u32(fdt, apcs, "#mbox-cells", 1))
		return "APCS mailbox";
	mbox[0] = fdt_get_phandle(fdt, apcs);
	if (glink < 0 || ram < 0 || !fdt_get_phandle(fdt, ram) || !topaz_input_available(fdt, glink) ||
	    fdt_node_check_compatible(fdt, glink, "qcom,glink-rpm") ||
	    fdt_first_subnode(fdt, glink) != -FDT_ERR_NOTFOUND ||
	    !topaz_fdt_u32(fdt, glink, "qcom,rpm-msg-ram", fdt_get_phandle(fdt, ram)) ||
	    topaz_input_irq_parent(fdt, glink) != fdt_get_phandle(fdt, gic) ||
	    !topaz_input_cells(fdt, glink, "interrupts", irq, 3) ||
	    !topaz_input_cells(fdt, glink, "mboxes", mbox, 2))
		return "RPM GLINK";
	return NULL;
}

#endif
