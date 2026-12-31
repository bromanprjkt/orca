/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libfdt.h>
#include "topaz-gpu-fdt.h"

static unsigned char tree[65536] __attribute__((aligned(8)));
static unsigned char original[65536] __attribute__((aligned(8)));
static unsigned char overlay[65536] __attribute__((aligned(8)));
static struct topaz_input_fdt board;

static int node(const char *name)
{
	int n = fdt_path_offset(tree, name);

	assert(n >= 0);
	return n;
}

static void load(const char *name, unsigned char *data)
{
	FILE *file = fopen(name, "rb");
	size_t n;

	assert(file);
	n = fread(data, 1, sizeof(tree), file);
	assert(!ferror(file) && feof(file));
	assert(!fclose(file));
	assert(n > 40 && !fdt_check_header(data) && n == fdt_totalsize(data));
}

static void prepare(void)
{
	const char *reason;

	memcpy(tree, original, sizeof(tree));
	assert(!fdt_open_into(tree, tree, sizeof(tree)));
	board.node[TOPAZ_GCC] = node("/soc/clock-controller@1400000");
	board.node[TOPAZ_XO] = node("/soc/clocks/xo_board");
	board.gcc = fdt_get_phandle(tree, board.node[TOPAZ_GCC]);
	reason = topaz_gpu_check(tree, &board);
	if (reason)
		fprintf(stderr, "GPU fixture rejected: %s\n", reason);
	assert(board.gcc && !reason);
}

static void check_zap(const char *dtbo)
{
	const char *path = "/reserved-memory/gpu_region@55615000";
	fdt32_t *value;
	int zap, len;
	unsigned int i;

	prepare();
	zap = node(path);
	value = fdt_getprop_w(tree, zap, "reg", &len);
	assert(value && len == 16);
	for (i = 0; i < 4; i++) {
		value[i] ^= cpu_to_fdt32(1);
		assert(topaz_gpu_check(tree, &board));
		value[i] ^= cpu_to_fdt32(1);
	}
	value[1] = cpu_to_fdt32(TOPAZ_FB_BASE);
	assert(topaz_gpu_check(tree, &board));
	value[1] = cpu_to_fdt32(0xfffff000);
	assert(topaz_gpu_check(tree, &board));
	value[1] = cpu_to_fdt32(0x55617000);
	assert(!topaz_gpu_check(tree, &board));
	/* Reserved-memory node names and symbols are not an address contract. */
	assert(!fdt_set_name(tree, zap, "gpu_region@55617000"));
	assert(topaz_gpu_check(tree, &board));
	assert(!fdt_setprop_string(tree, node("/__symbols__"), "pil_gpu_mem",
			"/reserved-memory/gpu_region@55617000"));
	assert(!topaz_gpu_check(tree, &board));
	assert(!fdt_nop_node(tree, node("/__symbols__")));
	assert(!topaz_gpu_check(tree, &board));
	zap = node("/reserved-memory/gpu_region@55617000");
	assert(!fdt_setprop(tree, zap, "reusable", NULL, 0));
	assert(topaz_gpu_check(tree, &board));
	assert(!fdt_delprop(tree, zap, "reusable"));
	assert(!fdt_delprop(tree, zap, "no-map"));
	assert(topaz_gpu_check(tree, &board));
	prepare();
	zap = node("/soc/qcom,kgsl-3d0@5900000/zap-shader");
	assert(!fdt_setprop_u32(tree, zap, "memory-region", 0));
	assert(topaz_gpu_check(tree, &board));
	prepare();
	assert(!fdt_delprop(tree, node("/soc/qcom,kgsl-3d0@5900000"), "compatible"));
	assert(!fdt_delprop(tree, node("/soc/qcom,kgsl-3d0@5900000"), "reg"));
	assert(!fdt_nop_node(tree, node("/soc/qcom,kgsl-3d0@5900000/zap-shader")));
	assert(!topaz_gpu_check(tree, &board));
	prepare();
	zap = node(path);
	value = fdt_getprop_w(tree, zap, "reg", &len);
	value[1] = cpu_to_fdt32(0x55617000);
	assert(!fdt_set_name(tree, zap, "gpu_region@55617000"));
	assert(!fdt_nop_node(tree, node("/__symbols__")));
	load(dtbo, overlay);
	assert(topaz_gpu_overlay(overlay, tree));
	assert(!fdt_overlay_apply(tree, overlay));
	zap = node("/reserved-memory/gpu_region@55617000");
	assert(topaz_fdt_u32(tree, node("/soc/qcom,kgsl-3d0@5900000/zap-shader"),
			     "memory-region", fdt_get_phandle(tree, zap)));
}

int main(int argc, char **argv)
{
	const char *gpu_path = "/soc/qcom,kgsl-3d0@5900000";
	const char *targets[] = { gpu_path, gpu_path, gpu_path,
		"/soc/clock-controller@5990000", "/soc/kgsl-smmu@0x59a0000",
		"/soc/qcom,kgsl-iommu@59a0000", "/soc/qcom,kgsl-iommu@59a0000/gfx3d_user",
		"/soc/qcom,kgsl-iommu@59a0000/gfx3d_secure" };
	const char *properties[] = { "reg", "interrupts", "qcom,chipid", "clocks", "clocks",
		"reg", "iommus", "iommus" };
	unsigned int i, j, cc, mmu;
	int gpu, len;
	fdt32_t *value;

	assert(argc == 3);
	load(argv[1], original);
	check_zap(argv[2]);
	prepare();
	value = fdt_getprop_w(tree, node(gpu_path), "clocks", &len);
	assert(value && len == 24 * sizeof(*value));
	assert(fdt32_to_cpu(value[5]) == 3);
	value[5] = cpu_to_fdt32(75);
	assert(topaz_gpu_check(tree, &board));
	value[5] = cpu_to_fdt32(3);
	assert(!topaz_gpu_check(tree, &board));
	for (i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
		int n = node(targets[i]);

		value = fdt_getprop_w(tree, n, properties[i], &len);
		assert(value && len > 0);
		for (j = 0; j < (unsigned int)len / 4; j++) {
			value[j] ^= cpu_to_fdt32(1);
			assert(topaz_gpu_check(tree, &board));
			value[j] ^= cpu_to_fdt32(1);
		}
	}
	assert(!fdt_setprop_string(tree, node("/__symbols__"), "msm_gpu", "/soc/other"));
	assert(topaz_gpu_check(tree, &board));
	prepare();
	assert(!fdt_nop_node(tree, node("/__symbols__")));
	assert(!topaz_gpu_check(tree, &board));
	cc = fdt_get_phandle(tree, node("/soc/clock-controller@5990000"));
	mmu = fdt_get_phandle(tree, node("/soc/kgsl-smmu@0x59a0000"));
	load(argv[2], overlay);
	assert(fdt_path_offset(overlay, "/__fixups__") == -FDT_ERR_NOTFOUND);
	assert(topaz_gpu_overlay(overlay, tree));
	assert(!topaz_gpu_overlay(overlay, tree));
	assert(!fdt_overlay_apply(tree, overlay));
	gpu = node(gpu_path);
	assert(!fdt_node_check_compatible(tree, gpu, "qcom,adreno-610.1"));
	assert(topaz_input_cells(tree, gpu, "iommus", (unsigned int[]){ mmu, 0, 1 }, 3));
	assert(topaz_input_cells(tree, gpu, "interconnects", (unsigned int[]){ 100, 4, 100, 512 }, 4));
	assert(cc == fdt_get_phandle(tree, node("/soc/clock-controller@5990000")));
	assert(!topaz_input_available(tree, node("/soc/qcom,kgsl-iommu@59a0000")));
	assert(!topaz_input_available(tree, node("/soc/qcom,kgsl-iommu@59a0000/gfx3d_user")));
	assert(!topaz_input_available(tree, node("/soc/qcom,kgsl-iommu@59a0000/gfx3d_secure")));
	prepare();
	assert(!fdt_nop_node(tree, node("/soc/qcom,kgsl-iommu@59a0000")));
	assert(!topaz_gpu_check(tree, &board));
	load(argv[2], overlay);
	assert(topaz_gpu_overlay(overlay, tree));
	assert(!fdt_overlay_apply(tree, overlay));
	puts("Topaz GPU vendor layout and symbol-free overlay tests passed");
	return 0;
}
