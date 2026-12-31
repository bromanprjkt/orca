/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_INPUT_FDT_H
#define ORCA_TOPAZ_INPUT_FDT_H

#include "topaz-bootfb-fdt.h"

/* Only the observed M7 FTS board wiring may acquire GPIOs and clocks. */
enum topaz_input_node {
	TOPAZ_TLMM, TOPAZ_GCC, TOPAZ_QUP, TOPAZ_I2C, TOPAZ_FTS,
	TOPAZ_XO, TOPAZ_SLEEP, TOPAZ_INPUT_NODES
};

struct topaz_input_fdt {
	int node[TOPAZ_INPUT_NODES];
	int alternate;
	unsigned int gpio, gcc, xo, sleep;
};

static inline int topaz_input_available(const void *fdt, int node)
{
	while (node >= 0) {
		if (!topaz_fdt_available(fdt, node))
			return 0;
		node = fdt_parent_offset(fdt, node);
	}
	return 1;
}

static inline int topaz_input_cells(const void *fdt, int node, const char *name,
				    const unsigned int *cells, unsigned int count)
{
	const fdt32_t *value;
	unsigned int i;
	int length;

	value = fdt_getprop(fdt, node, name, &length);
	if (!value || length < 0 || (unsigned int)length != count * 4)
		return 0;
	for (i = 0; i < count; i++)
		if (fdt32_to_cpu(value[i]) != cells[i])
			return 0;
	return 1;
}

static inline unsigned int topaz_input_irq_parent(const void *fdt, int node)
{
	const fdt32_t *value;
	int length;

	while (node >= 0) {
		value = fdt_getprop(fdt, node, "interrupt-parent", &length);
		if (value)
			return length == 4 ? fdt32_to_cpu(*value) : 0;
		node = fdt_parent_offset(fdt, node);
	}
	return 0;
}

static inline int topaz_input_find(const void *fdt, const char *compatible,
				   unsigned int address, unsigned int size)
{
	unsigned int reg[] = { address, size };
	int node = -1, found = -1, parent;

	while ((node = fdt_node_offset_by_compatible(fdt, node, compatible)) >= 0) {
		if (!topaz_input_cells(fdt, node, "reg", reg, 2))
			continue;
		parent = fdt_parent_offset(fdt, node);
		if (found >= 0 || parent < 0 ||
		    !topaz_fdt_u32(fdt, parent, "#address-cells", 1) ||
		    !topaz_fdt_u32(fdt, parent, "#size-cells", 1) ||
		    !topaz_input_available(fdt, node))
			return -1;
		found = node;
	}
	return found;
}

static inline int topaz_input_clock(const void *fdt, unsigned int rate)
{
	int node = -1, found = -1;

	while ((node = fdt_node_offset_by_compatible(fdt, node, "fixed-clock")) >= 0) {
		if (!topaz_fdt_u32(fdt, node, "clock-frequency", rate))
			continue;
		if (found >= 0 || !topaz_input_available(fdt, node) ||
		    !topaz_fdt_u32(fdt, node, "#clock-cells", 0))
			return -1;
		found = node;
	}
	return found;
}

static inline int topaz_input_fdt_check(const void *fdt, struct topaz_input_fdt *out)
{
	unsigned int coords[] = { 0, 0, 10799, 23999 };
	unsigned int irq[] = { 0, 329, 4 }, pins[] = { 0, 80, 2 };
	unsigned int clocks[4];
	int *n = out->node, node = -1, found = -1, i;

	out->alternate = -1;
	if (!topaz_bootfb_fdt(fdt))
		return 0;
	n[TOPAZ_TLMM] = topaz_input_find(fdt, "qcom,khaje-pinctrl", 0x400000, 0xc00000);
	n[TOPAZ_GCC] = topaz_input_find(fdt, "qcom,khaje-gcc", 0x1400000, 0x1f0000);
	n[TOPAZ_QUP] = topaz_input_find(fdt, "qcom,geni-se-qup", 0x4ac0000, 0x2000);
	n[TOPAZ_I2C] = topaz_input_find(fdt, "qcom,i2c-geni", 0x4a88000, 0x4000);
	n[TOPAZ_XO] = topaz_input_clock(fdt, 19200000);
	/* This board's downstream sleep clock is declared as 32764 Hz. */
	n[TOPAZ_SLEEP] = topaz_input_clock(fdt, 32764);
	for (i = 0; i < TOPAZ_INPUT_NODES; i++)
		if (i != TOPAZ_FTS && n[i] < 0)
			return 0;
	if (fdt_parent_offset(fdt, n[TOPAZ_I2C]) != n[TOPAZ_QUP])
		return 0;
	while ((node = fdt_node_offset_by_compatible(fdt, node, "focaltech,fts")) >= 0) {
		if (fdt_parent_offset(fdt, node) != n[TOPAZ_I2C])
			continue;
		if (found >= 0 || !topaz_fdt_u32(fdt, node, "reg", 0x38) ||
		    !topaz_fdt_available(fdt, node))
			return 0;
		found = node;
	}
	if (found < 0)
		return 0;
	n[TOPAZ_FTS] = found;
	out->gpio = fdt_get_phandle(fdt, n[TOPAZ_TLMM]);
	out->gcc = fdt_get_phandle(fdt, n[TOPAZ_GCC]);
	out->xo = fdt_get_phandle(fdt, n[TOPAZ_XO]);
	out->sleep = fdt_get_phandle(fdt, n[TOPAZ_SLEEP]);
	if (!out->gpio || !out->gcc || !out->xo || !out->sleep)
		return 0;
	if (!topaz_fdt_u32(fdt, n[TOPAZ_TLMM], "#gpio-cells", 2) ||
	    !fdt_getprop(fdt, n[TOPAZ_TLMM], "gpio-controller", NULL))
		return 0;
	if (!topaz_input_cells(fdt, n[TOPAZ_I2C], "interrupts", irq, 3))
		return 0;
	irq[1] = 227;
	if (!topaz_input_cells(fdt, n[TOPAZ_TLMM], "interrupts", irq, 3))
		return 0;
	pins[0] = out->gpio;
	if (!topaz_input_cells(fdt, found, "focaltech,irq-gpio", pins, 3) ||
	    !topaz_input_cells(fdt, found, "interrupts", pins + 1, 2) ||
	    !topaz_fdt_u32(fdt, found, "interrupt-parent", out->gpio))
		return 0;
	pins[1] = 86;
	pins[2] = 1;
	if (!topaz_input_cells(fdt, found, "focaltech,reset-gpio", pins, 3))
		return 0;
	pins[1] = 36;
	pins[2] = 0;
	if (!topaz_input_cells(fdt, found, "focaltech,avdd-gpio", pins, 3) ||
	    !topaz_input_cells(fdt, found, "focaltech,display-coords", coords, 4) ||
	    !topaz_fdt_u32(fdt, found, "focaltech,max-touch-number", 10))
		return 0;
	/* Firmware enables both panel options. Only the observed FTS may own pins. */
	fdt_for_each_subnode(node, fdt, n[TOPAZ_I2C]) {
		if (node == found || !topaz_fdt_available(fdt, node))
			continue;
		if (out->alternate >= 0 ||
		    fdt_node_check_compatible(fdt, node, "goodix,gt9896") ||
		    !topaz_fdt_u32(fdt, node, "reg", 0x5d) ||
		    !topaz_fdt_u32(fdt, node, "interrupt-parent", out->gpio) ||
		    !topaz_input_cells(fdt, node, "goodix,avdd-gpio", pins, 3))
			return 0;
		pins[1] = 80;
		pins[2] = 2;
		if (!topaz_input_cells(fdt, node, "goodix,irq-gpio", pins, 3) ||
		    !topaz_input_cells(fdt, node, "interrupts", pins + 1, 2))
			return 0;
		pins[1] = 86;
		pins[2] = 1;
		if (!topaz_input_cells(fdt, node, "goodix,reset-gpio", pins, 3))
			return 0;
		out->alternate = node;
	}
	clocks[0] = out->gcc;
	clocks[1] = 96; /* GCC_QUPV3_WRAP0_S2_CLK, downstream and ORCA IDs agree. */
	if (!topaz_input_cells(fdt, n[TOPAZ_I2C], "clocks", clocks, 2))
		return 0;
	clocks[1] = 104;
	clocks[2] = out->gcc;
	clocks[3] = 105;
	return topaz_input_cells(fdt, n[TOPAZ_QUP], "clocks", clocks, 4);
}

static inline int topaz_power_consumer(const void *fdt, int bus, unsigned int address,
				       const char *compatible)
{
	int child, found = -FDT_ERR_NOTFOUND;

	fdt_for_each_subnode(child, fdt, bus) {
		const fdt32_t *reg;
		int address_match, compatible_match, length;

		if (!topaz_fdt_available(fdt, child))
			continue;
		reg = fdt_getprop(fdt, child, "reg", &length);
		address_match = reg && length >= 4 && fdt32_to_cpu(*reg) == address;
		compatible_match = !fdt_node_check_compatible(fdt, child, compatible);
		if (!address_match && !compatible_match)
			continue;
		if (found != -FDT_ERR_NOTFOUND)
			return -FDT_ERR_EXISTS;
		if (address_match && length == 4 && compatible_match)
			found = child;
		else
			found = -FDT_ERR_BADVALUE;
	}
	return found;
}

/*
 * SE1 must never be inferred from the Linux adapter number. Reader errors are
 * independent and retain absent, mismatched and duplicate node outcomes.
 */
static inline int topaz_power_bus(const void *fdt, const struct topaz_input_fdt *board,
				  int *gauge, int *charger)
{
	const unsigned int clock[] = { board->gcc, 94 }, irq[] = { 0, 328, 4 };
	unsigned int irq_parent;
	int bus = topaz_input_find(fdt, "qcom,i2c-geni", 0x4a84000, 0x4000);
	int parent;

	*gauge = *charger = -FDT_ERR_NOTFOUND;
	if (bus < 0 || fdt_parent_offset(fdt, bus) != board->node[TOPAZ_QUP] ||
	    !topaz_fdt_u32(fdt, bus, "#address-cells", 1) ||
	    !topaz_fdt_u32(fdt, bus, "#size-cells", 0) ||
	    !topaz_input_cells(fdt, bus, "clocks", clock, 2) ||
	    !topaz_input_cells(fdt, bus, "interrupts", irq, 3) ||
	    fdt_getprop(fdt, bus, "interrupts-extended", NULL))
		return -1;
	irq_parent = topaz_input_irq_parent(fdt, bus);
	parent = fdt_node_offset_by_phandle(fdt, irq_parent);
	if (!irq_parent ||
	    irq_parent != topaz_input_irq_parent(fdt, board->node[TOPAZ_I2C]) ||
	    parent < 0 || fdt_node_check_compatible(fdt, parent, "arm,gic-v3") ||
	    !topaz_fdt_u32(fdt, parent, "#interrupt-cells", 3) ||
	    !topaz_input_available(fdt, parent))
		return -1;
	*gauge = topaz_power_consumer(fdt, bus, 0x71, "sm,sm5602");
	*charger = topaz_power_consumer(fdt, bus, 0x6a, "ti,bq2589x-1");
	return bus;
}

#endif
