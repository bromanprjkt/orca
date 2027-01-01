/* SPDX-License-Identifier: GPL-2.0-only */
/* Apply the real overlay and check ownership of the firmware display. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <libfdt.h>

#include "topaz-storage-fdt.h"

static unsigned char tree[32768] __attribute__((aligned(8)));
static unsigned char overlay[16384] __attribute__((aligned(8)));

static int node(const char *path)
{
	int n = fdt_path_offset(tree, path);

	assert(n >= 0);
	return n;
}

static void dma(const char *path, unsigned int id, unsigned int mask)
{
	fdt32_t cells[] = { cpu_to_fdt32(24), cpu_to_fdt32(id), cpu_to_fdt32(mask) };

	assert(!fdt_setprop(tree, node(path), "iommus", cells, sizeof(cells)));
}

int main(int argc, char **argv)
{
	static const char * const names[] = {
		"mailbox@0f111000", "rpm-glink", "ufshc@4804000",
		"ufsphy_mem@4807000", "apps-smmu@0xc600000",
		"interconnect@1880000", "interconnect@1900000",
		"interconnect@4480000", "interconnect@1",
		"qcom,smmu_sde_unsec_cb", "usb@4e00000",
	};
	const char *sde = "/soc/qcom,smmu_sde_unsec_cb";
	const char *host = "/soc/ufshc@4804000";
	const char *usb = "/soc/usb@4e00000";
	FILE *file;
	size_t size;
	unsigned int i;
	int soc, mmu;

	assert(argc == 2);
	file = fopen(argv[1], "rb");
	assert(file);
	size = fread(overlay, 1, sizeof(overlay), file);
	assert(!ferror(file) && feof(file));
	fclose(file);
	assert(size > sizeof(struct fdt_header) && !fdt_check_header(overlay));
	assert(size == fdt_totalsize(overlay));
	assert(!fdt_create_empty_tree(tree, sizeof(tree)));
	soc = fdt_add_subnode(tree, 0, "soc");
	assert(soc >= 0);
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		assert(fdt_add_subnode(tree, node("/soc"), names[i]) >= 0);
	mmu = node("/soc/apps-smmu@0xc600000");
	assert(!fdt_setprop_u32(tree, mmu, "phandle", 24));
	assert(!fdt_setprop_u32(tree, mmu, "#iommu-cells", 2));
	assert(!fdt_setprop_string(tree, node(sde), "compatible", "qcom,smmu_sde_unsec"));
	dma(sde, 0x420, 2);
	dma(host, 0x100, 0);
	dma(usb, 0x120, 0);
	assert(topaz_input_available(tree, node(sde)));
	assert(topaz_storage_overlay(overlay, size, 3, 50, 22));
	assert(!fdt_overlay_apply(tree, overlay));
	assert(fdt_get_phandle(tree, node("/soc/rpm-glink/rpm-requests/clock-controller")));
	assert(fdt_get_phandle(tree, node("/soc/rpm-glink/rpm-requests/regulators/l9")));
	assert(!topaz_input_available(tree, node(sde)));
	assert(topaz_input_cells(tree, node(sde), "iommus",
				 (unsigned int[]){ 24, 0x420, 2 }, 3));
	assert(topaz_input_available(tree, node(host)));
	assert(topaz_input_available(tree, node(usb)));
	assert(topaz_input_cells(tree, node(host), "iommus",
				 (unsigned int[]){ 24, 0x100, 0 }, 3));
	assert(topaz_input_cells(tree, node(usb), "iommus",
				 (unsigned int[]){ 24, 0x120, 0 }, 3));
	mmu = node("/soc/apps-smmu@0xc600000");
	assert(topaz_input_available(tree, mmu));
	assert(topaz_fdt_u32(tree, mmu, "#iommu-cells", 2));
	assert(!fdt_node_check_compatible(tree, mmu, "qcom,sm6225-smmu-500"));
	puts("Topaz storage overlay preserves display ownership and UFS/USB IOMMUs");
	return 0;
}
