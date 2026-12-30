// SPDX-License-Identifier: GPL-2.0-only
/* Translate the verified Topaz Android touch binding before platform discovery. */
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-input-fdt.h"

/* Applied properties live as long as the built-in devices. */
static struct of_changeset changes;
static int change_error;

static void __init topaz_input_set(struct device_node *node, const char *name,
				 const void *data, unsigned int size)
{
	struct property *prop;

	if (change_error)
		return;
	prop = kzalloc_obj(*prop);
	if (!prop) {
		change_error = -ENOMEM;
		return;
	}
	prop->name = kstrdup(name, GFP_KERNEL);
	prop->value = kmemdup(data, size, GFP_KERNEL);
	prop->length = size;
	if (!prop->name || !prop->value) {
		change_error = -ENOMEM;
	} else {
		of_property_set_flag(prop, OF_DYNAMIC);
		change_error = of_changeset_update_property(&changes, node, prop);
	}
	if (change_error) {
		kfree(prop->value);
		kfree(prop->name);
		kfree(prop);
	}
}

static void __init topaz_input_remove(struct device_node *node, const char *name)
{
	struct property *prop = of_find_property(node, name, NULL);

	if (prop && !change_error)
		change_error = of_changeset_remove_property(&changes, node, prop);
}

static int __init topaz_input_init(void)
{
	const void *fdt = initial_boot_params;
	struct topaz_input_fdt wiring = {};
	struct device_node *nodes[TOPAZ_INPUT_NODES] = {};
	struct device_node *gcc, *qup, *bus, *touch, *alternate = NULL;
	__be32 clocks[3], pins[3], value;
	char path[256];
	int i, ret = -EINVAL;

	if (!topaz_input_fdt_check(fdt, &wiring)) {
		pr_err("ORCA Topaz input binding rejected; preserving firmware DT\n");
		return -ENODEV;
	}
	for (i = 0; i < TOPAZ_INPUT_NODES; i++) {
		if (fdt_get_path(fdt, wiring.node[i], path, sizeof(path)))
			goto put_nodes;
		nodes[i] = of_find_node_by_path(path);
		if (!nodes[i])
			goto put_nodes;
	}
	if (wiring.alternate >= 0) {
		if (fdt_get_path(fdt, wiring.alternate, path, sizeof(path)))
			goto put_nodes;
		alternate = of_find_node_by_path(path);
		if (!alternate)
			goto put_nodes;
	}
	gcc = nodes[TOPAZ_GCC];
	qup = nodes[TOPAZ_QUP];
	bus = nodes[TOPAZ_I2C];
	touch = nodes[TOPAZ_FTS];
	of_changeset_init(&changes);
	/* Active-only TLMM interrupts use GIC SPI 227. Suspend needs an MPM port. */
	topaz_input_remove(nodes[TOPAZ_TLMM], "wakeup-parent");
	/* Use the board XO directly at 19.2 MHz, with no RPM or voltage changes. */
	clocks[0] = cpu_to_be32(wiring.xo);
	clocks[1] = cpu_to_be32(wiring.xo);
	clocks[2] = cpu_to_be32(wiring.sleep);
	topaz_input_set(gcc, "clocks", clocks, sizeof(clocks));
	topaz_input_set(gcc, "clock-names", "bi_tcxo\0bi_tcxo_ao\0sleep_clk",
			sizeof("bi_tcxo\0bi_tcxo_ao\0sleep_clk"));
	topaz_input_remove(gcc, "vdd_cx-supply");
	topaz_input_remove(gcc, "vdd_mx-supply");
	value = cpu_to_be32(1);
	topaz_input_set(gcc, "xiaomi,topaz-fifo-clocks", &value, sizeof(value));
	/* FIFO transfers do not use the downstream SMMU, GPI or ICC bindings. */
	topaz_input_remove(qup, "iommus");
	topaz_input_remove(bus, "iommus");
	topaz_input_remove(bus, "interconnects");
	topaz_input_remove(bus, "interconnect-names");
	topaz_input_remove(bus, "dmas");
	topaz_input_remove(bus, "dma-names");
	topaz_input_set(bus, "compatible", "xiaomi,topaz-geni-i2c",
			sizeof("xiaomi,topaz-geni-i2c"));
	topaz_input_set(bus, "clock-names", "se", sizeof("se"));
	value = cpu_to_be32(400000);
	topaz_input_set(bus, "clock-frequency", &value, sizeof(value));
	/* The ABL display stays active without a downstream panel driver. */
	topaz_input_remove(touch, "panel");
	/* Duplicate GPIO aliases and the other panel option look shared to gpiolib. */
	topaz_input_remove(touch, "focaltech,irq-gpio");
	topaz_input_remove(touch, "focaltech,reset-gpio");
	topaz_input_remove(touch, "focaltech,avdd-gpio");
	if (alternate)
		topaz_input_set(alternate, "status", "disabled", sizeof("disabled"));
	topaz_input_set(touch, "compatible", "xiaomi,topaz-fts",
			sizeof("xiaomi,topaz-fts"));
	topaz_input_set(touch, "pinctrl-names", "default\0sleep\0release",
			sizeof("default\0sleep\0release"));
	pins[0] = cpu_to_be32(wiring.gpio);
	pins[1] = cpu_to_be32(80);
	pins[2] = 0;
	topaz_input_set(touch, "irq-gpios", pins, sizeof(pins));
	pins[1] = cpu_to_be32(86);
	pins[2] = cpu_to_be32(1);
	topaz_input_set(touch, "reset-gpios", pins, sizeof(pins));
	pins[1] = cpu_to_be32(36);
	pins[2] = 0;
	topaz_input_set(touch, "avdd-gpios", pins, sizeof(pins));
	value = cpu_to_be32(10800);
	topaz_input_set(touch, "touchscreen-size-x", &value, sizeof(value));
	value = cpu_to_be32(24000);
	topaz_input_set(touch, "touchscreen-size-y", &value, sizeof(value));
	ret = change_error ? change_error : of_changeset_apply(&changes);
	if (ret) {
		pr_err("ORCA Topaz input DT adaptation failed (%d)\n", ret);
		if (change_error) {
			struct of_changeset_entry *entry;

			/* Preparation failed before any property reached the live tree. */
			list_for_each_entry(entry, &changes.entries, node) {
				if (entry->action != OF_RECONFIG_UPDATE_PROPERTY)
					continue;
				kfree(entry->prop->name);
				kfree(entry->prop->value);
				kfree(entry->prop);
			}
		}
	} else {
		pr_info("ORCA Topaz input DT ready, SE2 FIFO, GPIO IRQ80/reset86/AVDD36\n");
	}
	of_changeset_destroy(&changes);
put_nodes:
	of_node_put(alternate);
	for (i = 0; i < TOPAZ_INPUT_NODES; i++)
		of_node_put(nodes[i]);
	return ret;
}
/* Normalize consumers before gpiolib's postcore shared-GPIO scan. */
core_initcall_sync(topaz_input_init);
