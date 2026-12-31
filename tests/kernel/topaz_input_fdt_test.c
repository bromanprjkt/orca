/* SPDX-License-Identifier: GPL-2.0-only */
/* Synthetic positive/negative fixtures for the exact kernel binding validator. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <libfdt.h>

#include "topaz-input-fdt.h"
#include "topaz-ufs-fdt.h"
#include "topaz-storage-fdt.h"
#include "topaz-storage-log.h"
#include "topaz-smmu.h"
#include "topaz-usb-fdt.h"
#include "topaz-keys-fdt.h"
#include "topaz-cpu-fdt.h"
#include "topaz-pmic-fdt.h"

static unsigned char tree[16384] __attribute__((aligned(8)));
static struct topaz_input_fdt wiring;

static int path(const char *name)
{
	int node = fdt_path_offset(tree, name);

	assert(node >= 0);
	return node;
}

static void cells(int node, const char *name, const unsigned int *values, unsigned int n)
{
	fdt32_t data[18];
	unsigned int i;

	assert(n <= sizeof(data) / sizeof(data[0]));
	for (i = 0; i < n; i++)
		data[i] = cpu_to_fdt32(values[i]);
	assert(!fdt_setprop(tree, node, name, data, n * 4));
}

static void prepare(void)
{
	const unsigned int msm[] = { 518, 0x10000 }, board[] = { 0x30022, 0 };
	const unsigned int splash[] = { 0, TOPAZ_FB_BASE, 0, TOPAZ_FB_RESERVED };
	const unsigned int coords[] = { 0, 0, 10799, 23999 };
	unsigned int reg[] = { 0x400000, 0xc00000 };
	unsigned int irq[] = { 0, 227, 4 }, clock[] = { 2, 104, 2, 105 };
	unsigned int gpio[] = { 1, 80, 2 };
	int node, parent, soc;

	assert(!fdt_create_empty_tree(tree, sizeof(tree)));
	assert(!fdt_setprop_string(tree, 0, "compatible", "qcom,khaje"));
	cells(0, "qcom,msm-id", msm, 2);
	cells(0, "qcom,board-id", board, 2);
	parent = fdt_add_subnode(tree, 0, "reserved-memory");
	assert(parent >= 0);
	assert(!fdt_setprop_u32(tree, parent, "#address-cells", 2));
	assert(!fdt_setprop_u32(tree, parent, "#size-cells", 2));
	node = fdt_add_subnode(tree, parent, "splash@5c000000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "label", "cont_splash_region"));
	cells(node, "reg", splash, 4);
	soc = fdt_add_subnode(tree, 0, "soc");
	assert(soc >= 0);
	assert(!fdt_setprop_u32(tree, soc, "#address-cells", 1));
	assert(!fdt_setprop_u32(tree, soc, "#size-cells", 1));
	node = fdt_add_subnode(tree, soc, "pinctrl@400000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,khaje-pinctrl"));
	assert(!fdt_setprop(tree, node, "gpio-controller", NULL, 0));
	assert(!fdt_setprop_u32(tree, node, "#gpio-cells", 2));
	cells(node, "reg", reg, 2);
	cells(node, "interrupts", irq, 3);
	assert(!fdt_setprop_u32(tree, node, "phandle", 1));
	soc = path("/soc");
	node = fdt_add_subnode(tree, soc, "clock-controller@1400000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,khaje-gcc"));
	reg[0] = 0x1400000;
	reg[1] = 0x1f0000;
	cells(node, "reg", reg, 2);
	assert(!fdt_setprop_u32(tree, node, "phandle", 2));
	soc = path("/soc");
	parent = fdt_add_subnode(tree, soc, "qup@4ac0000");
	assert(parent >= 0);
	assert(!fdt_setprop_string(tree, parent, "compatible", "qcom,geni-se-qup"));
	reg[0] = 0x4ac0000;
	reg[1] = 0x2000;
	cells(parent, "reg", reg, 2);
	cells(parent, "clocks", clock, 4);
	assert(!fdt_setprop_u32(tree, parent, "#address-cells", 1));
	assert(!fdt_setprop_u32(tree, parent, "#size-cells", 1));
	node = fdt_add_subnode(tree, parent, "i2c@4a88000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,i2c-geni"));
	reg[0] = 0x4a88000;
	reg[1] = 0x4000;
	cells(node, "reg", reg, 2);
	irq[1] = 329;
	cells(node, "interrupts", irq, 3);
	clock[1] = 96;
	cells(node, "clocks", clock, 2);
	assert(!fdt_setprop_u32(tree, node, "#address-cells", 1));
	assert(!fdt_setprop_u32(tree, node, "#size-cells", 0));
	parent = node;
	node = fdt_add_subnode(tree, parent, "focaltech@38");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "focaltech,fts"));
	assert(!fdt_setprop_u32(tree, node, "reg", 0x38));
	assert(!fdt_setprop_u32(tree, node, "interrupt-parent", 1));
	assert(!fdt_setprop_u32(tree, node, "focaltech,max-touch-number", 10));
	cells(node, "focaltech,display-coords", coords, 4);
	cells(node, "focaltech,irq-gpio", gpio, 3);
	cells(node, "interrupts", gpio + 1, 2);
	gpio[1] = 86;
	gpio[2] = 1;
	cells(node, "focaltech,reset-gpio", gpio, 3);
	gpio[1] = 36;
	gpio[2] = 0;
	cells(node, "focaltech,avdd-gpio", gpio, 3);
	node = fdt_add_subnode(tree, 0, "xo_board");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "fixed-clock"));
	assert(!fdt_setprop_u32(tree, node, "clock-frequency", 19200000));
	assert(!fdt_setprop_u32(tree, node, "#clock-cells", 0));
	assert(!fdt_setprop_u32(tree, node, "phandle", 3));
	node = fdt_add_subnode(tree, 0, "sleep_clk");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "fixed-clock"));
	assert(!fdt_setprop_u32(tree, node, "clock-frequency", 32764));
	assert(!fdt_setprop_u32(tree, node, "#clock-cells", 0));
	assert(!fdt_setprop_u32(tree, node, "phandle", 4));
	assert(topaz_input_fdt_check(tree, &wiring));
}

static void alternate(void)
{
	unsigned int gpio[] = { 1, 80, 2 };
	int node = fdt_add_subnode(tree, path("/soc/qup@4ac0000/i2c@4a88000"),
				   "goodix@5d");

	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "goodix,gt9896"));
	assert(!fdt_setprop_u32(tree, node, "reg", 0x5d));
	assert(!fdt_setprop_u32(tree, node, "interrupt-parent", 1));
	cells(node, "goodix,irq-gpio", gpio, 3);
	cells(node, "interrupts", gpio + 1, 2);
	gpio[1] = 86;
	gpio[2] = 1;
	cells(node, "goodix,reset-gpio", gpio, 3);
	gpio[1] = 36;
	gpio[2] = 0;
	cells(node, "goodix,avdd-gpio", gpio, 3);
}

static void prepare_usb(void)
{
	unsigned int reg[] = { 0x4e00000, 0x100000, 0x1612000, 4 };
	unsigned int clocks[] = { 2, 133, 2, 116, 2, 56, 2, 138, 2, 135 };
	unsigned int irq[] = { 0, 255, 4 }, phys[] = { 6, 7 };
	int node;

	prepare();
	node = fdt_add_subnode(tree, path("/soc"), "usb@4e00000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,dwc-usb3-msm"));
	assert(!fdt_setprop_u32(tree, node, "#address-cells", 1));
	assert(!fdt_setprop_u32(tree, node, "#size-cells", 1));
	cells(node, "reg", reg, 2);
	cells(node, "clocks", clocks, 10);
	node = fdt_add_subnode(tree, node, "dwc3@4e00000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "snps,dwc3"));
	reg[1] = 0xe000;
	cells(node, "reg", reg, 2);
	cells(node, "interrupts", irq, 3);
	cells(node, "usb-phy", phys, 2);
	assert(!fdt_setprop_u32(tree, node, "interrupt-parent", 5));
	node = fdt_add_subnode(tree, path("/soc"), "phy@1613000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,usb-hsphy-snps-femto"));
	reg[0] = 0x1613000;
	reg[1] = 0x110;
	cells(node, "reg", reg, 4);
	assert(!fdt_setprop_u32(tree, node, "phandle", 6));
	node = fdt_add_subnode(tree, path("/soc"), "interrupt-controller");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "arm,gic-v3"));
	assert(!fdt_setprop_u32(tree, node, "#interrupt-cells", 3));
	assert(!fdt_setprop_u32(tree, node, "phandle", 5));
}

static void usb_tests(void)
{
	const char *wrapper = "/soc/usb@4e00000";
	const char *core = "/soc/usb@4e00000/dwc3@4e00000";
	const char *targets[] = { wrapper, wrapper, core, core, core, core,
		"/soc/phy@1613000", "/soc/interrupt-controller" };
	const char *properties[] = { "reg", "clocks", "reg", "interrupts",
		"interrupt-parent", "usb-phy", "reg", "#interrupt-cells" };
	struct topaz_usb_fdt usb;
	fdt32_t copy[10];
	const fdt32_t *value;
	unsigned int i, j;
	int node, length;

	assert(!topaz_usb_fdt_check(NULL, &usb));
	prepare_usb();
	assert(topaz_usb_fdt_check(tree, &usb));
	assert(usb.gcc == 2 && usb.gic == 5);
	assert(usb.node[TOPAZ_USB_WRAPPER] == path(wrapper));
	assert(usb.node[TOPAZ_USB_CORE] == path(core));
	assert(usb.node[TOPAZ_USB_PHY] == path("/soc/phy@1613000") && usb.phy == 6);
	for (i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
		prepare_usb();
		node = path(targets[i]);
		value = fdt_getprop(tree, node, properties[i], &length);
		assert(value && length > 0 && length <= (int)sizeof(copy));
		memcpy(copy, value, length);
		for (j = 0; j < (unsigned int)length / 4; j++) {
			/* Only the USB2 PHY is consumed by this handoff. */
			if (!strcmp(properties[i], "usb-phy") && j == 1)
				continue;
			copy[j] ^= cpu_to_fdt32(1);
			assert(!fdt_setprop(tree, node, properties[i], copy, length));
			assert(!topaz_usb_fdt_check(tree, &usb));
			copy[j] ^= cpu_to_fdt32(1);
		}
		assert(!fdt_delprop(tree, node, properties[i]));
		assert(!topaz_usb_fdt_check(tree, &usb));
	}
	prepare_usb();
	assert(!fdt_setprop_string(tree, path(wrapper), "status", "disabled"));
	assert(!topaz_usb_fdt_check(tree, &usb));
	prepare_usb();
	assert(!fdt_setprop_u32(tree, path(core), "phys", 6));
	assert(!topaz_usb_fdt_check(tree, &usb));
	prepare_usb();
	assert(!fdt_setprop_u32(tree, 0, "qcom,board-id", 0x20022));
	assert(!topaz_usb_fdt_check(tree, &usb));
	assert(!strcmp(usb.error, "board identity"));
	/* interrupt-parent follows the DT inheritance rules. */
	prepare_usb();
	assert(!fdt_delprop(tree, path(core), "interrupt-parent"));
	assert(!fdt_setprop_u32(tree, 0, "interrupt-parent", 5));
	assert(topaz_usb_fdt_check(tree, &usb));
	assert(usb.gic == 5 && !usb.error);
	assert(!fdt_setprop_u32(tree, path(core), "interrupt-parent", 99));
	assert(!topaz_usb_fdt_check(tree, &usb));
	assert(!strcmp(usb.error, "GIC interrupt parent"));
	prepare_usb();
	assert(!fdt_setprop_u32(tree, path(core), "usb-phy", 6));
	assert(topaz_usb_fdt_check(tree, &usb));
	/* Resource identity is independent of clock order and node spelling. */
	{
		unsigned int clocks[] = { 2, 135, 2, 138, 2, 56, 2, 116, 2, 133 };
		unsigned int core_reg[] = { 0x4e00000, 0xcd00 };
		unsigned int phy_reg[] = { 0x1613000, 0x110 };

		prepare_usb();
		cells(path(wrapper), "clocks", clocks, 10);
		cells(path(core), "reg", core_reg, 2);
		cells(path("/soc/phy@1613000"), "reg", phy_reg, 2);
		assert(!fdt_set_name(tree, path(core), "usb-controller@4e00000"));
		assert(topaz_usb_fdt_check(tree, &usb));
		clocks[1] = clocks[3];
		cells(path(wrapper), "clocks", clocks, 10);
		assert(!topaz_usb_fdt_check(tree, &usb));
		assert(!strcmp(usb.error, "wrapper clocks"));
	}
	prepare_usb();
	node = fdt_add_subnode(tree, path(wrapper), "duplicate@4e00000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "snps,dwc3"));
	{
		unsigned int reg[] = { 0x4e00000, 0xe000 };

		cells(node, "reg", reg, 2);
	}
	assert(!topaz_usb_fdt_check(tree, &usb));
	puts("Topaz USB FDT binding tests passed");
}

static void prepare_keys(void)
{
	unsigned int reg[] = { 0x1c40000, 0x1100, 0x1e00000, 0x2000000,
		0x3e00000, 0x100000, 0x3f00000, 0xa0000, 0x1c0a000, 0x26000 };
	unsigned int irq[] = { 8, 86, 4 }, pmic_reg[] = { 0, 0 };
	unsigned int pon_irq[] = { 0, 8, 0, 3, 0, 8, 1, 3 }, gpio[] = { 10, 5, 1 };
	int node, parent;

	prepare_usb();
	node = fdt_add_subnode(tree, path("/soc"), "mpm");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,mpm-khaje"));
	assert(!fdt_setprop_u32(tree, node, "phandle", 8));
	assert(!fdt_setprop_u32(tree, node, "interrupt-parent", 5));
	node = fdt_add_subnode(tree, path("/soc"), "spmi@1c40000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,spmi-pmic-arb"));
	cells(node, "reg", reg, 10);
	cells(node, "interrupts-extended", irq, 3);
	assert(!fdt_setprop_u32(tree, node, "qcom,ee", 0));
	assert(!fdt_setprop_u32(tree, node, "qcom,channel", 0));
	assert(!fdt_setprop_u32(tree, node, "#interrupt-cells", 4));
	assert(!fdt_setprop_u32(tree, node, "phandle", 9));
	node = fdt_add_subnode(tree, node, "qcom,pm6125@0");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,spmi-pmic"));
	cells(node, "reg", pmic_reg, 2);
	assert(!fdt_setprop_u32(tree, node, "#address-cells", 1));
	assert(!fdt_setprop_u32(tree, node, "#size-cells", 0));
	parent = node;
	node = fdt_add_subnode(tree, parent, "qcom,power-on@800");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,qpnp-power-on"));
	assert(!fdt_setprop_u32(tree, node, "reg", 0x800));
	cells(node, "interrupts", pon_irq, 8);
	node = fdt_add_subnode(tree, node, "qcom,pon_1");
	assert(node >= 0);
	assert(!fdt_setprop_u32(tree, node, "linux,code", 116));
	node = fdt_add_subnode(tree, path("/soc/spmi@1c40000/qcom,pm6125@0/qcom,power-on@800"), "qcom,pon_2");
	assert(node >= 0);
	assert(!fdt_setprop_u32(tree, node, "linux,code", 114));
	node = fdt_add_subnode(tree, path("/soc/spmi@1c40000/qcom,pm6125@0"), "pinctrl@c000");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,pm6125-gpio"));
	assert(!fdt_setprop_u32(tree, node, "reg", 0xc000));
	assert(!fdt_setprop_u32(tree, node, "#gpio-cells", 2));
	assert(!fdt_setprop_u32(tree, node, "#interrupt-cells", 2));
	assert(!fdt_setprop_u32(tree, node, "phandle", 10));
	node = fdt_add_subnode(tree, path("/soc"), "gpio-keys");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "gpio-keys"));
	node = fdt_add_subnode(tree, node, "vol_up");
	assert(node >= 0);
	assert(!fdt_setprop_u32(tree, node, "linux,code", 115));
	cells(node, "gpios", gpio, 3);
}

static void key_tests(void)
{
	const char *targets[] = { "/soc/spmi@1c40000", "/soc/spmi@1c40000",
		"/soc/spmi@1c40000/qcom,pm6125@0",
		"/soc/spmi@1c40000/qcom,pm6125@0/qcom,power-on@800",
		"/soc/spmi@1c40000/qcom,pm6125@0/qcom,power-on@800/qcom,pon_1",
		"/soc/spmi@1c40000/qcom,pm6125@0/qcom,power-on@800/qcom,pon_2",
		"/soc/gpio-keys/vol_up" };
	const char *properties[] = { "reg", "interrupts-extended", "reg",
		"interrupts", "linux,code", "linux,code", "gpios" };
	struct topaz_keys_fdt keys;
	fdt32_t copy[10];
	const fdt32_t *value;
	unsigned int i, j;
	int node, length;

	assert(!topaz_keys_fdt_check(NULL, &keys));
	prepare_keys();
	assert(topaz_keys_fdt_check(tree, &keys));
	assert(!keys.pon_error && keys.gic == 5 && keys.spmi == 9 && keys.gpio == 10);
	{
		unsigned int irqs[] = { 0, 8, 0, 3, 0, 8, 1, 3, 0, 8, 5, 3 };

		cells(path(targets[3]), "interrupts", irqs, 12);
		assert(topaz_keys_fdt_check(tree, &keys) && !keys.pon_error);
		for (i = 0; i < 12; i++) {
			irqs[i] ^= 1;
			cells(path(targets[3]), "interrupts", irqs, 12);
			assert(topaz_keys_fdt_check(tree, &keys) && keys.pon_error);
			irqs[i] ^= 1;
		}
		cells(path(targets[3]), "interrupts", irqs, 11);
		assert(topaz_keys_fdt_check(tree, &keys) && keys.pon_error);
	}
	for (i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
		int pon_only = i >= 3 && i <= 5;

		prepare_keys();
		node = path(targets[i]);
		value = fdt_getprop(tree, node, properties[i], &length);
		assert(value && length > 0 && length <= (int)sizeof(copy));
		memcpy(copy, value, length);
		for (j = 0; j < (unsigned int)length / 4; j++) {
			copy[j] ^= cpu_to_fdt32(1);
			assert(!fdt_setprop(tree, node, properties[i], copy, length));
			assert(topaz_keys_fdt_check(tree, &keys) == pon_only);
			if (pon_only)
				assert(keys.pon_error && keys.gpio == 10);
			copy[j] ^= cpu_to_fdt32(1);
		}
		assert(!fdt_delprop(tree, node, properties[i]));
		assert(topaz_keys_fdt_check(tree, &keys) == pon_only);
		if (pon_only)
			assert(keys.pon_error && keys.gpio == 10);
	}
	prepare_keys();
	assert(!fdt_delprop(tree, path("/soc/mpm"), "interrupt-parent"));
	assert(!fdt_setprop_u32(tree, 0, "interrupt-parent", 5));
	assert(topaz_keys_fdt_check(tree, &keys));
	assert(keys.gic == 5 && !keys.error);
	assert(!fdt_setprop_u32(tree, path("/soc/mpm"), "interrupt-parent", 99));
	assert(!topaz_keys_fdt_check(tree, &keys));
	assert(!strcmp(keys.error, "MPM GIC parent"));
	/* Standard direct IRQ routing and renamed children retain their identity. */
	prepare_keys();
	{
		unsigned int irq[] = { 5, 0, 183, 4 };
		unsigned int pon_irqs[] = { 0, 8, 1, 3, 0, 8, 0, 3 };

		cells(path("/soc/spmi@1c40000"), "interrupts-extended", irq, 4);
		cells(path(targets[3]), "interrupts", pon_irqs, 8);
		assert(!fdt_setprop_u32(tree, path(targets[2]), "reg", 0));
		assert(!fdt_set_name(tree, path(targets[4]), "power-key"));
		assert(!fdt_set_name(tree, path(targets[5]), "reset-key"));
		assert(!fdt_set_name(tree, path(targets[3]), "pon@800"));
		assert(!fdt_set_name(tree, path(targets[2]), "pmic@0"));
		assert(!fdt_set_name(tree, path(targets[6]), "volume-up"));
		assert(topaz_keys_fdt_check(tree, &keys));
		assert(!keys.pon_error && keys.gic == 5 && keys.spmi == 9 && keys.gpio == 10);
		irq[2] = 182;
		cells(path("/soc/spmi@1c40000"), "interrupts-extended", irq, 4);
		assert(!topaz_keys_fdt_check(tree, &keys));
		assert(!strcmp(keys.error, "SPMI interrupt route"));
	}
	prepare_keys();
	node = fdt_add_subnode(tree, path(targets[3]), "duplicate-key");
	assert(node >= 0);
	assert(!fdt_setprop_u32(tree, node, "linux,code", 116));
	assert(topaz_keys_fdt_check(tree, &keys));
	assert(!strcmp(keys.pon_error, "power/resin key codes"));
	prepare_keys();
	assert(!fdt_del_node(tree, path(targets[3])));
	assert(topaz_keys_fdt_check(tree, &keys));
	assert(!strcmp(keys.pon_error, "PON missing or ambiguous at 0x800"));
	assert(keys.node[TOPAZ_KEY_BUTTONS] == path("/soc/gpio-keys"));
	assert(!fdt_setprop_u32(tree, path(targets[2]), "#size-cells", 1));
	assert(!topaz_keys_fdt_check(tree, &keys));
	prepare_keys();
	assert(!fdt_setprop_u32(tree, path(targets[3]), "interrupt-parent", 5));
	assert(topaz_keys_fdt_check(tree, &keys));
	assert(!strcmp(keys.pon_error, "PON interrupt parent"));
	prepare_keys();
	assert(!fdt_setprop_string(tree, path(targets[3]), "compatible", "other,pon"));
	assert(!topaz_keys_fdt_check(tree, &keys));
	assert(!strcmp(keys.error, "PON compatible"));
	/* Native PM6125 puts IRQs on the individual key devices. Never mix formats. */
	{
		unsigned int irq[] = { 0, 8, 0, 3 };

		prepare_keys();
		assert(!fdt_setprop_string(tree, path(targets[3]), "compatible",
					   "qcom,pm8998-pon"));
		assert(!fdt_setprop_string(tree, path(targets[4]), "compatible",
					   "qcom,pm8941-pwrkey"));
		assert(!fdt_setprop_string(tree, path(targets[5]), "compatible",
					   "qcom,pm8941-resin"));
		cells(path(targets[4]), "interrupts", irq, 4);
		irq[2] = 1;
		cells(path(targets[5]), "interrupts", irq, 4);
		assert(!topaz_keys_fdt_check(tree, &keys));
		assert(!strcmp(keys.error, "PON child interrupts"));
		assert(!fdt_delprop(tree, path(targets[3]), "interrupts"));
		assert(topaz_keys_fdt_check(tree, &keys) && !keys.pon_error);
		assert(keys.node[TOPAZ_KEY_RESIN] == path(targets[5]));
		irq[2] = 0;
		cells(path(targets[5]), "interrupts", irq, 4);
		assert(!topaz_keys_fdt_check(tree, &keys));
	}
	puts("Topaz key FDT binding tests passed");
}

static int provider(const char *name, const char *type, int phandle)
{
	int node = fdt_add_subnode(tree, path("/soc"), name);

	assert(node >= 0);
	assert(!fdt_setprop_u32(tree, node, "phandle", phandle));
	assert(!fdt_setprop_string(tree, node, "compatible", type));
	return node;
}

static void panel_vddio_tests(void)
{
	static unsigned char dtbo[2048] __attribute__((aligned(8)));
	int n, ldo;

	assert(!fdt_create_empty_tree(dtbo, sizeof(dtbo)));
	n = fdt_add_subnode(dtbo, 0, "regulators");
	assert(n >= 0);
	assert(!fdt_setprop_string(dtbo, n, "compatible", "qcom,rpm-pm6125-regulators"));
	ldo = fdt_add_subnode(dtbo, n, "l9");
	assert(ldo >= 0);
	assert(!fdt_setprop_string(dtbo, ldo, "status", "disabled"));
	assert(!fdt_setprop_u32(dtbo, ldo, "regulator-min-microvolt", 1800000));
	assert(!fdt_setprop_u32(dtbo, ldo, "regulator-max-microvolt", 1800000));
	assert(!fdt_setprop_u32(dtbo, ldo, "regulator-system-load", 62000));
	assert(!topaz_enable_panel_vddio(dtbo, tree));

	n = provider("qcom,dsi-display-primary", "qcom,dsi-display", 51);
	assert(!fdt_setprop_u32(tree, n, "vddio-supply", 44));
	assert(!fdt_setprop_u32(tree, n, "qcom,dsi-default-panel", 52));
	n = provider("panel", "qcom,mdss-dsi-panel", 52);
	assert(!fdt_setprop_u32(tree, n, "qcom,panel-supply-entries", 53));
	n = provider("dsi_panel_pwr_supply_no_labibb", "test,supplies", 53);
	n = fdt_add_subnode(tree, n, "qcom,panel-supply-entry@0");
	assert(n >= 0);
	assert(!fdt_setprop_string(tree, n, "qcom,supply-name", "vddio"));
	assert(!fdt_setprop_u32(tree, n, "qcom,supply-min-voltage", 1800000));
	assert(!fdt_setprop_u32(tree, n, "qcom,supply-max-voltage", 1800000));
	assert(!fdt_setprop_u32(tree, n, "qcom,supply-enable-load", 61000));
	assert(!topaz_enable_panel_vddio(dtbo, tree));
	assert(!fdt_setprop_u32(tree, n, "qcom,supply-enable-load", 62000));
	assert(topaz_panel_vddio(tree));
	n = path("/soc/qcom,dsi-display-primary");
	assert(!fdt_setprop_u32(tree, n, "vddio-supply", 41));
	assert(!topaz_enable_panel_vddio(dtbo, tree));
	assert(topaz_scanout_check(tree));
	assert(!fdt_setprop_u32(tree, n, "vddio-supply", 44));
	assert(!fdt_setprop_u32(dtbo, ldo, "regulator-max-microvolt", 1900000));
	assert(!topaz_enable_panel_vddio(dtbo, tree));
	assert(!topaz_input_available(dtbo, ldo));
	assert(!fdt_setprop_u32(dtbo, ldo, "regulator-max-microvolt", 1800000));
	assert(topaz_enable_panel_vddio(dtbo, tree));
	assert(topaz_input_available(dtbo, ldo));
	assert(!topaz_enable_panel_vddio(dtbo, tree));
	puts("Topaz panel VDDIO binding tests passed");
}

static void scanout_usb_tests(void)
{
	static const struct {
		const char *name, *supply;
		unsigned int id, min, max, initial;
	} rails[] = {
		{ "ldo4", "vdd-supply", 4, 720000, 1050000, 880000 },
		{ "ldo12", "vdda18-supply", 12, 1620000, 1980000, 1800000 },
		{ "ldo15", "vdda33-supply", 15, 2700000, 3544000, 3080000 },
		{ "ldo18", NULL, 18, 1100000, 1300000, 1232000 },
		{ "ldo9", NULL, 9, 1504000, 2000000, 1800000 },
	};
	const char names[] = "usb-ddr\0usb-ipa\0ddr-usb";
	const char *wrapper = "/soc/usb@4e00000";
	struct topaz_usb_fdt usb;
	unsigned int i;
	int n;

	prepare_usb();
	assert(topaz_usb_fdt_check(tree, &usb));
	assert(!topaz_usb_storage_check(tree, &usb));
	provider("rpm", "qcom,rpmcc-khaje", 20);
	provider("snoc", "qcom,bengal-system_noc", 21);
	provider("bimc", "qcom,bengal-bimc", 22);
	provider("cnoc", "qcom,bengal-config_noc", 23);
	provider("apps-smmu@0xc600000", "qcom,qsmmu-v500", 24);
	for (i = 0; i < sizeof(rails) / sizeof(*rails); i++) {
		n = provider(rails[i].name, "qcom,rpm-smd-regulator-resource", 30 + i);
		assert(!fdt_setprop_string(tree, n, "qcom,resource-name", "ldoa"));
		assert(!fdt_setprop_u32(tree, n, "qcom,resource-id", rails[i].id));
		n = fdt_add_subnode(tree, n, "regulator");
		assert(n >= 0);
		assert(!fdt_setprop_string(tree, n, "compatible", "qcom,rpm-smd-regulator"));
		assert(!fdt_setprop_u32(tree, n, "phandle", 40 + i));
		assert(!fdt_setprop_u32(tree, n, "qcom,set", 3));
		assert(!fdt_setprop_u32(tree, n, "regulator-min-microvolt", rails[i].min));
		assert(!fdt_setprop_u32(tree, n, "regulator-max-microvolt", rails[i].max));
		assert(!fdt_setprop_u32(tree, n, "qcom,init-voltage", rails[i].initial));
		if (rails[i].supply)
			assert(!fdt_setprop_u32(tree, path("/soc/phy@1613000"), rails[i].supply, 40 + i));
	}
	n = provider("interconnect@1", "qcom,bengal-mmrt_virt", 25);
	assert(!fdt_setprop_u32(tree, n, "#interconnect-cells", 1));
	assert(!fdt_setprop_u32(tree, n, "qcom,util-factor", 139));
	cells(n, "clocks", (unsigned int[]){ 20, 108, 20, 109 }, 4);
	n = provider("qcom,mdss_dsi_phy0@5e94400", "qcom,dsi-phy", 26);
	assert(!fdt_setprop_u32(tree, n, "vdda-0p9-supply", 40));
	n = provider("qcom,mdss_dsi_ctrl0@5e94000", "qcom,dsi-ctrl", 27);
	assert(!fdt_setprop_u32(tree, n, "vdda-1p2-supply", 43));
	n = provider("qcom,mdss_mdp", "qcom,sde-kms", 28);
	cells(n, "interconnects", (unsigned int[]){ 25, 14, 22, 512, 22, 0, 23, 530 }, 8);
	assert(!topaz_scanout_check(tree));
	cells(n, "qcom,sde-ib-bw-vote", (unsigned int[]){ 2400000, 0, 1600000 }, 3);
	assert(topaz_scanout_check(tree));
	panel_vddio_tests();
	n = path(wrapper);
	cells(n, "interconnects", (unsigned int[]){ 21, 28, 22, 512, 21, 28, 23, 536,
						    22, 0, 23, 558 }, 12);
	assert(!fdt_setprop(tree, n, "interconnect-names", names, sizeof(names)));
	n = path("/soc/usb@4e00000/dwc3@4e00000");
	cells(n, "iommus", (unsigned int[]){ 24, 0x100, 0 }, 3);
	assert(topaz_usb_fdt_check(tree, &usb));
	assert(!topaz_usb_storage_check(tree, &usb));
	cells(n, "iommus", (unsigned int[]){ 24, 0x120, 0 }, 3);
	assert(topaz_usb_storage_check(tree, &usb));
	/* The DSI and USB PHY share L4. A changed voltage invalidates both. */
	n = path("/soc/ldo4/regulator");
	assert(!fdt_setprop_u32(tree, n, "qcom,init-voltage", 720000));
	assert(!topaz_scanout_check(tree));
	assert(!topaz_usb_storage_check(tree, &usb));
	puts("Topaz display and USB supplier binding tests passed");
}

static void smmu_handoff_tests(void)
{
	struct topaz_smmu_plan plan = { .scratch = -1 };
	unsigned int banks = TOPAZ_APPS_BANKS;
	unsigned int hardware, firmware, limited;

	/* ID registers, firmware and the port's register window all bound
	 * accesses. A larger or absent firmware override cannot expand it.
	 */
	for (hardware = 0; hardware <= 256; hardware++) {
		for (firmware = 0; firmware <= 256; firmware++) {
			limited = topaz_smmu_limit(hardware, TOPAZ_APPS_GROUPS, firmware);
			assert(limited <= hardware && limited <= firmware);
			assert(limited <= TOPAZ_APPS_GROUPS);
			assert(!!limited == (!!hardware && !!firmware));
		}
	}
	assert(topaz_smmu_limit(128, TOPAZ_APPS_GROUPS, ~0U) == TOPAZ_APPS_GROUPS);
	assert(topaz_smmu_limit(64, TOPAZ_APPS_BANKS, 32) == 32);
	assert(topaz_smmu_limit(128, TOPAZ_GPU_GROUPS, 128) == TOPAZ_GPU_GROUPS);
	assert(topaz_smmu_limit(64, TOPAZ_GPU_BANKS, 4) == 4);

	/* UFS, USB, secure SDE and an untranslated display stay with Linux. */
	assert(!topaz_smmu_record(&plan, 0, 1, 1, 0x100, 0, 0, banks));
	assert(!topaz_smmu_record(&plan, 1, 1, 1, 0x120, 0, 1, banks));
	assert(!topaz_smmu_record(&plan, 2, 1, 1, 0x421, 2, 2, banks));
	assert(!topaz_smmu_record(&plan, 3, 1, 0, 0x420, 2, 3, banks));
	assert(!plan.streams && !plan.banks && plan.scratch == -1);
	assert(!topaz_smmu_record(&plan, 4, 0, 1, 0x420, 2, 4, banks));
	assert(!topaz_smmu_record(&plan, 49, 1, 1, 0x420, 2, 47, banks));
	assert(plan.scratch == 4 && plan.streams == (1ULL << 49));
	assert(plan.banks == (1ULL << 47));
	assert(topaz_smmu_free_bank(&plan, 0, banks) == 46);
	assert(topaz_smmu_free_bank(&plan, 47, banks) == -ENOSPC);
	assert(topaz_smmu_record(&plan, 5, 1, 1, 0x420, 3, 5, banks) == -EINVAL);
	assert(topaz_smmu_record(&plan, 6, 1, 1, 0x420, 2, banks, banks) == -EINVAL);
	assert(topaz_smmu_record(&plan, 50, 0, 0, 0, 0, 0, banks) == -EINVAL);
	assert(topaz_smmu_record(&plan, 7, 1, 1, 0x420, 2, 0, banks + 1) == -EINVAL);
	assert(plan.scratch == 4 && plan.banks == (1ULL << 47));

	plan = (struct topaz_smmu_plan){ .scratch = -1 };
	assert(!topaz_smmu_record(&plan, 0, 1, 1, 0x420, 0, 0, banks));
	assert(!topaz_smmu_record(&plan, 1, 1, 1, 0x422, 0, 1, banks));
	assert(plan.streams == 3 && plan.banks == 3 && plan.scratch == -1);
}

static void storage_log_tests(void)
{
	assert(!topaz_storage_log_match(NULL));
	assert(!topaz_storage_log_match(""));
	assert(topaz_storage_log_match("ufs-qcom 4804000.ufshc: error -517: supplier unavailable"));
	assert(topaz_storage_log_match("phy-qcom-qmp-ufs 4807000.ufsphy_mem: Failed to init"));
	assert(topaz_storage_log_match("arm-smmu c600000.apps-smmu: failed to probe"));
	assert(topaz_storage_log_match("platform soc:rpm-glink: deferred probe pending"));
	assert(!topaz_storage_log_match("ORCA UFS err | soc:rpm-glink: failed to probe"));
	assert(!topaz_storage_log_match("dwc3 4e00000.dwc3: unknown endpoint event 0"));
	assert(!topaz_storage_log_match("ufs-qcom 4804000.ufshc: registered successfully"));
	assert(!topaz_storage_log_match("unrelated device: failed"));
	puts("Topaz UFS diagnostic log selection tests passed");
}

static void storage_tests(void)
{
	static const struct {
		const char *name, *compatible;
		unsigned int phandle, reg[2], clock;
	} bus[] = {
		{ "interconnect@1880000", "qcom,bengal-system_noc", 21, { 0x1880000, 0x5f080 }, 4 },
		{ "interconnect@1900000", "qcom,bengal-config_noc", 23, { 0x1900000, 0x6200 }, 28 },
		{ "interconnect@4480000", "qcom,bengal-bimc", 22, { 0x4480000, 0x80000 }, 6 },
	};
	const unsigned int reg[] = { 0xc600000, 0x80000, 0xc782000, 0x20 };
	const unsigned int handoff[] = { 0x420, 2 }, route[] = { 22, 0, 21, 572 };
	static const char names[] = "bus\0bus_a";
	fdt32_t irq[65 * 3] = {};
	unsigned int i;
	int n, resource;

	prepare();
	provider("rpm", "qcom,rpmcc-khaje", 20);
	for (i = 0; i < 3; i++) {
		unsigned int clk[] = { 20, bus[i].clock, 20, bus[i].clock + 1, 2, 56, 2, 116 };

		n = provider(bus[i].name, bus[i].compatible, bus[i].phandle);
		cells(n, "reg", bus[i].reg, 2);
		cells(n, "clocks", clk, i ? 4 : 8);
		assert(!fdt_setprop(tree, n, "clock-names", names, sizeof(names)));
		assert(!fdt_setprop(tree, n, "qcom,keepalive", NULL, 0));
		assert(!fdt_setprop_u32(tree, n, "#interconnect-cells", 1));
	}
	n = path("/soc/interconnect@4480000");
	assert(!topaz_storage_nocs(tree, &wiring));
	assert(!fdt_setprop_u32(tree, n, "qcom,util-factor", 153));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_storage_nocs(tree, &wiring));
	assert(!fdt_delprop(tree, n, "qcom,keepalive"));
	assert(!topaz_storage_nocs(tree, &wiring));

	n = provider("qcom,smmu_sde_unsec_cb", "qcom,smmu_sde_unsec", 28);
	cells(n, "iommus", (unsigned int[]){ 24, 0x420, 2 }, 3);
	n = provider("apps-smmu@0xc600000", "qcom,qsmmu-v500", 24);
	cells(n, "reg", reg, 4);
	cells(n, "interconnects", route, 4);
	cells(n, "qcom,handoff-smrs", handoff, 2);
	assert(!fdt_setprop_u32(tree, n, "qcom,num-smr-override", TOPAZ_APPS_GROUPS));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-context-banks-override", TOPAZ_APPS_BANKS));
	assert(!fdt_setprop_u32(tree, n, "interrupt-parent", 5));
	assert(!fdt_setprop_u32(tree, n, "#global-interrupts", 1));
	for (i = 0; i < 65; i++) {
		irq[3 * i + 1] = cpu_to_fdt32(i ? 87 + i : 81);
		irq[3 * i + 2] = cpu_to_fdt32(4);
	}
	assert(!fdt_setprop(tree, n, "interrupts", irq, sizeof(irq)));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!strcmp(topaz_storage_smmu_error(tree, 6), "SMMU resources"));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-smr-override", 0));
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU stream count"));
	assert(!fdt_setprop(tree, n, "qcom,num-smr-override", NULL, 0));
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU stream count"));
	cells(n, "qcom,num-smr-override", (unsigned int[]){ 50, 48 }, 2);
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU stream count"));
	assert(!fdt_delprop(tree, n, "qcom,num-smr-override"));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-smr-override", TOPAZ_APPS_GROUPS + 1));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-smr-override", TOPAZ_APPS_GROUPS - 1));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-smr-override", TOPAZ_APPS_GROUPS));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-context-banks-override", 0));
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU bank count"));
	assert(!fdt_setprop(tree, n, "qcom,num-context-banks-override", NULL, 0));
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU bank count"));
	cells(n, "qcom,num-context-banks-override", (unsigned int[]){ 48, 50 }, 2);
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU bank count"));
	assert(!fdt_delprop(tree, n, "qcom,num-context-banks-override"));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-context-banks-override", TOPAZ_APPS_BANKS - 1));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-context-banks-override", TOPAZ_APPS_BANKS + 1));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!fdt_setprop_u32(tree, n, "qcom,num-context-banks-override", TOPAZ_APPS_BANKS));
	assert(!fdt_delprop(tree, n, "qcom,handoff-smrs"));
	assert(!topaz_storage_smmu_error(tree, 5));
	assert(!fdt_setprop(tree, n, "qcom,handoff-smrs", NULL, 0));
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU display handoff"));
	cells(n, "qcom,handoff-smrs", (unsigned int[]){ 0x100, 0 }, 2);
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU display handoff"));
	cells(n, "qcom,handoff-smrs", handoff, 2);
	cells(path("/soc/qcom,smmu_sde_unsec_cb"), "iommus", (unsigned int[]){ 24, 0x100, 0 }, 3);
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SDE stream 0x420"));
	cells(path("/soc/qcom,smmu_sde_unsec_cb"), "iommus", (unsigned int[]){ 24, 0x420, 2 }, 3);
	assert(!topaz_storage_smmu_error(tree, 5));
	irq[193] = cpu_to_fdt32(152);
	assert(!fdt_setprop(tree, n, "interrupts", irq, sizeof(irq)));
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU IRQ map"));
	assert(!fdt_setprop(tree, n, "interrupts", irq, sizeof(irq) - 12));
	assert(!strcmp(topaz_storage_smmu_error(tree, 5), "SMMU IRQ count"));

	resource = provider("resource", "qcom,rpm-smd-regulator-resource", 25);
	assert(!fdt_setprop_string(tree, resource, "qcom,resource-name", "ldoa"));
	assert(!fdt_setprop_u32(tree, resource, "qcom,resource-id", 24));
	n = fdt_add_subnode(tree, resource, "l24");
	assert(n >= 0);
	assert(!fdt_setprop_u32(tree, n, "phandle", 26));
	assert(!fdt_setprop_string(tree, n, "compatible", "qcom,rpm-smd-regulator"));
	assert(!fdt_setprop_u32(tree, n, "qcom,set", 3));
	assert(!fdt_setprop_u32(tree, n, "regulator-min-microvolt", 2700000));
	assert(!fdt_setprop_u32(tree, n, "regulator-max-microvolt", 3544000));
	n = provider("ufs", "qcom,ufshc", 27);
	assert(!fdt_setprop_u32(tree, n, "vcc-supply", 26));
	assert(!topaz_storage_ldo(tree, n, "vcc-supply", 24, 2700000, 3544000, 2960000));
	assert(!fdt_setprop_u32(tree, path("/soc/resource/l24"), "qcom,init-voltage", 2960000));
	n = path("/soc/ufs");
	assert(topaz_storage_ldo(tree, n, "vcc-supply", 24, 2700000, 3544000, 2960000));
	assert(!topaz_storage_ldo(tree, n, "vcc-supply", 11, 2700000, 3544000, 2960000));
	assert(!topaz_storage_ldo(tree, n, "vcc-supply", 24, 2700000, 3544001, 2960000));
	assert(!topaz_storage_ldo(tree, n, "vcc-supply", 24, 2700000, 3544000, 2700000));

	assert(!fdt_create_empty_tree(tree, sizeof(tree)));
	assert(fdt_add_subnode(tree, 0, "__symbols__") >= 0);
	n = fdt_add_subnode(tree, 0, "clock-controller");
	assert(n >= 0);
	assert(!fdt_setprop_string(tree, n, "compatible", "qcom,rpmcc-sm6225"));
	assert(!fdt_setprop_u32(tree, n, "clocks", 0));
	assert(!topaz_storage_overlay(tree, sizeof(tree), 3, 50, 22));
	n = fdt_add_subnode(tree, 0, "boot-display-bandwidth");
	assert(n >= 0);
	assert(!fdt_setprop_string(tree, n, "compatible", "xiaomi,topaz-abl-scanout"));
	cells(n, "interconnects", (unsigned int[]){ 0, 14, 0, 512 }, 4);
	assert(!topaz_storage_overlay(tree, sizeof(tree), 0, 50, 22));
	assert(!topaz_storage_overlay(tree, sizeof(tree), 3, 0, 22));
	assert(!topaz_storage_overlay(tree, sizeof(tree), 3, 50, 0));
	assert(!topaz_storage_overlay(tree, sizeof(tree) - 1, 3, 50, 22));
	assert(topaz_storage_overlay(tree, sizeof(tree), 3, 50, 22));
	assert(topaz_fdt_u32(tree, path("/clock-controller"), "clocks", 3));
	assert(topaz_input_cells(tree, n, "interconnects", (unsigned int[]){ 50, 14, 22, 512 }, 4));
	assert(fdt_path_offset(tree, "/__symbols__") == -FDT_ERR_NOTFOUND);
	assert(!topaz_storage_overlay(tree, sizeof(tree), 4, 50, 22));
	puts("Topaz UFS supplier binding tests passed");
}

static void ufs_tests(void)
{
	static const char path_names[] = "ufs-ddr\0cpu-ufs";
	static const char * const rails[] = { "pm6125_l4", "pm6125_l11", "pm6125_l18",
		"pm6125_l24" };
	static const char * const host_paths[] = { "reg", "interrupts", "phys", "reset-gpios",
		"iommus",
		"interconnects", "clocks", "vcc-supply", "vccq2-supply", "limit-rx-hs-gear" };
	static const char * const phy_paths[] = { "reg", "resets", "clocks",
		"vdda-phy-supply", "vdda-pll-supply" };
	const unsigned int phy_reg[] = { 0x4807000, 0xe00 }, reset[] = { 30, 0 };
	const unsigned int phy_clk[] = {
		20, 0, 2, 123, 2, 117, 2, 126, 2, 128, 2, 130, 2, 125, 2, 127, 2, 129,
	};
	const unsigned int host_reg[] = { 0x4804000, 0x3000, 0x4810000, 0x8000 };
	const unsigned int clk[] = {
		2, 119, 2, 115, 2, 118, 2, 131, 2, 121, 20, 0, 2, 129, 2, 125, 2, 127,
	};
	const unsigned int paths[] = { 21, 29, 22, 512, 22, 0, 23, 574 };
	const unsigned int smmu[] = { 24, 0x100, 0 }, gpio[] = { 1, 113, 1 }, irq[] = { 0, 356, 4 };
	struct topaz_ufs_fdt result = {};
	int n, len;
	unsigned int i, j;

	prepare();
	assert(topaz_ufs_check(tree, &wiring, &result));
	provider("rpm", "qcom,rpmcc-khaje", 20);
	provider("snoc", "qcom,bengal-system_noc", 21);
	provider("bimc", "qcom,bengal-bimc", 22);
	provider("cnoc", "qcom,bengal-config_noc", 23);
	n = provider("apps-smmu@0xc600000", "qcom,qsmmu-v500", 24);
	assert(!fdt_setprop_u32(tree, n, "#iommu-cells", 2));
	for (i = 0; i < 4; i++) {
		n = provider(rails[i], "test-rail", 25 + i);
		assert(!fdt_setprop_string(tree, n, "regulator-name", rails[i]));
	}
	n = provider("ufsphy@4807000", "qcom,ufs-phy-qmp-v4-khaje", 31);
	cells(n, "reg", phy_reg, 2);
	cells(n, "resets", reset, 2);
	cells(n, "clocks", phy_clk, 18);
	assert(!fdt_setprop_u32(tree, n, "#phy-cells", 0));
	assert(!fdt_setprop_u32(tree, n, "vdda-phy-supply", 25));
	assert(!fdt_setprop_u32(tree, n, "vdda-pll-supply", 27));
	assert(!fdt_setprop_u32(tree, n, "lanes-per-direction", 2));
	n = provider("ufshc@4804000", "qcom,ufshc", 30);
	cells(n, "reg", host_reg, 4);
	cells(n, "clocks", clk, 18);
	cells(n, "interrupts", irq, 3);
	cells(n, "reset-gpios", gpio, 3);
	cells(n, "interconnects", paths, 8);
	cells(n, "iommus", smmu, 3);
	assert(!fdt_setprop(tree, n, "interconnect-names", path_names, sizeof(path_names)));
	assert(!fdt_setprop_string(tree, n, "phy-names", "ufsphy"));
	assert(!fdt_setprop_u32(tree, n, "phys", 31));
	assert(!fdt_setprop_u32(tree, n, "#reset-cells", 1));
	assert(!fdt_setprop_u32(tree, n, "vcc-supply", 28));
	assert(!fdt_setprop_u32(tree, n, "vccq2-supply", 26));
	assert(!fdt_setprop_u32(tree, n, "lanes-per-direction", 2));
	assert(!fdt_setprop_u32(tree, n, "limit-rx-hs-gear", 3));
	assert(!fdt_setprop_u32(tree, n, "limit-tx-hs-gear", 3));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(!topaz_ufs_check(tree, &wiring, &result));
	assert(!fdt_setprop_string(tree, n, "phy-names", "badphy"));
	assert(topaz_ufs_check(tree, &wiring, &result));
	assert(!fdt_setprop_string(tree, n, "phy-names", "ufsphy"));
	assert(!fdt_setprop(tree, n, "interconnect-names", "cpu-ufs\0ufs-ddr", sizeof(path_names)));
	assert(topaz_ufs_check(tree, &wiring, &result));
	assert(!fdt_setprop(tree, n, "interconnect-names", path_names, sizeof(path_names)));
	assert(!topaz_ufs_check(tree, &wiring, &result));
	assert(result.host == n && result.phy_id == 31);
	for (i = 0; i < 15; i++) {
		const char *key = i < 10 ? host_paths[i] : phy_paths[i - 10];
		fdt32_t *prop = fdt_getprop_w(tree, i < 10 ? result.host : result.phy, key, &len);

		assert(prop && len > 0);
		for (j = 0; j < (unsigned int)len / 4; j++) {
			prop[j] ^= cpu_to_fdt32(1);
			assert(topaz_ufs_check(tree, &wiring, &result));
			prop[j] ^= cpu_to_fdt32(1);
		}
	}
	assert(!topaz_ufs_check(tree, &wiring, &result));
	assert(!fdt_setprop_string(tree, path("/soc/pm6125_l11"), "status", "disabled"));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_ufs_check(tree, &wiring, &result));
	puts("Topaz UFS binding tests passed");
}

static void cpu_tests(void)
{
	const unsigned int reg[] = { 0xf521000, 0x1000, 0xf523000, 0x1000 };
	const unsigned int clocks[] = { 50, 0, 2, 162 };
	struct topaz_cpu_fdt cpu = {};
	unsigned int i;
	int n, cpus;
	char name[32];

	prepare();
	provider("rpmcc", "qcom,rpmcc-khaje", 50);
	n = provider("qcom,cpufreq-hw", "qcom,cpufreq-hw", 51);
	cells(n, "reg", reg, 4);
	cells(n, "clocks", clocks, 4);
	assert(!fdt_setprop(tree, n, "clock-names", "xo\0alternate", sizeof("xo\0alternate")));
	assert(!fdt_setprop_u32(tree, n, "#freq-domain-cells", 2));
	cpus = fdt_add_subnode(tree, 0, "cpus");
	assert(cpus >= 0);
	for (i = 0; i < 8; i++) {
		unsigned int mpidr[] = { 0, i < 4 ? i : 0x100 + i - 4 };
		unsigned int domain[] = { 51, i / 4, 7 };

		snprintf(name, sizeof(name), "cpu@%x", mpidr[1]);
		n = fdt_add_subnode(tree, path("/cpus"), name);
		assert(n >= 0);
		assert(!fdt_setprop_string(tree, n, "device_type", "cpu"));
		cells(n, "reg", mpidr, 2);
		cells(n, "qcom,freq-domain", domain, 3);
	}
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(!topaz_cpu_check(tree, &wiring, &cpu));
	{
		const char *properties[] = { "reg", "clocks" };
		unsigned int p, j;
		int length;

		for (p = 0; p < 2; p++) {
			fdt32_t *value = fdt_getprop_w(tree, cpu.controller, properties[p], &length);

			assert(value && length == 16);
			for (j = 0; j < 4; j++) {
				value[j] ^= cpu_to_fdt32(1);
				assert(topaz_cpu_check(tree, &wiring, &cpu));
				value[j] ^= cpu_to_fdt32(1);
			}
		}
	}
	for (i = 0; i < 8; i++) {
		fdt32_t *domain = fdt_getprop_w(tree, cpu.cpu[i], "qcom,freq-domain", NULL);

		assert(domain);
		domain[1] ^= cpu_to_fdt32(1);
		assert(topaz_cpu_check(tree, &wiring, &cpu));
		domain[1] ^= cpu_to_fdt32(1);
	}
	assert(!fdt_setprop_u32(tree, cpu.controller, "#freq-domain-cells", 1));
	assert(topaz_cpu_check(tree, &wiring, &cpu));
	puts("Topaz CPUFreq firmware topology validation passed");
}

static void prepare_pmic(void)
{
	const char *pmic = "/soc/spmi@1c40000/qcom,pm6125@0";
	unsigned int irq[] = { 0, 0x31, 0, 1 };
	int node;

	prepare_keys();
	node = fdt_add_subnode(tree, path(pmic), "vadc@3100");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,spmi-adc5"));
	assert(!fdt_setprop_u32(tree, node, "reg", 0x3100));
	assert(!fdt_setprop_u32(tree, node, "#address-cells", 1));
	assert(!fdt_setprop_u32(tree, node, "#size-cells", 0));
	assert(!fdt_setprop_u32(tree, node, "#io-channel-cells", 1));
	assert(!fdt_setprop_u32(tree, node, "phandle", 61));
	cells(node, "interrupts", irq, 4);
	node = fdt_add_subnode(tree, node, "die_temp");
	assert(node >= 0);
	assert(!fdt_setprop_u32(tree, node, "reg", TOPAZ_PMIC_DIE_TEMP));
	cells(node, "qcom,pre-scaling", (unsigned int[]){ 1, 1 }, 2);
	node = fdt_add_subnode(tree, path(pmic), "qcom,temp-alarm@2400");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,spmi-temp-alarm"));
	assert(!fdt_setprop_u32(tree, node, "reg", 0x2400));
	assert(!fdt_setprop_u32(tree, node, "#thermal-sensor-cells", 0));
	irq[1] = 0x24;
	irq[3] = 3;
	cells(node, "interrupts", irq, 4);
}

static void pmic_tests(void)
{
	const char *adc = "/soc/spmi@1c40000/qcom,pm6125@0/vadc@3100";
	const char *thermal = "/soc/spmi@1c40000/qcom,pm6125@0/qcom,temp-alarm@2400";
	const char *die = "/soc/spmi@1c40000/qcom,pm6125@0/vadc@3100/die_temp";
	const char *targets[] = { adc, adc, adc, adc, adc, die, die, thermal, thermal, thermal };
	const char *properties[] = { "reg", "interrupts", "#address-cells", "#size-cells",
		"#io-channel-cells", "reg", "qcom,pre-scaling", "reg",
		"interrupts", "#thermal-sensor-cells" };
	struct topaz_pmic_fdt pmic = {};
	fdt32_t copy[4];
	const fdt32_t *value;
	unsigned int i, j;
	int node, length;

	assert(topaz_pmic_check(NULL, &pmic));
	prepare_pmic();
	assert(!topaz_pmic_check(tree, &pmic));
	assert(pmic.adc == path(adc) && pmic.thermal == path(thermal));
	assert(pmic.adc_id == 61 && pmic.spmi == 9);
	for (i = 0; i < sizeof(targets) / sizeof(*targets); i++) {
		prepare_pmic();
		node = path(targets[i]);
		value = fdt_getprop(tree, node, properties[i], &length);
		assert(value && length > 0 && length <= (int)sizeof(copy));
		memcpy(copy, value, length);
		for (j = 0; j < (unsigned int)length / 4; j++) {
			copy[j] ^= cpu_to_fdt32(1);
			assert(!fdt_setprop(tree, node, properties[i], copy, length));
			assert(topaz_pmic_check(tree, &pmic));
			copy[j] ^= cpu_to_fdt32(1);
		}
		assert(!fdt_delprop(tree, node, properties[i]));
		assert(topaz_pmic_check(tree, &pmic));
	}
	prepare_pmic();
	assert(!fdt_setprop_u32(tree, path(adc), "phandle", 60));
	assert(!topaz_pmic_check(tree, &pmic) && pmic.adc_id == 60);
	assert(!fdt_setprop_u32(tree, path(adc), "phandle", 0));
	assert(topaz_pmic_check(tree, &pmic));
	assert(!fdt_delprop(tree, path(adc), "phandle"));
	assert(topaz_pmic_check(tree, &pmic));
	prepare_pmic();
	assert(!fdt_setprop_u32(tree, path(adc), "interrupt-parent", 9));
	assert(!fdt_setprop_u32(tree, path(thermal), "interrupt-parent", 9));
	cells(path(thermal), "io-channels", (unsigned int[]){ 61, 6 }, 2);
	assert(!fdt_setprop_string(tree, path(thermal), "io-channel-names", "thermal"));
	assert(!topaz_pmic_check(tree, &pmic));
	/* The normalized upstream alarm uses a rising edge. */
	cells(path(thermal), "interrupts", (unsigned int[]){ 0, 0x24, 0, 1 }, 4);
	assert(!topaz_pmic_check(tree, &pmic));
	cells(path(thermal), "io-channels", (unsigned int[]){ 61, 1 }, 2);
	assert(topaz_pmic_check(tree, &pmic));
	cells(path(thermal), "io-channels", (unsigned int[]){ 60, 6 }, 2);
	assert(topaz_pmic_check(tree, &pmic));
	assert(!fdt_setprop(tree, path(thermal), "io-channels", NULL, 0));
	assert(topaz_pmic_check(tree, &pmic));
	assert(!fdt_delprop(tree, path(thermal), "io-channels"));
	assert(!fdt_setprop_string(tree, path(thermal), "io-channel-names", "other"));
	assert(topaz_pmic_check(tree, &pmic));
	for (i = 0; i < 2; i++) {
		prepare_pmic();
		node = path(i ? thermal : adc);
		assert(!fdt_setprop_u32(tree, node, "interrupt-parent", 5));
		assert(topaz_pmic_check(tree, &pmic));
		assert(!fdt_setprop_u32(tree, node, "interrupt-parent", 9));
		assert(!fdt_setprop(tree, node, "interrupts-extended", NULL, 0));
		assert(topaz_pmic_check(tree, &pmic));
		assert(!fdt_delprop(tree, node, "interrupts-extended"));
		assert(!fdt_setprop_string(tree, node, "status", "disabled"));
		assert(topaz_pmic_check(tree, &pmic));
	}
	prepare_pmic();
	node = fdt_add_subnode(tree, path(adc), "duplicate_die_temp");
	assert(node >= 0);
	assert(!fdt_setprop_u32(tree, node, "reg", 6));
	cells(node, "qcom,pre-scaling", (unsigned int[]){ 1, 1 }, 2);
	assert(topaz_pmic_check(tree, &pmic));
	prepare_pmic();
	node = fdt_add_subnode(tree, path("/soc/spmi@1c40000/qcom,pm6125@0"), "duplicate_adc");
	assert(node >= 0);
	assert(!fdt_setprop_string(tree, node, "compatible", "qcom,spmi-adc5"));
	assert(!fdt_setprop_u32(tree, node, "reg", 0x3200));
	assert(topaz_pmic_check(tree, &pmic));
	puts("Topaz PM6125 ADC5 temperature binding tests passed");
}

static void prepare_power(unsigned int devices)
{
	const unsigned int reg[] = { 0x4a84000, 0x4000 }, irq[] = { 0, 328, 4 };
	const unsigned int clock[] = { 2, 94 };
	int bus, child;

	prepare();
	assert(!fdt_setprop_u32(tree, 0, "interrupt-parent", 5));
	child = fdt_add_subnode(tree, path("/soc"), "interrupt-controller");
	assert(child >= 0);
	assert(!fdt_setprop_string(tree, child, "compatible", "arm,gic-v3"));
	assert(!fdt_setprop_u32(tree, child, "#interrupt-cells", 3));
	assert(!fdt_setprop_u32(tree, child, "phandle", 5));
	bus = fdt_add_subnode(tree, path("/soc/qup@4ac0000"), "i2c@4a84000");
	assert(bus >= 0);
	assert(!fdt_setprop_string(tree, bus, "compatible", "qcom,i2c-geni"));
	assert(!fdt_setprop_u32(tree, bus, "#address-cells", 1));
	assert(!fdt_setprop_u32(tree, bus, "#size-cells", 0));
	cells(bus, "reg", reg, 2);
	cells(bus, "interrupts", irq, 3);
	cells(bus, "clocks", clock, 2);
	if (devices & 1) {
		child = fdt_add_subnode(tree, bus, "gauge@71");
		assert(child >= 0);
		assert(!fdt_setprop_u32(tree, child, "reg", 0x71));
		assert(!fdt_setprop_string(tree, child, "compatible", "sm,sm5602"));
	}
	if (devices & 2) {
		child = fdt_add_subnode(tree, bus, "charger@6a");
		assert(child >= 0);
		assert(!fdt_setprop_u32(tree, child, "reg", 0x6a));
		assert(!fdt_setprop_string(tree, child, "compatible", "ti,bq2589x-1"));
	}
	assert(topaz_input_fdt_check(tree, &wiring));
}

static void power_tests(void)
{
	const char *bus_path = "/soc/qup@4ac0000/i2c@4a84000";
	static const char * const device_path[] = {
		"/soc/qup@4ac0000/i2c@4a84000/gauge@71",
		"/soc/qup@4ac0000/i2c@4a84000/charger@6a",
	};
	static const char * const compatible[] = { "sm,sm5602", "ti,bq2589x-1" };
	static const char * const properties[] = { "reg", "interrupts", "clocks",
		"#address-cells", "#size-cells" };
	const unsigned int address[] = { 0x71, 0x6a };
	fdt32_t copy[3];
	const fdt32_t *value;
	unsigned int i, j, devices;
	int bus, node, length, result[2];

	prepare();
	result[0] = result[1] = 0;
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	assert(result[0] < 0 && result[1] < 0);
	/* Each reader can be absent without blocking the other reader. */
	for (devices = 0; devices < 4; devices++) {
		prepare_power(devices);
		bus = path(bus_path);
		assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) == bus);
		for (i = 0; i < 2; i++)
			assert(result[i] == (devices & (1U << i) ?
				path(device_path[i]) : -FDT_ERR_NOTFOUND));
	}
	for (i = 0; i < 2; i++) {
		prepare_power(3);
		assert(!fdt_setprop_string(tree, path(device_path[i]), "status", "disabled"));
		assert(topaz_input_fdt_check(tree, &wiring));
		assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) == path(bus_path));
		assert(result[i] == -FDT_ERR_NOTFOUND && result[1 - i] == path(device_path[1 - i]));

		prepare_power(3);
		assert(!fdt_setprop_string(tree, path(device_path[i]), "compatible", "unknown"));
		assert(topaz_input_fdt_check(tree, &wiring));
		assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) == path(bus_path));
		assert(result[i] == -FDT_ERR_BADVALUE && result[1 - i] == path(device_path[1 - i]));

		prepare_power(3);
		assert(!fdt_setprop_u32(tree, path(device_path[i]), "reg", address[i] + 1));
		assert(topaz_input_fdt_check(tree, &wiring));
		assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) == path(bus_path));
		assert(result[i] == -FDT_ERR_BADVALUE && result[1 - i] == path(device_path[1 - i]));

		prepare_power(3);
		cells(path(device_path[i]), "reg", (unsigned int[]){ address[i], 0 }, 2);
		assert(topaz_input_fdt_check(tree, &wiring));
		assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) == path(bus_path));
		assert(result[i] == -FDT_ERR_BADVALUE && result[1 - i] == path(device_path[1 - i]));
		assert(!fdt_delprop(tree, path(device_path[i]), "reg"));
		assert(topaz_input_fdt_check(tree, &wiring));
		assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) == path(bus_path));
		assert(result[i] == -FDT_ERR_BADVALUE && result[1 - i] == path(device_path[1 - i]));

		/* An address collision or misplaced duplicate invalidates only its reader. */
		for (j = 0; j < 4; j++) {
			prepare_power(3);
			node = fdt_add_subnode(tree, path(bus_path), "duplicate");
			assert(node >= 0);
			assert(!fdt_setprop_u32(tree, node, "reg", address[i] + (j == 2)));
			assert(!fdt_setprop_string(tree, node, "compatible",
						j == 1 || j == 3 ? "unknown" : compatible[i]));
			if (j == 3)
				cells(node, "reg", (unsigned int[]){ address[i], 0 }, 2);
			assert(topaz_input_fdt_check(tree, &wiring));
			assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) ==
			       path(bus_path));
			assert(result[i] == -FDT_ERR_EXISTS &&
			       result[1 - i] == path(device_path[1 - i]));
			assert(!fdt_setprop_string(tree, node, "status", "disabled"));
			assert(topaz_input_fdt_check(tree, &wiring));
			assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) ==
			       path(bus_path));
			assert(result[i] == path(device_path[i]) &&
			       result[1 - i] == path(device_path[1 - i]));
		}
	}
	/* Independent readers still require the exact SE1 register, IRQ and clock. */
	for (i = 0; i < sizeof(properties) / sizeof(*properties); i++) {
		prepare_power(3);
		node = path(bus_path);
		value = fdt_getprop(tree, node, properties[i], &length);
		assert(value && length > 0 && length <= (int)sizeof(copy));
		memcpy(copy, value, length);
		for (j = 0; j < (unsigned int)length / 4; j++) {
			copy[j] ^= cpu_to_fdt32(1);
			assert(!fdt_setprop(tree, node, properties[i], copy, length));
			assert(topaz_input_fdt_check(tree, &wiring));
			assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
			assert(result[0] < 0 && result[1] < 0);
			copy[j] ^= cpu_to_fdt32(1);
		}
		assert(!fdt_delprop(tree, node, properties[i]));
		assert(topaz_input_fdt_check(tree, &wiring));
		assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	}
	prepare_power(3);
	assert(!fdt_setprop_u32(tree, path(bus_path), "interrupt-parent", 1));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	assert(!fdt_delprop(tree, 0, "interrupt-parent"));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	assert(!fdt_setprop_u32(tree, 0, "interrupt-parent", 99));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	assert(!fdt_setprop_string(tree, path("/soc/interrupt-controller"),
				"compatible", "unknown"));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	assert(!fdt_setprop_u32(tree, path("/soc/interrupt-controller"), "#interrupt-cells", 2));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	assert(!fdt_setprop_string(tree, path("/soc/interrupt-controller"), "status", "disabled"));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	assert(!fdt_setprop_u32(tree, path(bus_path), "interrupts-extended", 5));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	assert(!fdt_setprop_string(tree, path(bus_path), "status", "disabled"));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	prepare_power(3);
	bus = fdt_add_subnode(tree, path("/soc/qup@4ac0000"), "duplicate@4a84000");
	assert(bus >= 0);
	assert(!fdt_setprop_string(tree, bus, "compatible", "qcom,i2c-geni"));
	cells(bus, "reg", (unsigned int[]){ 0x4a84000, 0x4000 }, 2);
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(topaz_power_bus(tree, &wiring, &result[0], &result[1]) < 0);
	puts("Topaz independent SE1 power binding tests passed");
}

int main(void)
{
	const char *touch = "/soc/qup@4ac0000/i2c@4a88000/focaltech@38";
	const char *required[] = { "focaltech,irq-gpio", "focaltech,reset-gpio",
		"focaltech,avdd-gpio", "focaltech,display-coords", "interrupts",
		"focaltech,max-touch-number", "interrupt-parent", "reg" };
	const char *active[] = { "/soc", "/soc/qup@4ac0000", "/soc/qup@4ac0000/i2c@4a88000",
		"/soc/pinctrl@400000", "/soc/clock-controller@1400000", "/xo_board", "/sleep_clk" };
	fdt32_t value[8];
	const fdt32_t *prop;
	unsigned int i, j;
	int node, length;

	assert(!topaz_input_fdt_check(NULL, &wiring));
	for (i = 0; i < sizeof(required) / sizeof(required[0]); i++) {
		prepare();
		node = path(touch);
		prop = fdt_getprop(tree, node, required[i], &length);
		assert(prop && length > 0 && length <= (int)sizeof(value));
		memcpy(value, prop, length);
		for (j = 0; j < (unsigned int)length / 4; j++) {
			value[j] ^= cpu_to_fdt32(1);
			node = path(touch);
			assert(!fdt_setprop(tree, node, required[i], value, length));
			assert(!topaz_input_fdt_check(tree, &wiring));
			value[j] ^= cpu_to_fdt32(1);
		}
		assert(!fdt_delprop(tree, node, required[i]));
		assert(!topaz_input_fdt_check(tree, &wiring));
	}
	for (i = 0; i < sizeof(active) / sizeof(active[0]); i++) {
		prepare();
		assert(!fdt_setprop_string(tree, path(active[i]), "status", "disabled"));
		assert(!topaz_input_fdt_check(tree, &wiring));
	}
	prepare();
	assert(wiring.gpio == 1 && wiring.gcc == 2 && wiring.xo == 3 && wiring.sleep == 4);
	assert(wiring.alternate == -1);
	assert(!fdt_setprop_string(tree, path(touch), "compatible", "goodix,gt9896"));
	assert(!topaz_input_fdt_check(tree, &wiring));
	prepare();
	assert(!fdt_setprop_u32(tree, 0, "qcom,board-id", 0x20022));
	assert(!topaz_input_fdt_check(tree, &wiring));
	prepare();
	assert(!fdt_setprop_u32(tree, path("/soc/qup@4ac0000/i2c@4a88000"), "clocks", 2));
	assert(!topaz_input_fdt_check(tree, &wiring));
	prepare();
	assert(!fdt_setprop_u32(tree, path("/xo_board"), "clock-frequency", 24000000));
	assert(!topaz_input_fdt_check(tree, &wiring));
	prepare();
	assert(!fdt_delprop(tree, path("/soc/pinctrl@400000"), "gpio-controller"));
	assert(!topaz_input_fdt_check(tree, &wiring));
	prepare();
	assert(!fdt_setprop_u32(tree, path("/soc/pinctrl@400000"), "#gpio-cells", 3));
	assert(!topaz_input_fdt_check(tree, &wiring));
	alternate();
	assert(!topaz_input_fdt_check(tree, &wiring));
	prepare();
	alternate();
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(wiring.alternate == path("/soc/qup@4ac0000/i2c@4a88000/goodix@5d"));
	{
		const char *properties[] = { "goodix,irq-gpio", "goodix,reset-gpio",
			"goodix,avdd-gpio", "interrupts", "interrupt-parent", "reg" };

		for (i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) {
			prepare();
			alternate();
			node = path("/soc/qup@4ac0000/i2c@4a88000/goodix@5d");
			prop = fdt_getprop(tree, node, properties[i], &length);
			assert(prop && length > 0 && length <= (int)sizeof(value));
			memcpy(value, prop, length);
			for (j = 0; j < (unsigned int)length / 4; j++) {
				value[j] ^= cpu_to_fdt32(1);
				assert(!fdt_setprop(tree, node, properties[i], value, length));
				assert(!topaz_input_fdt_check(tree, &wiring));
				value[j] ^= cpu_to_fdt32(1);
			}
			assert(!fdt_delprop(tree, node, properties[i]));
			assert(!topaz_input_fdt_check(tree, &wiring));
		}
	}
	prepare();
	alternate();
	node = path("/soc/qup@4ac0000/i2c@4a88000/goodix@5d");
	assert(!fdt_setprop_string(tree, node, "compatible", "unknown,touch"));
	assert(!topaz_input_fdt_check(tree, &wiring));
	assert(!fdt_setprop_string(tree, node, "status", "disabled"));
	assert(topaz_input_fdt_check(tree, &wiring));
	assert(wiring.alternate == -1);
	puts("Topaz input FDT binding tests passed");
	ufs_tests();
	smmu_handoff_tests();
	storage_log_tests();
	storage_tests();
	scanout_usb_tests();
	cpu_tests();
	power_tests();
	usb_tests();
	key_tests();
	pmic_tests();
	return 0;
}
