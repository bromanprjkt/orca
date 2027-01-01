// SPDX-License-Identifier: GPL-2.0-only
/* Translate only the radio resources checked against the Khaje board tree. */
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/memblock.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_reserved_mem.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-radio-fdt.h"

extern const u8 __dtbo_topaz_radio_begin[], __dtbo_topaz_radio_end[];

static bool __init topaz_radio_reserved(const void *fdt, unsigned int handle)
{
	struct device_node *node = of_find_node_by_phandle(handle);
	struct reserved_mem *memory;
	struct memblock_region *region;
	const fdt32_t *reg;
	phys_addr_t base;
	bool reserved = false;
	int offset;

	if (!node)
		return false;
	memory = of_reserved_mem_lookup(node);
	offset = fdt_node_offset_by_phandle(fdt, handle);
	reg = fdt_getprop(fdt, offset, "reg", NULL);
	base = reg ? (u64)fdt32_to_cpu(reg[0]) << 32 | fdt32_to_cpu(reg[1]) : 0;
	if (memory && reg && memory->base == base && memory->size == fdt32_to_cpu(reg[3])) {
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

static bool __init topaz_radio_live(const char *path, const char *type,
				   unsigned int *handle, bool required)
{
	struct device_node *node = of_find_node_by_path(path);
	bool valid = !node && !required;

	if (node) {
		valid = of_device_is_compatible(node, type) && (!handle || node->phandle);
		if (valid && handle)
			*handle = node->phandle;
	}
	of_node_put(node);
	return valid;
}

static bool __init topaz_radio_ldo(const char *name, u32 minimum, u32 maximum,
				  unsigned int *handle)
{
	struct device_node *node;
	const char *actual;
	u32 low, high;
	char path[128], expected[24];
	bool valid = true;

	snprintf(path, sizeof(path), "/soc/rpm-glink/rpm-requests/regulators/%s", name);
	node = of_find_node_by_path(path);
	snprintf(expected, sizeof(expected), "pm6125_%s", name);
	if (node) {
		valid = node->phandle && !of_property_read_string(node, "regulator-name", &actual) &&
			!strcmp(actual, expected) &&
			!of_property_read_u32(node, "regulator-min-microvolt", &low) && low == minimum &&
			!of_property_read_u32(node, "regulator-max-microvolt", &high) && high == maximum;
		if (valid)
			*handle = node->phandle;
	}
	of_node_put(node);
	return valid;
}

static int __init topaz_radio_remove(struct of_changeset *changes, unsigned int mask)
{
	static const struct { const char *path, *property; unsigned int feature; } obsolete[] = {
		{ TOPAZ_MODEM_PATH, "cx-supply", TOPAZ_RADIO_MODEM },
		{ TOPAZ_MODEM_PATH, "cx-uV-uA", TOPAZ_RADIO_MODEM },
		{ TOPAZ_MODEM_PATH, "reg-names", TOPAZ_RADIO_MODEM },
		{ TOPAZ_UART_PATH, "interrupts-extended", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "dmas", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "dma-names", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "interconnects", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "interconnect-names", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "pinctrl-2", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "pinctrl-3", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "qcom,wrapper-core", TOPAZ_RADIO_BT },
		{ TOPAZ_WIFI_PATH, "vdd-cx-mx-supply", TOPAZ_RADIO_WIFI },
		{ TOPAZ_WIFI_PATH, "qcom,wlan-msa-fixed-region", TOPAZ_RADIO_WIFI },
	};
	unsigned int i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(obsolete); i++) {
		struct device_node *node;
		struct property *property;

		if (!(mask & obsolete[i].feature))
			continue;
		node = of_find_node_by_path(obsolete[i].path);
		property = of_find_property(node, obsolete[i].property, NULL);
		ret = property ? of_changeset_remove_property(changes, node, property) : 0;
		of_node_put(node);
		if (ret)
			return ret;
	}
	return 0;
}

static void __init topaz_radio_report_cells(const void *fdt, int node,
					 const char *label, const char *name)
{
	const fdt32_t *cells;
	char line[160];
	int length, used, i;

	cells = fdt_getprop(fdt, node, name, &length);
	used = scnprintf(line, sizeof(line), "%s %s bytes %d", label, name, length);
	if (cells && length > 0 && !(length % 4))
		for (i = 0; i < min(length / 4, 8); i++)
			used += scnprintf(line + used, sizeof(line) - used, " %x",
					  fdt32_to_cpu(cells[i]));
	pr_warn("ORCA Topaz DT radio %s\n", line);
}

static void __init topaz_radio_bt_report(const void *fdt,
					const struct topaz_input_fdt *input)
{
	static const char * const fields[] = { "reg", "clocks", "interrupts-extended",
		"pinctrl-0", "pinctrl-1", "pinctrl-2", "pinctrl-3" };
	int uart = fdt_path_offset(fdt, TOPAZ_UART_PATH);
	int bt = fdt_path_offset(fdt, TOPAZ_BT_PATH);
	unsigned int i;

	/* Fixed public resources only. Never include a Bluetooth MAC or unit firmware. */
	pr_warn("ORCA Topaz DT radio UART present %u enabled %u parent-match %u compatible %u child %u\n",
		uart >= 0, uart >= 0 && topaz_input_available(fdt, uart),
		uart >= 0 && fdt_parent_offset(fdt, uart) == input->node[TOPAZ_QUP],
		uart >= 0 && !fdt_node_check_compatible(fdt, uart, "qcom,msm-geni-serial-hs"),
		uart >= 0 && fdt_first_subnode(fdt, uart) >= 0);
	pr_warn("ORCA Topaz DT radio BT present %u enabled %u compatible %u providers %x %x %x\n",
		bt >= 0, bt >= 0 && topaz_input_available(fdt, bt),
		bt >= 0 && !fdt_node_check_compatible(fdt, bt, "qca,wcn3990"),
		input->gcc, input->gpio, topaz_ufs_provider(fdt, "arm,gic-v3"));
	if (uart >= 0)
		for (i = 0; i < ARRAY_SIZE(fields); i++)
			topaz_radio_report_cells(fdt, uart, "UART", fields[i]);
	if (bt >= 0)
		topaz_radio_report_cells(fdt, bt, "BT", "qca,bt-sw-ctrl-gpio");
}

static int __init topaz_radio_init(void)
{
	const void *fdt = initial_boot_params;
	struct topaz_input_fdt input = {};
	struct topaz_radio_fdt board = {};
	struct of_changeset changes;
	struct device_node *gcc;
	unsigned int mask = 0, live[7] = {};
	size_t size = __dtbo_topaz_radio_end - __dtbo_topaz_radio_begin;
	bool removed = false;
	const char *reason;
	void *overlay;
	int id = 0, ret;

	if (!topaz_input_fdt_check(fdt, &input))
		return 0;
	gcc = of_find_node_by_phandle(input.gcc);
	ret = of_property_read_bool(gcc, "xiaomi,topaz-ufs-clocks");
	of_node_put(gcc);
	if (!ret || !topaz_radio_live("/soc/rpm-glink/rpm-requests", "qcom,rpm-sm6225", NULL, true)) {
		pr_warn("ORCA Topaz radio binding skipped (storage suppliers unavailable)\n");
		return 0;
	}
	if (IS_ENABLED(CONFIG_QCOM_Q6V5_PAS)) {
		reason = topaz_radio_modem_check(fdt, &board);
		if (!reason && !topaz_radio_reserved(fdt, board.modem_mem))
			reason = "modem memory is not reserved by Linux";
		if (!reason &&
		    (!topaz_radio_live("/soc/rpm-glink/rpm-requests/clock-controller", "qcom,rpmcc-sm6225", &live[0], true) ||
		     !topaz_radio_live("/soc/rpm-glink/rpm-requests/power-controller", "qcom,sm6225-rpmpd", &live[1], false)))
			reason = "modem RPM suppliers";
		if (reason)
			pr_warn("ORCA Topaz modem binding rejected (%s)\n", reason);
		else
			mask |= TOPAZ_RADIO_MODEM;
	}
	if (IS_ENABLED(CONFIG_BT_HCIUART_QCA)) {
		reason = topaz_radio_bt_check(fdt, &input, &board);
		if (!reason && !topaz_radio_ldo("l9", 1800000, 1800000, &live[3]))
			reason = "Bluetooth shared L9 constraints";
		if (reason) {
			pr_warn("ORCA Topaz Bluetooth binding rejected (%s)\n", reason);
			topaz_radio_bt_report(fdt, &input);
		} else {
			mask |= TOPAZ_RADIO_BT;
		}
	}
	if (IS_ENABLED(CONFIG_ATH10K_SNOC)) {
		reason = topaz_radio_wifi_check(fdt, &board);
		if (!reason && !topaz_radio_reserved(fdt, board.wlan_mem))
			reason = "WLAN memory is not reserved by Linux";
		if (!reason && !topaz_radio_ldo("l8", 640000, 640000, &live[2]))
			reason = "WLAN L8 constraints";
		if (reason)
			pr_warn("ORCA Topaz WLAN binding rejected (%s)\n", reason);
		else
			mask |= TOPAZ_RADIO_WIFI;
	}
	if (mask & (TOPAZ_RADIO_BT | TOPAZ_RADIO_WIFI)) {
		if (!topaz_radio_ldo("l16", 1800000, 1800000, &live[4]) ||
		    !topaz_radio_ldo("l17", 1304000, 1304000, &live[5]) ||
		    !topaz_radio_ldo("l23", 3200000, 3312000, &live[6])) {
			pr_warn("ORCA Topaz WCN3990 binding rejected (shared PM6125 constraints)\n");
			mask &= ~(TOPAZ_RADIO_BT | TOPAZ_RADIO_WIFI);
		}
	}
	if (!mask)
		return 0;
	overlay = kmemdup(__dtbo_topaz_radio_begin, size, GFP_KERNEL);
	if (!overlay)
		return -ENOMEM;
	if (!topaz_radio_overlay(overlay, size, mask, &board, live)) {
		kfree(overlay);
		return -EINVAL;
	}
	of_changeset_init(&changes);
	ret = topaz_radio_remove(&changes, mask);
	if (!ret) {
		ret = of_changeset_apply(&changes);
		removed = !ret;
	}
	if (!ret)
		ret = of_overlay_fdt_apply(overlay, size, &id, NULL);
	kfree(overlay);
	if (ret) {
		if (id)
			of_overlay_remove(&id);
		if (removed)
			of_changeset_revert(&changes);
		pr_err("ORCA Topaz radio overlay failed (%d)\n", ret);
	} else {
		pr_info("ORCA Topaz radio DT ready, modem %u Bluetooth %u WLAN %u\n",
			!!(mask & TOPAZ_RADIO_MODEM), !!(mask & TOPAZ_RADIO_BT), !!(mask & TOPAZ_RADIO_WIFI));
	}
	of_changeset_destroy(&changes);
	return ret;
}
/* Storage and GPU suppliers precede this adapter and platform discovery. */
postcore_initcall_sync(topaz_radio_init);
