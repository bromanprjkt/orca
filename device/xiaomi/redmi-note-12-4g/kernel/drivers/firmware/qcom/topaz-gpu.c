// SPDX-License-Identifier: GPL-2.0-only
/* ABL retains ownership of the panel. Only adapt the verified GPU resources. */
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/memblock.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_reserved_mem.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-gpu-fdt.h"
#include "topaz-fdt-log.h"

extern const u8 __dtbo_topaz_adreno_begin[], __dtbo_topaz_adreno_end[];

static void __init topaz_gpu_log_smmu(const void *fdt)
{
	const fdt32_t *value;
	char line[160];
	int node, len, i, j, size;

	topaz_fdt_log_path(fdt, "GPU SMMU", "/soc/kgsl-smmu@0x59a0000");
	node = fdt_path_offset(fdt, "/soc/kgsl-smmu@0x59a0000");
	if (node < 0)
		return;
	fdt_getprop(fdt, node, "compatible", &len);
	pr_info("ORCA Topaz DT GPU SMMU types bytes %d qsmmu-v500 %d adreno-smmu %d\n",
		len, !fdt_node_check_compatible(fdt, node, "qcom,qsmmu-v500"),
		!fdt_node_check_compatible(fdt, node, "qcom,adreno-smmu"));
	value = fdt_getprop(fdt, node, "interrupts", &len);
	pr_info("ORCA Topaz DT GPU SMMU interrupt bytes %d\n", len);
	if (!value || len <= 0 || len % 4 || len > 128)
		return;
	/* The shared logger prints the first 16 cells. Keep the remainder bounded. */
	for (i = 16; i < len / 4; i += 8) {
		size = scnprintf(line, sizeof(line), "GPU SMMU interrupts %d/%d", i, len / 4);
		for (j = i; j < len / 4 && j < i + 8; j++)
			size += scnprintf(line + size, sizeof(line) - size, " %x",
					  fdt32_to_cpu(value[j]));
		pr_info("ORCA Topaz DT %s\n", line);
	}
}

static void __init topaz_gpu_log_zap(const void *fdt)
{
	const fdt32_t *value;
	int gpu, shader, node, len, no_map;

	gpu = fdt_path_offset(fdt, "/soc/qcom,kgsl-3d0@5900000");
	shader = fdt_subnode_offset(fdt, gpu, "zap-shader");
	value = fdt_getprop(fdt, shader, "memory-region", &len);
	if (!value || len != sizeof(*value)) {
		pr_info("ORCA Topaz DT ZAP reference unavailable (%d)\n", len);
		return;
	}
	node = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*value));
	value = fdt_getprop(fdt, node, "reg", &len);
	if (!value || len != 4 * sizeof(*value)) {
		pr_info("ORCA Topaz DT ZAP reg unavailable (%d)\n", len);
		return;
	}
	no_map = !!fdt_getprop(fdt, node, "no-map", NULL);
	pr_info("ORCA Topaz DT ZAP %.64s reg %x %x %x %x no-map %d reusable %d\n",
		fdt_get_name(fdt, node, NULL), fdt32_to_cpu(value[0]),
		fdt32_to_cpu(value[1]), fdt32_to_cpu(value[2]), fdt32_to_cpu(value[3]),
		no_map, !!fdt_getprop(fdt, node, "reusable", NULL));
}

static bool __init topaz_gpu_zap_reserved(const void *fdt)
{
	int gpu = fdt_path_offset(fdt, "/soc/qcom,kgsl-3d0@5900000");
	int zap = topaz_gpu_zap(fdt, gpu);
	const fdt32_t *reg;
	struct device_node *node;
	struct reserved_mem *memory;
	struct memblock_region *region;
	bool reserved = false;

	if (zap < 0)
		return false;
	node = of_find_node_by_phandle(fdt_get_phandle(fdt, zap));
	if (!node)
		return false;
	memory = of_reserved_mem_lookup(node);
	reg = fdt_getprop(fdt, zap, "reg", NULL);
	if (memory && memory->base == fdt32_to_cpu(reg[1]) && memory->size == 0x2000) {
		/* Static no-map reservations live in memblock.memory with NOMAP. */
		for_each_mem_region(region) {
			if (memblock_is_nomap(region) && memory->base >= region->base &&
			    memory->base + memory->size <= region->base + region->size) {
				reserved = true;
				break;
			}
		}
	}
	of_node_put(node);
	return reserved;
}

static int __init topaz_gpu_remove_supplies(struct of_changeset *changes)
{
	static const struct { const char *path, *property; } obsolete[] = {
		{ "/soc/clock-controller@5990000", "vdd_cx-supply" },
		{ "/soc/clock-controller@5990000", "vdd_mx-supply" },
		{ "/soc/kgsl-smmu@0x59a0000", "vdd-supply" },
		{ "/soc/qcom,kgsl-3d0@5900000", "vddcx-supply" },
		{ "/soc/qcom,kgsl-3d0@5900000", "vdd-supply" },
		{ "/soc/qcom,kgsl-3d0@5900000", "regulator-names" },
	};
	unsigned int i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(obsolete); i++) {
		struct device_node *node = of_find_node_by_path(obsolete[i].path);
		struct property *property = of_find_property(node, obsolete[i].property, NULL);

		ret = property ? of_changeset_remove_property(changes, node, property) : 0;
		of_node_put(node);
		if (ret)
			return ret;
	}
	return 0;
}

static int __init topaz_gpu_init(void)
{
	struct topaz_input_fdt board = {};
	const void *fdt = initial_boot_params;
	struct device_node *gcc, *rpm;
	struct of_changeset changes;
	const char *reason;
	void *overlay;
	size_t size = __dtbo_topaz_adreno_end - __dtbo_topaz_adreno_begin;
	bool supplies_applied = false;
	int id = 0, ret;

	if (!topaz_input_fdt_check(fdt, &board))
		return 0;
	/* The reduced FIFO-only GCC has no GPU clock parents. */
	gcc = of_find_node_by_phandle(board.gcc);
	rpm = of_find_node_by_path("/soc/rpm-glink/rpm-requests");
	if (!of_property_read_bool(gcc, "xiaomi,topaz-ufs-clocks"))
		reason = "full GCC unavailable";
	else if (!of_device_is_compatible(rpm, "qcom,rpm-sm6225"))
		reason = "RPM transport unavailable";
	else
		reason = topaz_gpu_check(fdt, &board);
	if (!reason && !topaz_gpu_zap_reserved(fdt))
		reason = "ZAP memory is not reserved by Linux";
	of_node_put(rpm);
	of_node_put(gcc);
	if (reason) {
		pr_warn("ORCA Topaz GPU binding rejected (%s)\n", reason);
		topaz_fdt_log_node(fdt, "GPU", "qcom,kgsl-3d0");
		topaz_gpu_log_smmu(fdt);
		topaz_gpu_log_zap(fdt);
		return 0;
	}
	overlay = kmemdup(__dtbo_topaz_adreno_begin, size, GFP_KERNEL);
	if (!overlay)
		return -ENOMEM;
	if (!topaz_gpu_overlay(overlay, fdt)) {
		kfree(overlay);
		pr_err("ORCA Topaz GPU overlay references rejected\n");
		return -EINVAL;
	}
	/* Upstream domains replace the downstream regulator-level providers. */
	of_changeset_init(&changes);
	ret = topaz_gpu_remove_supplies(&changes);
	if (!ret) {
		ret = of_changeset_apply(&changes);
		supplies_applied = !ret;
	}
	if (!ret)
		ret = of_overlay_fdt_apply(overlay, size, &id, NULL);
	kfree(overlay);
	if (ret) {
		if (id)
			of_overlay_remove(&id);
		if (supplies_applied)
			of_changeset_revert(&changes);
		pr_err("ORCA Topaz GPU overlay failed (%d)\n", ret);
	} else {
		pr_info("ORCA Topaz GPU DT ready, Adreno 610.1, OPP 320 MHz\n");
	}
	of_changeset_destroy(&changes);
	return ret;
}
/* After the input and storage changeset, before platform device discovery. */
postcore_initcall_sync(topaz_gpu_init);
