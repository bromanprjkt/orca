// SPDX-License-Identifier: GPL-2.0-only
/* Bind the storage suppliers independently of the GPU and its firmware. */
#include <linux/blkdev.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/interconnect.h>
#include <linux/kernel.h>
#include <linux/kmsg_dump.h>
#include <linux/libfdt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/workqueue.h>

#include "topaz-storage-fdt.h"
#include "topaz-storage-log.h"

extern const u8 __dtbo_topaz_ufs_begin[], __dtbo_topaz_ufs_end[];

/* simpledrm has no knowledge of the firmware MDP's memory traffic. Keep
 * the validated real-time route active even when UFS becomes idle.
 */
static int topaz_scanout_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct icc_path *path;
	int ret;

	path = devm_of_icc_get_by_index(dev, 0);
	if (IS_ERR_OR_NULL(path))
		return dev_err_probe(dev, path ? PTR_ERR(path) : -ENODEV,
				     "missing MDP to DDR path\n");
	/* RGBA8888 at 60 Hz plus the board's SDE instantaneous vote. */
	ret = icc_set_bw(path, Bps_to_icc(TOPAZ_FB_STRIDE * TOPAZ_FB_HEIGHT * 60),
			 2400000);
	if (ret)
		return dev_err_probe(dev, ret, "could not reserve scanout bandwidth\n");
	pr_info("ORCA Topaz ABL scanout bandwidth active\n");
	return 0;
}

static const struct of_device_id topaz_scanout_match[] = {
	{ .compatible = "xiaomi,topaz-abl-scanout" },
	{}
};

static struct platform_driver topaz_scanout_driver = {
	.probe = topaz_scanout_probe,
	.driver = {
		.name = "topaz-abl-scanout",
		.of_match_table = topaz_scanout_match,
	},
};
builtin_platform_driver(topaz_scanout_driver);

/* The delayed root diagnostic can outlive the init sections. */
static char topaz_storage_failure[48] __ro_after_init;
static char topaz_smmu_counts[48] __ro_after_init;

static void __init topaz_storage_read_counts(const void *fdt)
{
	static const char * const properties[] = {
		"qcom,num-smr-override", "qcom,num-context-banks-override",
	};
	char counts[2][12];
	const fdt32_t *value;
	int mmu = fdt_path_offset(fdt, "/soc/apps-smmu@0xc600000");
	int i, len;

	for (i = 0; i < ARRAY_SIZE(properties); i++) {
		value = fdt_getprop(fdt, mmu, properties[i], &len);
		if (!value && len == -FDT_ERR_NOTFOUND)
			strscpy(counts[i], "absent", sizeof(counts[i]));
		else if (!value || len != sizeof(*value))
			strscpy(counts[i], "invalid", sizeof(counts[i]));
		else
			scnprintf(counts[i], sizeof(counts[i]), "%u", fdt32_to_cpu(*value));
	}
	scnprintf(topaz_smmu_counts, sizeof(topaz_smmu_counts),
		  "groups %s banks %s", counts[0], counts[1]);
	pr_notice("ORCA SMMU DT | %s\n", topaz_smmu_counts);
}

static int __init topaz_storage_fail(const char *reason, int ret)
{
	scnprintf(topaz_storage_failure, sizeof(topaz_storage_failure), "%s (%d)", reason, ret);
	pr_err("ORCA UFS DT | %s\n", topaz_storage_failure);
	return ret;
}

static int __init topaz_storage_init(void)
{
	const unsigned int size = __dtbo_topaz_ufs_end - __dtbo_topaz_ufs_begin;
	struct topaz_input_fdt board = {};
	struct device_node *gcc;
	void *overlay;
	int id = 0, ret;
	bool ready;

	if (!topaz_bootfb_fdt(initial_boot_params))
		return 0;
	topaz_storage_read_counts(initial_boot_params);
	/* One visible checkpoint before the first MMU-500 or UFS probe. */
	pr_notice("ORCA Topaz | before SMMU and UFS | root on userdata\n");
	msleep(1500);
	if (!topaz_input_fdt_check(initial_boot_params, &board))
		return topaz_storage_fail("input and clock tree", -ENODEV);
	gcc = of_find_node_by_phandle(board.gcc);
	ready = of_property_read_bool(gcc, "xiaomi,topaz-ufs-clocks");
	of_node_put(gcc);
	if (!ready)
		return topaz_storage_fail(topaz_ufs_rejection ?: "GCC UFS clocks", -ENODEV);
	overlay = kmemdup(__dtbo_topaz_ufs_begin, size, GFP_KERNEL);
	if (!overlay)
		return topaz_storage_fail("overlay allocation", -ENOMEM);
	if (!topaz_storage_overlay(overlay, size, board.xo,
				   topaz_ufs_provider(initial_boot_params, "qcom,bengal-mmrt_virt"),
				   topaz_ufs_provider(initial_boot_params, "qcom,bengal-bimc"))) {
		kfree(overlay);
		return topaz_storage_fail("overlay fixups", -EINVAL);
	}
	if (topaz_enable_panel_vddio(overlay, initial_boot_params))
		pr_notice("ORCA Topaz DSI | L9 VDDIO 1800 mV requested\n");
	else
		pr_warn("ORCA Topaz DSI | VDDIO unverified, preserving firmware settings\n");
	ret = of_overlay_fdt_apply(overlay, size, &id, NULL);
	kfree(overlay);
	if (ret) {
		if (id)
			of_overlay_remove(&id);
		return topaz_storage_fail("overlay apply", ret);
	}
	pr_info("ORCA UFS DT | overlay applied\n");
	return 0;
}
/* After the GCC changeset and before the optional Adreno overlay. */
postcore_initcall(topaz_storage_init);

/* A stalled probe must not block the boot diagnostics behind its device lock. */
static const char *topaz_probe_state(const char *path)
{
	struct device_node *np = of_find_node_by_path(path);
	struct platform_device *pdev = np ? of_find_device_by_node(np) : NULL;
	const char *state = "busy";

	of_node_put(np);
	if (!pdev)
		return "missing";
	if (device_trylock(&pdev->dev)) {
		state = device_is_bound(&pdev->dev) ? "bound" : "unbound";
		device_unlock(&pdev->dev);
	}
	put_device(&pdev->dev);
	return state;
}

static void topaz_log_probes(void)
{
	pr_notice("ORCA Topaz pre-init | RPM %s | SMMU %s\n",
		  topaz_probe_state("/soc/rpm-glink"),
		  topaz_probe_state("/soc/apps-smmu@0xc600000"));
	pr_notice("ORCA APCS %s | display BW %s\n",
		  topaz_probe_state("/soc/mailbox@0f111000"),
		  topaz_probe_state("/soc/boot-display-bandwidth"));
	pr_notice("ORCA BIMC %s | PHY %s | host %s\n",
		  topaz_probe_state("/soc/interconnect@4480000"),
		  topaz_probe_state("/soc/ufsphy_mem@4807000"),
		  topaz_probe_state("/soc/ufshc@4804000"));
	if (topaz_storage_failure[0])
		pr_err("ORCA UFS DT | %s\n", topaz_storage_failure);
	else
		pr_notice("ORCA UFS DT | overlay applied\n");
	pr_notice("ORCA SMMU DT | %s\n", topaz_smmu_counts);
}

/* Keep the earliest supplier failures when unrelated drivers fill the
 * ring buffer. This worker stops once the kernel starts userspace.
 */
static void topaz_log_storage_errors(void)
{
	static char saved[6][160];
	static unsigned int count;
	static u64 sequence;
	struct kmsg_dump_iter iter;
	char line[256];
	char *message;
	size_t len;
	unsigned int i, offset, records = 0;

	kmsg_dump_rewind(&iter);
	if (iter.cur_seq < sequence)
		iter.cur_seq = sequence;
	while (records++ < 4096 && count < ARRAY_SIZE(saved) &&
	       iter.cur_seq < iter.next_seq &&
	       kmsg_dump_get_line(&iter, false, line, sizeof(line) - 1, &len)) {
		line[min(len, sizeof(line) - 1)] = 0;
		if (!topaz_storage_log_match(line))
			continue;
		message = line[0] == '[' ? strchr(line, ']') : NULL;
		message = strim(message ? message + 1 : line);
		for (i = 0; i < count; i++)
			if (!strncmp(saved[i], message, sizeof(saved[i]) - 1))
				break;
		if (i == count)
			strscpy(saved[count++], message, sizeof(saved[0]));
	}
	sequence = iter.cur_seq;
	if (!count)
		pr_notice("ORCA UFS err | no supplier errors captured\n");
	for (i = 0; i < count; i++)
		for (offset = 0; saved[i][offset]; offset += 38) {
			pr_err("ORCA UFS err | %.*s\n", 38, saved[i] + offset);
			if (strlen(saved[i] + offset) <= 38)
				break;
		}
}

static void topaz_root_status(struct work_struct *work)
{
	if (READ_ONCE(system_state) == SYSTEM_SCHEDULING) {
		pr_notice("ORCA Topaz | still waiting for kernel init or root\n");
		topaz_log_probes();
		topaz_log_storage_errors();
		schedule_delayed_work(to_delayed_work(work), 6 * HZ);
	}
}

static DECLARE_DELAYED_WORK(topaz_root_diagnostic, topaz_root_status);

/* Arm this before device_initcall. A probe may block the init thread long
 * before the kernel reaches late_initcall or starts its rootwait timer.
 */
static int __init topaz_watch_probes(void)
{
	if (topaz_bootfb_fdt(initial_boot_params))
		schedule_delayed_work(&topaz_root_diagnostic, 12 * HZ);
	return 0;
}
subsys_initcall_sync(topaz_watch_probes);

static int __init topaz_root_check(void)
{
	dev_t root;
	int pending;

	if (!topaz_bootfb_fdt(initial_boot_params))
		return 0;
	pending = early_lookup_bdev("PARTLABEL=userdata", &root);
	pr_notice("ORCA Topaz GPT | userdata %s | root ext4 ro\n",
		  pending ? "pending" : "found");
	if (pending)
		topaz_log_probes();
	return 0;
}
late_initcall_sync(topaz_root_check);
