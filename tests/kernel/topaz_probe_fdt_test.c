// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <libfdt.h>

#include "topaz-bootfb-fdt.h"
#include "framebuffer.h"

static _Alignas(8) unsigned char tree[4096];

static int setup(void)
{
	fdt32_t reg[] = {0, cpu_to_fdt32(TOPAZ_FB_BASE), 0, cpu_to_fdt32(TOPAZ_FB_RESERVED)};
	fdt32_t board[] = {cpu_to_fdt32(0x30022), 0};
	fdt32_t msm[] = {cpu_to_fdt32(518), cpu_to_fdt32(0x10000)};
	int parent, node;

	assert(!fdt_create_empty_tree(tree, sizeof(tree)));
	assert(!fdt_setprop_string(tree, 0, "compatible", "qcom,khaje"));
	assert(!fdt_setprop(tree, 0, "qcom,board-id", board, sizeof(board)));
	assert(!fdt_setprop(tree, 0, "qcom,msm-id", msm, sizeof(msm)));
	parent = fdt_add_subnode(tree, 0, "reserved-memory");
	assert(parent >= 0);
	assert(!fdt_setprop_u32(tree, parent, "#address-cells", 2));
	assert(!fdt_setprop_u32(tree, parent, "#size-cells", 2));
	node = fdt_add_subnode(tree, parent, "splash");
	assert(node >= 0);
	assert(!fdt_setprop(tree, node, "reg", reg, sizeof(reg)));
	assert(!fdt_setprop_string(tree, node, "label", "cont_splash_region"));
	assert(probe_framebuffer(tree) && topaz_bootfb_fdt(tree));
	return fdt_path_offset(tree, "/reserved-memory/splash");
}

int main(void)
{
	fdt32_t reg[] = {0, cpu_to_fdt32(TOPAZ_FB_BASE), 0, cpu_to_fdt32(TOPAZ_FB_RESERVED)};
	int node, parent;

	assert(!probe_framebuffer(NULL));
	node = setup();
	assert(!fdt_delprop(tree, node, "label"));
	assert(probe_framebuffer(tree) && !topaz_bootfb_fdt(tree));
	setup();
	assert(!fdt_delprop(tree, 0, "qcom,board-id"));
	assert(probe_framebuffer(tree) && !topaz_bootfb_fdt(tree));
	node = setup();
	assert(!fdt_setprop_string(tree, node, "status", "disabled"));
	assert(!probe_framebuffer(tree));
	node = setup();
	reg[1] = cpu_to_fdt32(TOPAZ_FB_BASE + 4096);
	assert(!fdt_setprop(tree, node, "reg", reg, sizeof(reg)));
	assert(!probe_framebuffer(tree));
	reg[1] = cpu_to_fdt32(TOPAZ_FB_BASE);
	setup();
	assert(!fdt_setprop_string(tree, 0, "compatible", "qcom,other"));
	assert(!probe_framebuffer(tree));
	setup();
	parent = fdt_path_offset(tree, "/reserved-memory");
	assert(!fdt_setprop_u32(tree, parent, "#size-cells", 1));
	assert(!probe_framebuffer(tree));
	setup();
	parent = fdt_path_offset(tree, "/reserved-memory");
	node = fdt_add_subnode(tree, parent, "duplicate");
	assert(node >= 0);
	assert(!fdt_setprop(tree, node, "reg", reg, sizeof(reg)));
	assert(!probe_framebuffer(tree));
	setup();
	fdt_set_magic(tree, 0);
	assert(!probe_framebuffer(tree));
	puts("Probe framebuffer reservation tests passed");
	return 0;
}
