// SPDX-License-Identifier: GPL-2.0-only
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/memblock.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_reserved_mem.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-audio-fdt.h"

extern const u8 __dtbo_topaz_audio_begin[], __dtbo_topaz_audio_end[];

static const char *__init topaz_audio_pas_live(const void *fdt, struct topaz_audio_fdt *board)
{
	static const struct { const char *path, *compatible, *cells; } providers[] = {
		{ "/soc/rpm-glink/rpm-requests/clock-controller", "qcom,rpmcc-sm6225", "#clock-cells" },
		{ "/soc/rpm-glink/rpm-requests/power-controller", "qcom,sm6225-rpmpd", "#power-domain-cells" },
	};
	struct device_node *node;
	struct reserved_mem *memory;
	struct memblock_region *region;
	unsigned int handles[2], i;
	const fdt32_t *reg;
	phys_addr_t base, size;
	u32 count;
	bool reserved = false;
	int offset;

	for (i = 0; i < ARRAY_SIZE(providers); i++) {
		node = of_find_node_by_path(providers[i].path);
		if (!node || !node->phandle || !of_device_is_available(node) ||
		    !of_device_is_compatible(node, providers[i].compatible) ||
		    of_property_read_u32(node, providers[i].cells, &count) || count != 1) {
			of_node_put(node);
			return "ADSP RPM suppliers";
		}
		handles[i] = node->phandle;
		of_node_put(node);
	}
	node = of_find_node_by_phandle(board->pas_memory);
	if (!node)
		return "ADSP Linux reservation";
	memory = of_reserved_mem_lookup(node);
	offset = fdt_node_offset_by_phandle(fdt, board->pas_memory);
	reg = fdt_getprop(fdt, offset, "reg", NULL);
	base = reg ? (u64)fdt32_to_cpu(reg[0]) << 32 | fdt32_to_cpu(reg[1]) : 0;
	size = reg ? (u64)fdt32_to_cpu(reg[2]) << 32 | fdt32_to_cpu(reg[3]) : 0;
	if (memory && reg && base && size && !((base | size) & 4095) &&
	    base <= (phys_addr_t)-1 - size && memory->base == base && memory->size == size) {
		for_each_mem_region(region) {
			if (memblock_is_nomap(region) && memory->base >= region->base &&
			    memory->base + memory->size <= region->base + region->size) {
				reserved = true;
				break;
			}
		}
	}
	of_node_put(node);
	if (!reserved)
		return "ADSP Linux reservation";
	board->rpmcc = handles[0];
	board->rpmpd = handles[1];
	return NULL;
}

static int __init topaz_audio_remove_legacy(struct of_changeset *changes, bool pas)
{
	static const char * const properties[] = { "cx-supply", "mx-supply", "reg-names",
					"qcom,vdd_lpi_cx-uV-uA", "mx-uV-uA" };
	struct device_node *gpr, *child;
	struct property *property;
	unsigned int i;
	int ret = -EINVAL;

	gpr = of_find_node_by_path(TOPAZ_AUDIO_GPR_PATH);
	if (!gpr)
		return -ENODEV;
	property = of_find_property(gpr, "reg", NULL);
	if (!property)
		goto out;
	ret = of_changeset_remove_property(changes, gpr, property);
	if (ret)
		goto out;
	for (i = 0; i < 3; i++) {
		child = of_get_child_by_name(gpr, topaz_audio_legacy_child(i));
		if (!child) {
			ret = -ENODEV;
			goto out;
		}
		ret = of_changeset_detach_node(changes, child);
		of_node_put(child);
		if (ret)
			break;
	}
	if (!ret && pas) {
		struct device_node *owner = of_find_node_by_path(TOPAZ_AUDIO_PAS_PATH);

		for (i = 0; i < ARRAY_SIZE(properties); i++) {
			property = of_find_property(owner, properties[i], NULL);
			ret = property ? of_changeset_remove_property(changes, owner, property) : -EINVAL;
			if (ret)
				break;
		}
		of_node_put(owner);
	}
out:
	of_node_put(gpr);
	return ret;
}

static int __init topaz_audio_init(void)
{
	const void *fdt = initial_boot_params;
	struct topaz_audio_fdt board = {}, pas = {};
	struct of_changeset changes;
	const char *reason;
	void *overlay;
	size_t size = __dtbo_topaz_audio_end - __dtbo_topaz_audio_begin;
	bool applied = false;
	int id = 0, ret;

	if (!topaz_bootfb_fdt(fdt))
		return 0;
	reason = topaz_audio_check(fdt, &board);
	if (reason) {
		pr_info("ORCA Topaz audio GPR binding rejected (%s)\n", reason);
		return 0;
	}
	reason = IS_ENABLED(CONFIG_QCOM_Q6V5_PAS) ? topaz_audio_pas_check(fdt, &pas) :
		 "ADSP PAS driver disabled";
	if (!reason)
		reason = topaz_audio_pas_live(fdt, &pas);
	if (reason) {
		pr_info("ORCA Topaz audio ADSP binding rejected (%s)\n", reason);
	} else {
		pas.iommu = board.iommu;
		board = pas;
	}
	overlay = kmemdup(__dtbo_topaz_audio_begin, size, GFP_KERNEL);
	if (!overlay)
		return -ENOMEM;
	if (!topaz_audio_overlay(overlay, &board)) {
		kfree(overlay);
		pr_err("ORCA Topaz audio GPR overlay references rejected\n");
		return -EINVAL;
	}
	of_changeset_init(&changes);
	ret = topaz_audio_remove_legacy(&changes, board.pas_memory != 0);
	if (!ret) {
		ret = of_changeset_apply(&changes);
		applied = !ret;
	}
	if (!ret)
		ret = of_overlay_fdt_apply(overlay, size, &id, NULL);
	kfree(overlay);
	if (ret) {
		if (id)
			of_overlay_remove(&id);
		if (applied)
			of_changeset_revert(&changes);
		pr_err("ORCA Topaz audio GPR overlay failed (%d)\n", ret);
	} else {
		pr_info("ORCA Topaz audio GPR DT prepared, ADSP %u manual boot, DMA disabled\n",
			!!board.pas_memory);
	}
	of_changeset_destroy(&changes);
	return ret;
}
postcore_initcall_sync(topaz_audio_init);
