// SPDX-License-Identifier: GPL-2.0-only
/* Bind the storage suppliers independently of the GPU and its firmware. */
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-storage-fdt.h"

extern const u8 __dtbo_topaz_ufs_begin[], __dtbo_topaz_ufs_end[];

static int __init topaz_storage_init(void)
{
	const unsigned int size = __dtbo_topaz_ufs_end - __dtbo_topaz_ufs_begin;
	struct topaz_input_fdt board = {};
	struct device_node *gcc;
	void *overlay;
	int id = 0, ret = -EINVAL;
	bool ready;

	if (!topaz_input_fdt_check(initial_boot_params, &board))
		return 0;
	gcc = of_find_node_by_phandle(board.gcc);
	ready = of_property_read_bool(gcc, "xiaomi,topaz-ufs-clocks");
	of_node_put(gcc);
	if (!ready)
		return 0;
	overlay = kmemdup(__dtbo_topaz_ufs_begin, size, GFP_KERNEL);
	if (!overlay)
		return -ENOMEM;
	if (topaz_storage_overlay(overlay, size, board.xo))
		ret = of_overlay_fdt_apply(overlay, size, &id, NULL);
	kfree(overlay);
	if (ret) {
		if (id)
			of_overlay_remove(&id);
		pr_err("ORCA Topaz UFS supplier overlay failed (%d)\n", ret);
	} else {
		pr_info("ORCA Topaz UFS DT prepared, pending RPM, SMMU, NoC and PM6125 probes\n");
	}
	return ret;
}
/* After the GCC changeset and before the optional Adreno overlay. */
postcore_initcall(topaz_storage_init);
