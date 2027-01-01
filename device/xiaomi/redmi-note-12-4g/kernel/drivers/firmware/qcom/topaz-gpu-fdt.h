/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_GPU_FDT_H
#define ORCA_TOPAZ_GPU_FDT_H

#include "topaz-ufs-fdt.h"

/* ABL may remove __symbols__. A surviving symbol must still name its resource. */
static inline int topaz_gpu_symbol(const void *fdt, const char *name, const char *path)
{
	int symbols = fdt_path_offset(fdt, "/__symbols__");
	int node = fdt_path_offset(fdt, path);
	unsigned int id;

	if (node < 0 || !topaz_input_available(fdt, node) ||
	    (symbols >= 0 && fdt_getprop(fdt, symbols, name, NULL) &&
	     !topaz_ufs_names(fdt, symbols, name, path, strlen(path) + 1)))
		return -1;
	id = fdt_get_phandle(fdt, node);
	return id && fdt_node_offset_by_phandle(fdt, id) == node ? node : -1;
}

static inline int topaz_gpu_legacy(const void *fdt, int gpu, unsigned int cc,
				   unsigned int gcc, unsigned int gic)
{
	const unsigned int reg[] = { 0x5900000, 0x90000, 0x5961000, 0x800 };
	const unsigned int irq[] = { 0, 177, 4 };
	const char types[] = "qcom,kgsl-3d0\0qcom,kgsl-3d";
	const unsigned int clocks[] = { cc, 10, cc, 7, gcc, 3, cc, 0, gcc, 76, cc, 4,
		cc, 12, topaz_ufs_provider(fdt, "qcom,rpmcc-khaje"), 24,
		cc, 0, gcc, 76, cc, 12, gcc, 77 };
	int len;
	const fdt32_t *actual = fdt_getprop(fdt, gpu, "clocks", &len);

	/* The QDSS clock index varies with the vendor clock table. It is removed. */
	if (!actual || len != sizeof(clocks) || !fdt32_to_cpu(actual[14]))
		return 0;
	for (unsigned int i = 0; i < sizeof(clocks) / sizeof(clocks[0]); i++)
		if (i != 15 && fdt32_to_cpu(actual[i]) != clocks[i])
			return 0;
	return topaz_ufs_names(fdt, gpu, "compatible", types, sizeof(types)) &&
	       topaz_input_cells(fdt, gpu, "reg", reg, 4) &&
	       topaz_input_cells(fdt, gpu, "interrupts", irq, 3) &&
	       topaz_input_irq_parent(fdt, gpu) == gic &&
	       topaz_fdt_u32(fdt, gpu, "qcom,chipid", 0x06010001) &&
	       !fdt_getprop(fdt, gpu, "power-domains", NULL) &&
	       !fdt_getprop(fdt, gpu, "qcom,gmu", NULL);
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

static inline int topaz_gpu_legacy_iommu(const void *fdt, unsigned int mmu)
{
	const unsigned int reg[] = { 0x59a0000, 0x10000 };
	const unsigned int protect[] = { 0xa0000, 0x10000 };
	const char * const names[] = { "gfx3d_user", "gfx3d_secure" };
	int parent = fdt_path_offset(fdt, "/soc/qcom,kgsl-iommu@59a0000"), n;
	unsigned int i, count = 0;

	if (parent == -FDT_ERR_NOTFOUND)
		return 1;
	if (parent < 0 || fdt_node_check_compatible(fdt, parent, "qcom,kgsl-smmu-v2") ||
	    !topaz_input_cells(fdt, parent, "reg", reg, 2) ||
	    !topaz_input_cells(fdt, parent, "qcom,protect", protect, 2))
		return 0;
	for (i = 0; i < 2; i++) {
		unsigned int stream[] = { mmu, i ? 2 : 0, i ? 0 : 1 };

		n = fdt_subnode_offset(fdt, parent, names[i]);
		if (n < 0 || fdt_node_check_compatible(fdt, n, "qcom,smmu-kgsl-cb") ||
		    !topaz_input_cells(fdt, n, "iommus", stream, 3))
			return 0;
	}
	fdt_for_each_subnode(n, fdt, parent)
		count++;
	return count == 2;
}

/* Follow the GPU's existing reservation. ABL can relocate reserved memory. */
static inline int topaz_gpu_zap(const void *fdt, int gpu)
{
	const fdt32_t *value;
	unsigned int id, base;
	int shader, node, parent, symbols, len;
	char path[160];

	shader = fdt_subnode_offset(fdt, gpu, "zap-shader");
	if (shader == -FDT_ERR_NOTFOUND &&
	    !fdt_getprop(fdt, gpu, "compatible", NULL) &&
	    !fdt_getprop(fdt, gpu, "reg", NULL) &&
	    fdt_first_subnode(fdt, gpu) == -FDT_ERR_NOTFOUND) {
		/* Preserve support for the unowned placeholder in the reference tree. */
		node = topaz_gpu_symbol(fdt, "pil_gpu_mem",
					"/reserved-memory/gpu_region@55615000");
	} else {
		value = fdt_getprop(fdt, shader, "memory-region", &len);
		if (!value || len != sizeof(*value) || !(id = fdt32_to_cpu(*value)))
			return -1;
		node = fdt_node_offset_by_phandle(fdt, id);
	}
	parent = fdt_path_offset(fdt, "/reserved-memory");
	if (node < 0 || parent < 0 || fdt_parent_offset(fdt, node) != parent ||
	    !topaz_input_available(fdt, node) ||
	    !topaz_fdt_u32(fdt, parent, "#address-cells", 2) ||
	    !topaz_fdt_u32(fdt, parent, "#size-cells", 2) ||
	    fdt_getprop(fdt, node, "reusable", NULL) ||
	    !fdt_getprop(fdt, node, "no-map", &len) || len)
		return -1;
	value = fdt_getprop(fdt, node, "reg", &len);
	if (!value || len != 4 * sizeof(*value) || fdt32_to_cpu(value[0]) ||
	    fdt32_to_cpu(value[2]) || fdt32_to_cpu(value[3]) != 0x2000)
		return -1;
	base = fdt32_to_cpu(value[1]);
	if (!base || (base & 0xfff) || base > 0xffffdfff ||
	    (base < TOPAZ_FB_BASE + TOPAZ_FB_RESERVED && base + 0x2000 > TOPAZ_FB_BASE))
		return -1;
	symbols = fdt_path_offset(fdt, "/__symbols__");
	if (symbols >= 0 && fdt_getprop(fdt, symbols, "pil_gpu_mem", NULL) &&
	    (fdt_get_path(fdt, node, path, sizeof(path)) ||
	     !topaz_ufs_names(fdt, symbols, "pil_gpu_mem", path, strlen(path) + 1)))
		return -1;
	return node;
}

static inline const char *topaz_gpu_check(const void *fdt, const struct topaz_input_fdt *board)
{
	static const unsigned int mmu_reg[] = { 0x59a0000, 0x10000, 0x59c2000, 0x20 };
	static const unsigned int mmu_irq[] = {
		0, 163, 4, 0, 167, 4, 0, 168, 4, 0, 169, 4, 0, 170, 4,
		0, 171, 4, 0, 172, 4, 0, 173, 4, 0, 174, 4,
	};
	static const unsigned int bin_reg[] = { 0x6006, 2 }, bits[] = { 5, 8 };
	static const char names[] = "bi_tcxo\0gpll0_out_main\0gpll0_out_main_div";
	static const char smmu_types[] = "qcom,qsmmu-v500\0qcom,adreno-smmu";
	unsigned int gcc = board->gcc, cc_clks[] = { 0, 0, gcc, 73, gcc, 74 };
	unsigned int mmu_clks[] = { gcc, 76, gcc, 77, 0, 0, 0, 12 };
	int gpu, cc, mmu, bin, gic;

	gpu = topaz_gpu_symbol(fdt, "msm_gpu", "/soc/qcom,kgsl-3d0@5900000");
	if (gpu < 0 ||
	    fdt_path_offset(fdt, "/soc/gmu@596a000") != -FDT_ERR_NOTFOUND ||
	    fdt_path_offset(fdt, "/soc/gpu@5900000") != -FDT_ERR_NOTFOUND)
		return "GPU node already owned or missing";
	if (topaz_gpu_zap(fdt, gpu) < 0)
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
	if (fdt_getprop(fdt, gpu, "compatible", NULL)) {
		if (!topaz_gpu_legacy(fdt, gpu, fdt_get_phandle(fdt, cc), gcc,
				      fdt_get_phandle(fdt, gic)))
			return "KGSL resource layout";
	} else if (fdt_getprop(fdt, gpu, "reg", NULL) ||
		   fdt_first_subnode(fdt, gpu) != -FDT_ERR_NOTFOUND) {
		return "unidentified GPU resource layout";
	}
	mmu = topaz_gpu_symbol(fdt, "kgsl_smmu", "/soc/kgsl-smmu@0x59a0000");
	mmu_clks[4] = mmu_clks[6] = fdt_get_phandle(fdt, cc);
	if (mmu < 0)
		return "GPU SMMU node or symbol";
	/* Older downstream trees predate the additional Adreno compatible. */
	if (!topaz_ufs_names(fdt, mmu, "compatible", smmu_types, sizeof(smmu_types)) &&
	    !topaz_ufs_names(fdt, mmu, "compatible", smmu_types, sizeof("qcom,qsmmu-v500")))
		return "GPU SMMU compatible";
	if (!topaz_fdt_optional_count(fdt, mmu, "qcom,num-smr-override"))
		return "GPU SMMU stream count";
	if (!topaz_fdt_optional_count(fdt, mmu, "qcom,num-context-banks-override"))
		return "GPU SMMU context count";
	if (!topaz_fdt_u32(fdt, mmu, "#iommu-cells", 2))
		return "GPU SMMU cells";
	if (!topaz_fdt_u32(fdt, mmu, "#global-interrupts", 1))
		return "GPU SMMU global IRQ count";
	if (fdt_getprop(fdt, mmu, "interrupts-extended", NULL))
		return "GPU SMMU interrupts-extended";
	if (topaz_input_irq_parent(fdt, mmu) != fdt_get_phandle(fdt, gic))
		return "GPU SMMU interrupt parent";
	if (!topaz_input_cells(fdt, mmu, "reg", mmu_reg, 4))
		return "GPU SMMU registers";
	if (!topaz_input_cells(fdt, mmu, "interrupts", mmu_irq, 27))
		return "GPU SMMU interrupts";
	if (!topaz_input_cells(fdt, mmu, "clocks", mmu_clks, 8))
		return "GPU SMMU clocks";
	if (!topaz_gpu_legacy_iommu(fdt, fdt_get_phandle(fdt, mmu)))
		return "legacy KGSL contexts";
	return NULL;
}

static inline int topaz_gpu_link(void *dtbo, int node, const char *name,
				 unsigned int index, unsigned int phandle)
{
	int len;
	fdt32_t *value = fdt_getprop_w(dtbo, node, name, &len);

	if (!phandle || !value || len <= 0 || len % 4 || index >= (unsigned int)len / 4 ||
	    fdt32_to_cpu(value[index]))
		return 0;
	value[index] = cpu_to_fdt32(phandle);
	return 1;
}

static inline int topaz_gpu_overlay(void *dtbo, const void *fdt)
{
	unsigned int gcc = fdt_get_phandle(fdt, fdt_path_offset(fdt, "/soc/clock-controller@1400000"));
	unsigned int cc = fdt_get_phandle(fdt, fdt_path_offset(fdt, "/soc/clock-controller@5990000"));
	unsigned int mmu = fdt_get_phandle(fdt, fdt_path_offset(fdt, "/soc/kgsl-smmu@0x59a0000"));
	unsigned int bimc = topaz_ufs_provider(fdt, "qcom,bengal-bimc");
	int gpu = fdt_node_offset_by_compatible(dtbo, -1, "qcom,adreno-610.1");
	int clock = fdt_node_offset_by_compatible(dtbo, -1, "qcom,khaje-gpucc");
	int iommu = fdt_node_offset_by_compatible(dtbo, -1, "qcom,sm6225-smmu-500");
	int gmu = fdt_node_offset_by_compatible(dtbo, -1, "qcom,adreno-gmu-wrapper");
	int zap = fdt_subnode_offset(dtbo, gpu, "zap-shader");
	unsigned int i;

	if (gpu < 0 || clock < 0 || iommu < 0 || gmu < 0 || zap < 0 || !bimc ||
	    !topaz_gpu_link(dtbo, clock, "clocks", 0, fdt_get_phandle(fdt,
			fdt_path_offset(fdt, "/soc/clocks/xo_board"))) ||
	    !topaz_gpu_link(dtbo, clock, "clocks", 1, gcc) ||
	    !topaz_gpu_link(dtbo, clock, "clocks", 3, gcc) ||
	    !topaz_gpu_link(dtbo, iommu, "power-domains", 0, cc) ||
	    !topaz_gpu_link(dtbo, gmu, "power-domains", 0, cc) ||
	    !topaz_gpu_link(dtbo, gmu, "power-domains", 2, cc) ||
	    !topaz_gpu_link(dtbo, gpu, "iommus", 0, mmu) ||
	    !topaz_gpu_link(dtbo, gpu, "interconnects", 0, bimc) ||
	    !topaz_gpu_link(dtbo, gpu, "interconnects", 2, bimc) ||
	    !topaz_gpu_link(dtbo, gpu, "interrupt-parent", 0, fdt_get_phandle(fdt,
			fdt_path_offset(fdt, "/soc/interrupt-controller@f200000"))) ||
	    !topaz_gpu_link(dtbo, gpu, "nvmem-cells", 0, fdt_get_phandle(fdt,
			fdt_path_offset(fdt, "/soc/qfprom@1b40000/gpu_speed_bin@6006"))) ||
	    !topaz_gpu_link(dtbo, zap, "memory-region", 0, fdt_get_phandle(fdt,
			topaz_gpu_zap(fdt, fdt_path_offset(fdt, "/soc/qcom,kgsl-3d0@5900000")))))
		return 0;
	for (i = 0; i < 8; i += 2)
		if (!topaz_gpu_link(dtbo, iommu, "clocks", i, i < 4 ? gcc : cc))
			return 0;
	for (i = 0; i < 12; i += 2)
		if (!topaz_gpu_link(dtbo, gpu, "clocks", i, i == 4 || i == 6 ? gcc : cc))
			return 0;
	/* Retire the old context consumers before the new GPU claims stream 0/1. */
	if (fdt_path_offset(fdt, "/soc/qcom,kgsl-iommu@59a0000") == -FDT_ERR_NOTFOUND) {
		const char path[] = "/soc/qcom,kgsl-iommu@59a0000";
		int fragment = fdt_node_offset_by_prop_value(dtbo, -1, "target-path", path, sizeof(path));

		if (fragment < 0 || fdt_nop_node(dtbo, fragment))
			return 0;
	}
	return 1;
}

#endif
