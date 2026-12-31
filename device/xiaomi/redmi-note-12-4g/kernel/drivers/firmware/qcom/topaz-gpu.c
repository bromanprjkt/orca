// SPDX-License-Identifier: GPL-2.0-only
/* ABL retains ownership of the panel. Only adapt the verified GPU resources. */
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-gpu-fdt.h"
#include "topaz-fdt-log.h"

extern const u8 __dtbo_topaz_adreno_begin[], __dtbo_topaz_adreno_end[];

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
	of_node_put(rpm);
	of_node_put(gcc);
	if (reason) {
		pr_warn("ORCA Topaz GPU binding rejected (%s)\n", reason);
		topaz_fdt_log_node(fdt, "GPU", "qcom,kgsl-3d0");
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
