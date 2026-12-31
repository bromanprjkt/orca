// SPDX-License-Identifier: GPL-2.0-only
/* Translate the verified Topaz firmware bindings before platform discovery. */
#include <dt-bindings/clock/qcom,gcc-khaje.h>
#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "topaz-input-fdt.h"
#include "topaz-keys-fdt.h"
#include "topaz-cpu-fdt.h"
#include "topaz-pmic-fdt.h"
#include "topaz-storage-fdt.h"
#include "topaz-fdt-log.h"

/* Applied properties live as long as the built-in devices. */
static struct of_changeset changes;
static int change_error;
/* Preserve the first failed check until the storage initcall runs. */
const char *topaz_ufs_rejection __initdata;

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

static void __init topaz_cpu_prepare(const void *fdt, const struct topaz_input_fdt *board)
{
	struct topaz_cpu_fdt wiring = {};
	struct device_node *nodes[9] = {};
	const char *reason = topaz_cpu_check(fdt, board, &wiring);
	char path[128];
	__be32 value, cells[3];
	unsigned int i;

	if (reason) {
		pr_warn("ORCA Topaz CPUFreq binding rejected (%s)\n", reason);
		return;
	}
	for (i = 0; i < ARRAY_SIZE(nodes); i++) {
		int node = i ? wiring.cpu[i - 1] : wiring.controller;

		if (fdt_get_path(fdt, node, path, sizeof(path)))
			goto put_nodes;
		nodes[i] = of_find_node_by_path(path);
		if (!nodes[i])
			goto put_nodes;
	}
	cells[0] = cpu_to_be32(board->xo);
	cells[1] = cpu_to_be32(board->gcc);
	cells[2] = cpu_to_be32(162);
	topaz_input_set(nodes[0], "clocks", cells, sizeof(cells));
	value = cpu_to_be32(1);
	topaz_input_set(nodes[0], "#freq-domain-cells", &value, sizeof(value));
	for (i = 0; i < 8; i++) {
		cells[0] = cpu_to_be32(wiring.phandle);
		cells[1] = cpu_to_be32(i / 4);
		topaz_input_set(nodes[i + 1], "qcom,freq-domain", cells, 2 * sizeof(*cells));
	}
	pr_info("ORCA Topaz CPUFreq DT ready, firmware LUT, two clusters\n");
put_nodes:
	for (i = 0; i < ARRAY_SIZE(nodes); i++)
		of_node_put(nodes[i]);
}

static void __init topaz_keys_prepare(const void *fdt)
{
	struct topaz_keys_fdt wiring = {};
	struct device_node *nodes[TOPAZ_KEY_NODES] = {};
	__be32 cells[4], value;
	char path[256];
	int i, count;

	if (!topaz_keys_fdt_check(fdt, &wiring)) {
		pr_warn("ORCA Topaz key binding rejected (%s); preserving key DT\n", wiring.error);
		topaz_fdt_log_node(fdt, "keys", "qcom,spmi-pmic-arb");
		topaz_fdt_log_node(fdt, "keys", "qcom,mpm-khaje");
		topaz_fdt_log_node(fdt, "keys", "qcom,spmi-pmic");
		topaz_fdt_log_node(fdt, "keys", "qcom,pm8998-pon");
		topaz_fdt_log_node(fdt, "keys", "qcom,pm8941-pwrkey");
		topaz_fdt_log_node(fdt, "keys", "qcom,pm8941-resin");
		return;
	}
	count = wiring.pon_error ? TOPAZ_KEY_PON : TOPAZ_KEY_NODES;
	if (wiring.pon_error) {
		pr_warn("ORCA Topaz PON binding rejected (%s); preserving PON DT\n",
			wiring.pon_error);
		topaz_fdt_log_node(fdt, "keys", "qcom,qpnp-power-on");
	}
	for (i = 0; i < count; i++) {
		if (!fdt_get_path(fdt, wiring.node[i], path, sizeof(path)))
			nodes[i] = of_find_node_by_path(path);
		if (!nodes[i]) {
			pr_warn("ORCA Topaz key binding rejected (live node %d missing)\n", i);
			goto put_nodes;
		}
	}
	/* Khaje MPM input 86 forwards the active SPMI IRQ to GIC SPI 183. */
	cells[0] = cpu_to_be32(wiring.gic);
	cells[1] = 0;
	cells[2] = cpu_to_be32(183);
	cells[3] = cpu_to_be32(4);
	topaz_input_set(nodes[TOPAZ_KEY_SPMI], "interrupts-extended", cells, sizeof(cells));
	value = cpu_to_be32(2);
	topaz_input_set(nodes[TOPAZ_KEY_SPMI], "#address-cells", &value, sizeof(value));
	value = 0;
	topaz_input_set(nodes[TOPAZ_KEY_SPMI], "#size-cells", &value, sizeof(value));
	value = cpu_to_be32(wiring.spmi);
	topaz_input_set(nodes[TOPAZ_KEY_PMIC], "interrupt-parent", &value, sizeof(value));
	cells[0] = 0;
	cells[1] = 0;
	topaz_input_set(nodes[TOPAZ_KEY_PMIC], "reg", cells, 2 * sizeof(*cells));
	topaz_input_set(nodes[TOPAZ_KEY_GPIO], "interrupt-parent", &value, sizeof(value));
	cells[0] = cpu_to_be32(wiring.gpio);
	cells[1] = 0;
	cells[2] = 0;
	cells[3] = cpu_to_be32(9);
	topaz_input_set(nodes[TOPAZ_KEY_GPIO], "gpio-ranges", cells, sizeof(cells));
	if (wiring.pon_error)
		goto prepared;
	/* qcom-pon populates the two children of the PM6125 PON block. */
	topaz_input_set(nodes[TOPAZ_KEY_PON], "compatible", "qcom,pm8998-pon",
			sizeof("qcom,pm8998-pon"));
	topaz_input_remove(nodes[TOPAZ_KEY_PON], "interrupts");
	topaz_input_remove(nodes[TOPAZ_KEY_PON], "interrupt-names");
	for (i = 0; i < 2; i++) {
		struct device_node *key = nodes[i ? TOPAZ_KEY_RESIN : TOPAZ_KEY_POWER];
		const char *compatible = i ? "qcom,pm8941-resin" : "qcom,pm8941-pwrkey";

		topaz_input_set(key, "compatible", compatible, strlen(compatible) + 1);
		cells[0] = 0;
		cells[1] = cpu_to_be32(8);
		cells[2] = cpu_to_be32(i);
		cells[3] = cpu_to_be32(3);
		topaz_input_set(key, "interrupts", cells, sizeof(cells));
		topaz_input_set(key, "bias-pull-up", NULL, 0);
	}
prepared:
	if (!change_error)
		pr_info("ORCA Topaz key DT prepared, PM6125 %s\n",
			wiring.pon_error ? "GPIO5 only" : "power/resin/GPIO5");
put_nodes:
	for (i = 0; i < TOPAZ_KEY_NODES; i++)
		of_node_put(nodes[i]);
}

static void __init topaz_pmic_prepare(const void *fdt)
{
	struct topaz_pmic_fdt wiring = {};
	struct device_node *adc = NULL, *thermal = NULL;
	const char *reason = topaz_pmic_check(fdt, &wiring);
	__be32 channels[2], parent;
	char path[256];

	if (reason) {
		pr_warn("ORCA Topaz PMIC thermal binding rejected (%s)\n", reason);
		return;
	}
	if (!fdt_get_path(fdt, wiring.adc, path, sizeof(path)))
		adc = of_find_node_by_path(path);
	if (!fdt_get_path(fdt, wiring.thermal, path, sizeof(path)))
		thermal = of_find_node_by_path(path);
	if (!adc || !thermal) {
		pr_warn("ORCA Topaz PMIC thermal binding rejected (live nodes missing)\n");
		goto out;
	}
	parent = cpu_to_be32(wiring.spmi);
	topaz_input_set(adc, "interrupt-parent", &parent, sizeof(parent));
	topaz_input_set(thermal, "interrupt-parent", &parent, sizeof(parent));
	channels[0] = cpu_to_be32(wiring.adc_id);
	channels[1] = cpu_to_be32(TOPAZ_PMIC_DIE_TEMP);
	topaz_input_set(thermal, "io-channels", channels, sizeof(channels));
	topaz_input_set(thermal, "io-channel-names", "thermal", sizeof("thermal"));
	if (!change_error)
		pr_info("ORCA Topaz PMIC thermal DT ready, ADC5 die channel\n");
out:
	of_node_put(thermal);
	of_node_put(adc);
}

/* Use the same changeset as the GCC input adapter. Neither the UFS PHY nor
 * the controller may see a partially translated clock or reset graph.
 */
static bool __init topaz_ufs_prepare(const void *fdt, const struct topaz_input_fdt *board,
				     struct device_node *gcc)
{
	static const char parents[] = "bi_tcxo\0bi_tcxo_ao\0sleep_clk\0ufs_phy_rx_symbol_0_clk\0"
				      "ufs_phy_rx_symbol_1_clk\0ufs_phy_tx_symbol_0_clk";
	static const char host_names[] = "core_clk\0bus_aggr_clk\0iface_clk\0core_clk_unipro\0"
					 "ice_core_clk\0ref_clk\0tx_lane0_sync_clk\0"
					 "rx_lane0_sync_clk\0rx_lane1_sync_clk";
	struct topaz_ufs_fdt ufs = {};
	struct device_node *phy, *host;
	__be32 g = cpu_to_be32(board->gcc), xo = cpu_to_be32(board->xo);
	__be32 host_clocks[] = {
		g, cpu_to_be32(GCC_UFS_PHY_AXI_CLK),
		g, cpu_to_be32(GCC_SYS_NOC_UFS_PHY_AXI_CLK),
		g, cpu_to_be32(GCC_UFS_PHY_AHB_CLK),
		g, cpu_to_be32(GCC_UFS_PHY_UNIPRO_CORE_CLK),
		g, cpu_to_be32(GCC_UFS_PHY_ICE_CORE_CLK),
		xo,
		g, cpu_to_be32(GCC_UFS_PHY_TX_SYMBOL_0_CLK),
		g, cpu_to_be32(GCC_UFS_PHY_RX_SYMBOL_0_CLK),
		g, cpu_to_be32(GCC_UFS_PHY_RX_SYMBOL_1_CLK),
	};
	__be32 phy_clocks[] = { xo, g, cpu_to_be32(GCC_UFS_PHY_PHY_AUX_CLK),
				g, cpu_to_be32(GCC_UFS_CLKREF_CLK) };
	__be32 power[] = { g, cpu_to_be32(GCC_UFS_PHY_GDSC) };
	__be32 reset[] = { g, cpu_to_be32(GCC_UFS_PHY_BCR) };
	__be32 clocks[] = { xo, xo, cpu_to_be32(board->sleep), 0, 0, 0, cpu_to_be32(1),
			    0, cpu_to_be32(2) };
	__be32 one = cpu_to_be32(1), gear = cpu_to_be32(3);
	const char *error = topaz_ufs_check(fdt, board, &ufs);
	unsigned int i;

	if (!error && IS_ENABLED(CONFIG_QCOM_TOPAZ_STORAGE))
		error = topaz_storage_check(fdt, board, &ufs);
	if (error) {
		topaz_ufs_rejection = error;
		pr_err("ORCA Topaz UFS binding rejected (%s)\n", error);
		return false;
	}
	host = of_find_node_by_phandle(fdt_get_phandle(fdt, ufs.host));
	phy = of_find_node_by_phandle(ufs.phy_id);
	if (!host || !phy) {
		topaz_ufs_rejection = "UFS live nodes";
		pr_err("ORCA Topaz UFS live nodes missing\n");
		of_node_put(phy);
		of_node_put(host);
		return false;
	}
	clocks[3] = clocks[5] = clocks[7] = cpu_to_be32(ufs.phy_id);
	topaz_input_set(gcc, "clocks", clocks, sizeof(clocks));
	topaz_input_set(gcc, "clock-names", parents, sizeof(parents));
	topaz_input_set(gcc, "#power-domain-cells", &one, sizeof(one));
	topaz_input_set(gcc, "xiaomi,topaz-ufs-clocks", NULL, 0);
	topaz_input_set(phy, "compatible", "qcom,sm6225-qmp-ufs-phy",
			sizeof("qcom,sm6225-qmp-ufs-phy"));
	topaz_input_set(phy, "clocks", phy_clocks, sizeof(phy_clocks));
	topaz_input_set(phy, "clock-names", "ref\0ref_aux\0qref", sizeof("ref\0ref_aux\0qref"));
	topaz_input_set(phy, "#clock-cells", &one, sizeof(one));
	topaz_input_set(phy, "reset-names", "ufsphy", sizeof("ufsphy"));
	topaz_input_set(phy, "power-domains", power, sizeof(power));
	topaz_input_set(host, "clocks", host_clocks, sizeof(host_clocks));
	topaz_input_set(host, "clock-names", host_names, sizeof(host_names));
	topaz_input_set(host, "reg-names", "std\0ice", sizeof("std\0ice"));
	topaz_input_set(host, "limit-hs-gear", &gear, sizeof(gear));
	topaz_input_set(host, "resets", reset, sizeof(reset));
	topaz_input_set(host, "reset-names", "rst", sizeof("rst"));
	topaz_input_set(host, "power-domains", power, sizeof(power));
	if (IS_ENABLED(CONFIG_QCOM_TOPAZ_STORAGE)) {
		/* The downstream vdd-hba regulator is the very same 0x1445004
		 * switch as the GCC power domain above. Never vote on it twice.
		 */
		topaz_input_remove(host, "vdd-hba-supply");
		topaz_input_remove(host, "vdd-hba-fixed-regulator");
		/* qnoc_probe now votes on the bus clocks through SMD RPM. */
		for (i = 0; i <= ARRAY_SIZE(topaz_nocs); i++) {
			const char *path = i == ARRAY_SIZE(topaz_nocs) ?
				"/soc/interconnect@1" : topaz_nocs[i].path;
			struct device_node *noc = of_find_node_by_path(path);

			if (!noc) {
				change_error = -ENODEV;
				break;
			}
			topaz_input_remove(noc, "clocks");
			topaz_input_remove(noc, "clock-names");
			of_node_put(noc);
		}
	}
	if (!change_error)
		pr_info("ORCA Topaz UFS resources prepared, waiting for suppliers\n");
	of_node_put(phy);
	of_node_put(host);
	return true;
}

static void __init topaz_fifo_bus(struct device_node *bus, unsigned int hz)
{
	__be32 value = cpu_to_be32(hz);

	topaz_input_remove(bus, "iommus");
	topaz_input_remove(bus, "interconnects");
	topaz_input_remove(bus, "interconnect-names");
	topaz_input_remove(bus, "dmas");
	topaz_input_remove(bus, "dma-names");
	topaz_input_set(bus, "compatible", "xiaomi,topaz-geni-i2c",
			sizeof("xiaomi,topaz-geni-i2c"));
	topaz_input_set(bus, "clock-names", "se", sizeof("se"));
	topaz_input_set(bus, "clock-frequency", &value, sizeof(value));
}

static void __init topaz_power_prepare(const void *fdt, const struct topaz_input_fdt *board)
{
	static const char * const name[] = { "SE1 power bus", "SM5602 gauge", "BQ2589x monitor" };
	struct device_node *nodes[3] = {};
	int offsets[3], i;
	char path[256];

	offsets[0] = topaz_power_bus(fdt, board, &offsets[1], &offsets[2]);
	if (offsets[0] < 0) {
		pr_warn("ORCA Topaz SE1 power bus binding rejected (controller resources)\n");
		return;
	}
	for (i = 0; i < 3; i++) {
		if (offsets[i] < 0) {
			const char *reason = "SE1 address or compatible mismatch";

			if (offsets[i] == -FDT_ERR_NOTFOUND)
				reason = "absent or disabled";
			else if (offsets[i] == -FDT_ERR_EXISTS)
				reason = "duplicate SE1 node";

			pr_warn("ORCA Topaz %s binding skipped (%s)\n", name[i], reason);
			continue;
		}
		if (!fdt_get_path(fdt, offsets[i], path, sizeof(path)))
			nodes[i] = of_find_node_by_path(path);
		if (!nodes[i]) {
			pr_warn("ORCA Topaz %s live node lookup failed\n", name[i]);
			if (!i)
				goto out;
		}
	}
	if (!nodes[1] && !nodes[2]) {
		pr_warn("ORCA Topaz SE1 power bus has no validated telemetry readers\n");
		goto out;
	}
	topaz_fifo_bus(nodes[0], 100000);
	/* Only the read-only I2C interfaces are used. Keep switch GPIOs untouched. */
	for (i = 1; i < 3; i++) {
		if (!nodes[i])
			continue;
		topaz_input_remove(nodes[i], "io-channels");
		topaz_input_remove(nodes[i], "io-channel-names");
	}
	if (nodes[2]) {
		topaz_input_remove(nodes[2], "pinctrl-names");
		topaz_input_remove(nodes[2], "pinctrl-0");
		topaz_input_remove(nodes[2], "interrupts");
		topaz_input_remove(nodes[2], "interrupt-parent");
		topaz_input_remove(nodes[2], "dpdm-supply");
		topaz_input_set(nodes[2], "compatible", "xiaomi,topaz-bq2589x-monitor",
				sizeof("xiaomi,topaz-bq2589x-monitor"));
	}
	if (change_error) {
		pr_warn("ORCA Topaz SE1 power DT preparation failed (%d)\n", change_error);
		goto out;
	}
	pr_info("ORCA Topaz SE1 power DT prepared at 100000 Hz\n");
	for (i = 1; i < 3; i++)
		if (nodes[i])
			pr_info("ORCA Topaz %s DT prepared for read-only telemetry\n", name[i]);
out:
	for (i = 0; i < 3; i++)
		of_node_put(nodes[i]);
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
	if (!IS_ENABLED(CONFIG_SCSI_UFS_QCOM) || !topaz_ufs_prepare(fdt, &wiring, gcc)) {
		/* Use the board XO directly at 19.2 MHz, with no RPM or voltage changes. */
		clocks[0] = cpu_to_be32(wiring.xo);
		clocks[1] = cpu_to_be32(wiring.xo);
		clocks[2] = cpu_to_be32(wiring.sleep);
		topaz_input_set(gcc, "clocks", clocks, sizeof(clocks));
		topaz_input_set(gcc, "clock-names", "bi_tcxo\0bi_tcxo_ao\0sleep_clk",
				sizeof("bi_tcxo\0bi_tcxo_ao\0sleep_clk"));
	}
	topaz_input_remove(gcc, "vdd_cx-supply");
	topaz_input_remove(gcc, "vdd_mx-supply");
	topaz_input_set(gcc, "xiaomi,topaz-fifo-clocks", NULL, 0);
	/* FIFO transfers do not use the downstream SMMU, GPI or ICC bindings. */
	topaz_input_remove(qup, "iommus");
	topaz_fifo_bus(bus, 400000);
	if (IS_ENABLED(CONFIG_BATTERY_SM5602))
		topaz_power_prepare(fdt, &wiring);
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
	topaz_keys_prepare(fdt);
	if (IS_ENABLED(CONFIG_QCOM_SPMI_ADC5) && IS_ENABLED(CONFIG_QCOM_SPMI_TEMP_ALARM))
		topaz_pmic_prepare(fdt);
	if (IS_ENABLED(CONFIG_ARM_QCOM_CPUFREQ_HW))
		topaz_cpu_prepare(fdt, &wiring);
	ret = change_error ? change_error : of_changeset_apply(&changes);
	if (ret) {
		if (!topaz_ufs_rejection)
			topaz_ufs_rejection = "input DT changeset";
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
