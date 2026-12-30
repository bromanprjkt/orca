// SPDX-License-Identifier: GPL-2.0-only
/* Board-validated USB2 peripheral handoff for the Topaz RAM diagnostic session. */
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-usb-fdt.h"
#include "topaz-fdt-log.h"

static struct of_changeset usb_changes;
static int usb_change_error;

static void __init topaz_usb_set(struct device_node *node, const char *name,
			       const void *data, unsigned int size)
{
	struct property *prop;

	if (usb_change_error)
		return;
	prop = kzalloc_obj(*prop);
	if (!prop) {
		usb_change_error = -ENOMEM;
		return;
	}
	prop->name = kstrdup(name, GFP_KERNEL);
	prop->value = kmemdup(data, size, GFP_KERNEL);
	prop->length = size;
	if (!prop->name || !prop->value) {
		usb_change_error = -ENOMEM;
	} else {
		of_property_set_flag(prop, OF_DYNAMIC);
		usb_change_error = of_changeset_update_property(&usb_changes, node, prop);
	}
	if (usb_change_error) {
		kfree(prop->value);
		kfree(prop->name);
		kfree(prop);
	}
}

static void __init topaz_usb_remove(struct device_node *node, const char *name)
{
	struct property *prop = of_find_property(node, name, NULL);

	if (prop && !usb_change_error)
		usb_change_error = of_changeset_remove_property(&usb_changes, node, prop);
}

static int __init topaz_usb_init(void)
{
	const void *fdt = initial_boot_params;
	struct topaz_usb_fdt wiring = {};
	struct device_node *nodes[TOPAZ_USB_NODES] = {};
	struct device_node *wrapper, *core, *phy;
	__be32 cells[4];
	char path[256];
	int i, ret = -ENODEV;

	if (!topaz_usb_fdt_check(fdt, &wiring)) {
		pr_err("ORCA Topaz USB binding rejected (%s); preserving firmware DT\n", wiring.error);
		topaz_fdt_log_node(fdt, "USB", "qcom,dwc-usb3-msm");
		topaz_fdt_log_node(fdt, "USB", "snps,dwc3");
		topaz_fdt_log_node(fdt, "USB", "qcom,usb-hsphy-snps-femto");
		return -ENODEV;
	}
	for (i = 0; i < TOPAZ_USB_NODES; i++) {
		if (fdt_get_path(fdt, wiring.node[i], path, sizeof(path)))
			goto put_nodes;
		nodes[i] = of_find_node_by_path(path);
		if (!nodes[i])
			goto put_nodes;
	}
	wrapper = nodes[TOPAZ_USB_WRAPPER];
	core = nodes[TOPAZ_USB_CORE];
	phy = nodes[TOPAZ_USB_PHY];
	of_changeset_init(&usb_changes);
	topaz_usb_set(wrapper, "compatible", "qcom,dwc3", sizeof("qcom,dwc3"));
	/* QSCRATCH lies inside the verified 1 MiB Qualcomm wrapper resource. */
	cells[0] = cpu_to_be32(0x4ef8800);
	cells[1] = cpu_to_be32(0x400);
	topaz_usb_set(wrapper, "reg", cells, 2 * sizeof(*cells));
	topaz_usb_remove(wrapper, "reg-names");
	topaz_usb_remove(wrapper, "extcon");
	topaz_usb_remove(wrapper, "resets");
	topaz_usb_remove(wrapper, "reset-names");
	topaz_usb_remove(wrapper, "USB3_GDSC-supply");
	topaz_usb_remove(wrapper, "dpdm-supply");
	topaz_usb_remove(wrapper, "interconnects");
	topaz_usb_remove(wrapper, "interconnect-names");
	/* Active-only operation does not use MPM wakeup IRQs or role switching. */
	topaz_usb_remove(wrapper, "interrupts-extended");
	topaz_usb_remove(wrapper, "interrupt-names");
	topaz_usb_set(wrapper, "qcom,select-utmi-as-pipe-clk", NULL, 0);
	topaz_usb_remove(core, "iommus");
	topaz_usb_remove(core, "usb-phy");
	cells[0] = cpu_to_be32(wiring.phy);
	topaz_usb_set(core, "phys", cells, sizeof(*cells));
	topaz_usb_set(core, "phy-names", "usb2-phy", sizeof("usb2-phy"));
	topaz_usb_remove(core, "usb-role-switch");
	topaz_usb_set(core, "dr_mode", "peripheral", sizeof("peripheral"));
	topaz_usb_set(core, "maximum-speed", "high-speed", sizeof("high-speed"));
	topaz_usb_set(core, "snps,dis_u2_susphy_quirk", NULL, 0);
	topaz_usb_set(core, "snps,dis_enblslpm_quirk", NULL, 0);
	/* Matching register layout in both pinned upstream and Xiaomi Femto code. */
	topaz_usb_set(phy, "compatible", "qcom,sm6225-usb-hs-phy",
		      sizeof("qcom,sm6225-usb-hs-phy"));
	cells[0] = cpu_to_be32(0x1613000);
	cells[1] = cpu_to_be32(0x110);
	topaz_usb_set(phy, "reg", cells, 2 * sizeof(*cells));
	topaz_usb_remove(phy, "reg-names");
	/* Profiles without regulator providers retain firmware rail settings. */
	if (!IS_ENABLED(CONFIG_REGULATOR)) {
		topaz_usb_remove(phy, "vdd-supply");
		topaz_usb_remove(phy, "vdda18-supply");
		topaz_usb_remove(phy, "vdda33-supply");
	}
	cells[0] = cpu_to_be32(wiring.gcc);
	cells[1] = cpu_to_be32(139);
	cells[2] = cpu_to_be32(wiring.gcc);
	cells[3] = cpu_to_be32(1);
	topaz_usb_set(phy, "clocks", cells, sizeof(cells));
	topaz_usb_set(phy, "clock-names", "ref\0cfg_ahb", sizeof("ref\0cfg_ahb"));
	cells[1] = 0;
	topaz_usb_set(phy, "resets", cells, 2 * sizeof(*cells));
	topaz_usb_remove(phy, "reset-names");
	cells[0] = 0;
	topaz_usb_set(phy, "#phy-cells", cells, sizeof(*cells));
	ret = usb_change_error ? usb_change_error : of_changeset_apply(&usb_changes);
	if (ret) {
		struct of_changeset_entry *entry;

		pr_err("ORCA Topaz USB DT adaptation failed (%d)\n", ret);
		if (usb_change_error) {
			list_for_each_entry(entry, &usb_changes.entries, node) {
				if (entry->action != OF_RECONFIG_UPDATE_PROPERTY)
					continue;
				kfree(entry->prop->name);
				kfree(entry->prop->value);
				kfree(entry->prop);
			}
		}
	} else {
		pr_info("ORCA Topaz USB2 peripheral DT ready, upstream Femto PHY\n");
	}
	of_changeset_destroy(&usb_changes);
put_nodes:
	for (i = 0; i < TOPAZ_USB_NODES; i++)
		of_node_put(nodes[i]);
	return ret;
}
postcore_initcall_sync(topaz_usb_init);
