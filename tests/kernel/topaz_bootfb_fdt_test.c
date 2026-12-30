/* SPDX-License-Identifier: GPL-2.0-only */
/* Exercise the exact kernel handoff validator using upstream libfdt. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <libfdt.h>

#include "topaz-bootfb-fdt.h"

static unsigned char tree[4096] __attribute__((aligned(8)));

static int reservation(void)
{
	return fdt_path_offset(tree, "/reserved-memory/splash@5c000000");
}

static void reset_tree(void)
{
	fdt32_t msm[] = { cpu_to_fdt32(518), cpu_to_fdt32(0x10000) };
	fdt32_t board[] = { cpu_to_fdt32(0x30022), 0 };
	fdt32_t reg[] = { 0, cpu_to_fdt32(TOPAZ_FB_BASE), 0, cpu_to_fdt32(TOPAZ_FB_RESERVED) };
	int parent, node;

	assert(!fdt_create_empty_tree(tree, sizeof(tree)));
	assert(!fdt_setprop_string(tree, 0, "compatible", "qcom,khaje"));
	assert(!fdt_setprop(tree, 0, "qcom,msm-id", msm, sizeof(msm)));
	assert(!fdt_setprop(tree, 0, "qcom,board-id", board, sizeof(board)));
	parent = fdt_add_subnode(tree, 0, "reserved-memory");
	assert(parent >= 0);
	assert(!fdt_setprop_u32(tree, parent, "#address-cells", 2));
	assert(!fdt_setprop_u32(tree, parent, "#size-cells", 2));
	node = fdt_add_subnode(tree, parent, "splash@5c000000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "label", "cont_splash_region"));
	assert(!fdt_setprop(tree, node, "reg", reg, sizeof(reg)));
	assert(topaz_bootfb_fdt(tree));
}

int main(void)
{
	fdt32_t reg[] = { 0, cpu_to_fdt32(TOPAZ_FB_BASE), 0, cpu_to_fdt32(TOPAZ_FB_RESERVED) };
	fdt32_t ids[] = { cpu_to_fdt32(518), cpu_to_fdt32(0x10000),
			  cpu_to_fdt32(586), cpu_to_fdt32(0x10000) };
	int parent, node, index;

	assert(!topaz_bootfb_fdt(NULL));
	for (index = 0; index < 4; index++) {
		reset_tree();
		reg[index] ^= cpu_to_fdt32(1);
		assert(!fdt_setprop(tree, reservation(), "reg", reg, sizeof(reg)));
		assert(!topaz_bootfb_fdt(tree));
		reg[index] ^= cpu_to_fdt32(1);
	}
	reset_tree();
	assert(!fdt_setprop_string(tree, 0, "compatible", "qcom,bengal"));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	assert(!fdt_setprop_u32(tree, 0, "qcom,msm-id", 518));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	assert(!fdt_setprop(tree, 0, "qcom,msm-id", ids, sizeof(ids)));
	assert(topaz_bootfb_fdt(tree));
	reset_tree();
	ids[1] = cpu_to_fdt32(0x20000);
	assert(!fdt_setprop(tree, 0, "qcom,msm-id", ids, sizeof(ids)));
	assert(!topaz_bootfb_fdt(tree));
	ids[1] = cpu_to_fdt32(0x10000);
	reset_tree();
	ids[2] = cpu_to_fdt32(518);
	assert(!fdt_setprop(tree, 0, "qcom,msm-id", ids, sizeof(ids)));
	assert(!topaz_bootfb_fdt(tree));
	ids[2] = cpu_to_fdt32(586);
	reset_tree();
	assert(!fdt_setprop_string(tree, 0, "status", "disabled"));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	ids[0] = cpu_to_fdt32(586);
	assert(!fdt_setprop(tree, 0, "qcom,msm-id", ids, 8));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	ids[0] = cpu_to_fdt32(0x20022);
	ids[1] = 0;
	assert(!fdt_setprop(tree, 0, "qcom,board-id", ids, 8));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	assert(!fdt_delprop(tree, reservation(), "reg"));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	assert(!fdt_setprop_string(tree, reservation(), "status", "disabled"));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	parent = fdt_path_offset(tree, "/reserved-memory");
	assert(!fdt_setprop_string(tree, parent, "status", "disabled"));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	parent = fdt_path_offset(tree, "/reserved-memory");
	assert(!fdt_setprop_u32(tree, parent, "#size-cells", 1));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	assert(!fdt_setprop_string(tree, reservation(), "label", "arbitrary-memory"));
	assert(!topaz_bootfb_fdt(tree));
	reset_tree();
	parent = fdt_path_offset(tree, "/reserved-memory");
	node = fdt_add_subnode(tree, parent, "duplicate");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "label", "cont_splash_region"));
	assert(!fdt_setprop(tree, node, "reg", reg, sizeof(reg)));
	assert(!topaz_bootfb_fdt(tree));
	puts("Topaz framebuffer FDT validation passed");
	return 0;
}
