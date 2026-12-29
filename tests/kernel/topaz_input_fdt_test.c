/* SPDX-License-Identifier: GPL-2.0-only */
/* Synthetic positive/negative fixtures for the exact kernel binding validator. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <libfdt.h>

#include "topaz-input-fdt.h"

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
	fdt32_t data[8];
	unsigned int i;

	assert(n <= 8);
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
	puts("Topaz input FDT binding tests passed");
	return 0;
}
