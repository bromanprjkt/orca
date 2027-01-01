// SPDX-License-Identifier: GPL-2.0-only
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-audio-fdt.h"

extern const u8 __dtbo_topaz_audio_begin[], __dtbo_topaz_audio_end[];

static int __init topaz_audio_remove_legacy(struct of_changeset *changes)
{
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
out:
	of_node_put(gpr);
	return ret;
}

static int __init topaz_audio_init(void)
{
	const void *fdt = initial_boot_params;
	struct topaz_audio_fdt board = {};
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
	overlay = kmemdup(__dtbo_topaz_audio_begin, size, GFP_KERNEL);
	if (!overlay)
		return -ENOMEM;
	if (!topaz_audio_overlay(overlay, &board)) {
		kfree(overlay);
		pr_err("ORCA Topaz audio GPR overlay references rejected\n");
		return -EINVAL;
	}
	of_changeset_init(&changes);
	ret = topaz_audio_remove_legacy(&changes);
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
		pr_info("ORCA Topaz audio GPR DT prepared, PAS and codec paths unchanged\n");
	}
	of_changeset_destroy(&changes);
	return ret;
}
postcore_initcall_sync(topaz_audio_init);
