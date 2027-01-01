/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_RADIO_FDT_H
#define ORCA_TOPAZ_RADIO_FDT_H

#include "topaz-storage-fdt.h"

#define TOPAZ_MODEM_PATH "/soc/remoteproc-mss@6080000"
#define TOPAZ_BT_PATH "/soc/bt_wcn3990"
#define TOPAZ_UART_PATH "/soc/qcom,qupv3_0_geni_se@4ac0000/qcom,qup_uart@4a8c000"
#define TOPAZ_WIFI_PATH "/soc/qcom,icnss@C800000"
#define TOPAZ_RADIO_MODEM 1U
#define TOPAZ_RADIO_BT 2U
#define TOPAZ_RADIO_WIFI 4U

struct topaz_radio_fdt {
	unsigned int gic, apcs, modem_in, modem_out, modem_mem, wlan_mem;
	unsigned int active[4], sleep[4];
};

/* Follow the ABL reservation, including an address relocated by firmware. */
static inline int topaz_radio_memory(const void *fdt, int consumer, const char *name,
				     unsigned int size)
{
	const fdt32_t *value;
	unsigned long long base, other_base, other_size;
	int node, parent, other, len, i;

	value = fdt_getprop(fdt, consumer, name, &len);
	if (!value || len != 4 || !fdt32_to_cpu(*value))
		return -1;
	node = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*value));
	parent = fdt_path_offset(fdt, "/reserved-memory");
	if (node < 0 || parent < 0 || fdt_parent_offset(fdt, node) != parent ||
	    !topaz_input_available(fdt, node) ||
	    !topaz_fdt_u32(fdt, parent, "#address-cells", 2) ||
	    !topaz_fdt_u32(fdt, parent, "#size-cells", 2) ||
	    fdt_getprop(fdt, node, "reusable", NULL) ||
	    !fdt_getprop(fdt, node, "no-map", &len) || len)
		return -1;
	value = fdt_getprop(fdt, node, "reg", &len);
	if (!value || len != 16 || fdt32_to_cpu(value[2]) || fdt32_to_cpu(value[3]) != size)
		return -1;
	base = (unsigned long long)fdt32_to_cpu(value[0]) << 32 | fdt32_to_cpu(value[1]);
	if (!base || (base & 4095) || base > ~0ULL - size ||
	    (base < TOPAZ_FB_BASE + TOPAZ_FB_RESERVED && base + size > TOPAZ_FB_BASE))
		return -1;
	fdt_for_each_subnode(other, fdt, parent) {
		if (other == node)
			continue;
		value = fdt_getprop(fdt, other, "reg", &len);
		if (!value)
			continue;
		if (len <= 0 || len % 16)
			return -1;
		for (i = 0; i < len / 4; i += 4) {
			other_base = (unsigned long long)fdt32_to_cpu(value[i]) << 32 | fdt32_to_cpu(value[i + 1]);
			other_size = (unsigned long long)fdt32_to_cpu(value[i + 2]) << 32 | fdt32_to_cpu(value[i + 3]);
			if (other_base > ~0ULL - other_size ||
			    (base < other_base + other_size && other_base < base + size))
				return -1;
		}
	}
	return node;
}

static inline const char *topaz_radio_modem_check(const void *fdt,
						 struct topaz_radio_fdt *out)
{
	static const unsigned int reg[] = { 0x6080000, 0x100 }, smem[] = { 435, 428 };
	static const unsigned int irq[] = { 0, 70, 1 }, edge_irq[] = { 0, 68, 1 };
	static const unsigned int cx_vote[] = { 384, 100000 };
	static const char names[] = "wdog\0fatal\0handover\0ready\0stop-ack\0shutdown-ack";
	unsigned int extended[19], states[2], mbox[2], clocks[2];
	const fdt32_t *supply;
	int modem, smp2p, in, output, edge, rail, resource, memory, len;

	modem = fdt_path_offset(fdt, TOPAZ_MODEM_PATH);
	out->gic = topaz_ufs_provider(fdt, "arm,gic-v3");
	out->apcs = topaz_ufs_provider(fdt, "qcom,bengal-apcs-hmss-global");
	smp2p = fdt_path_offset(fdt, "/soc/qcom,smp2p-modem");
	in = fdt_subnode_offset(fdt, smp2p, "slave-kernel");
	output = fdt_subnode_offset(fdt, smp2p, "master-kernel");
	if (modem < 0 || !topaz_input_available(fdt, modem) ||
	    !topaz_ufs_names(fdt, modem, "compatible", "qcom,khaje-modem-pas", sizeof("qcom,khaje-modem-pas")) ||
	    !topaz_input_cells(fdt, modem, "reg", reg, 2) || !out->gic || !out->apcs ||
	    fdt_getprop(fdt, modem, "iommus", NULL) || fdt_getprop(fdt, modem, "power-domains", NULL))
		return "modem resources";
	mbox[0] = out->apcs;
	mbox[1] = 14;
	if (smp2p < 0 || in < 0 || output < 0 || !topaz_input_available(fdt, smp2p) ||
	    fdt_node_check_compatible(fdt, smp2p, "qcom,smp2p") ||
	    !topaz_input_cells(fdt, smp2p, "qcom,smem", smem, 2) ||
	    !topaz_fdt_u32(fdt, smp2p, "qcom,local-pid", 0) ||
	    !topaz_fdt_u32(fdt, smp2p, "qcom,remote-pid", 1) ||
	    topaz_input_irq_parent(fdt, smp2p) != out->gic ||
	    !topaz_input_cells(fdt, smp2p, "interrupts", irq, 3) ||
	    !topaz_input_cells(fdt, smp2p, "mboxes", mbox, 2) ||
	    !topaz_fdt_u32(fdt, in, "#interrupt-cells", 2) ||
	    !fdt_getprop(fdt, in, "interrupt-controller", NULL) ||
	    !topaz_fdt_u32(fdt, output, "#qcom,smem-state-cells", 1) ||
	    !topaz_ufs_names(fdt, in, "qcom,entry-name", "slave-kernel", sizeof("slave-kernel")) ||
	    !topaz_ufs_names(fdt, output, "qcom,entry-name", "master-kernel", sizeof("master-kernel")))
		return "modem SMP2P";
	out->modem_in = fdt_get_phandle(fdt, in);
	out->modem_out = fdt_get_phandle(fdt, output);
	if (!out->modem_in || !out->modem_out)
		return "modem SMP2P handles";
	extended[0] = out->gic;
	extended[1] = 0;
	extended[2] = 307;
	extended[3] = 1;
	for (unsigned int i = 0; i < 5; i++) {
		static const unsigned int bit[] = { 0, 2, 1, 3, 7 };

		extended[4 + 3 * i] = out->modem_in;
		extended[5 + 3 * i] = bit[i];
		extended[6 + 3 * i] = 0;
	}
	states[0] = out->modem_out;
	states[1] = 0;
	clocks[0] = topaz_ufs_provider(fdt, "qcom,rpmcc-khaje");
	clocks[1] = 0;
	if (!clocks[0] || !topaz_input_cells(fdt, modem, "clocks", clocks, 2) ||
	    !topaz_ufs_names(fdt, modem, "clock-names", "xo", sizeof("xo")) ||
	    !topaz_input_cells(fdt, modem, "interrupts-extended", extended, 19) ||
	    !topaz_ufs_names(fdt, modem, "interrupt-names", names, sizeof(names)) ||
	    !topaz_input_cells(fdt, modem, "qcom,smem-states", states, 2) ||
	    !topaz_ufs_names(fdt, modem, "qcom,smem-state-names", "stop", sizeof("stop")))
		return "modem clock or state map";
	edge = fdt_subnode_offset(fdt, modem, "glink-edge");
	mbox[1] = 12;
	if (edge < 0 || !topaz_input_available(fdt, edge) ||
	    !topaz_fdt_u32(fdt, edge, "qcom,remote-pid", 1) ||
	    !topaz_input_cells(fdt, edge, "mboxes", mbox, 2) ||
	    topaz_input_irq_parent(fdt, edge) != out->gic ||
	    !topaz_input_cells(fdt, edge, "interrupts", edge_irq, 3))
		return "modem GLINK";
	supply = fdt_getprop(fdt, modem, "cx-supply", &len);
	if (!supply || len != 4)
		return "modem CX supply";
	rail = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*supply));
	resource = fdt_parent_offset(fdt, rail);
	if (rail < 0 || resource < 0 || !topaz_input_available(fdt, rail) ||
	    fdt_node_check_compatible(fdt, rail, "qcom,rpm-smd-regulator") ||
	    fdt_node_check_compatible(fdt, resource, "qcom,rpm-smd-regulator-resource") ||
	    !topaz_ufs_names(fdt, rail, "regulator-name", "pm6125_s3_level", sizeof("pm6125_s3_level")) ||
	    !topaz_ufs_names(fdt, resource, "qcom,resource-name", "rwcx", sizeof("rwcx")) ||
	    !topaz_fdt_u32(fdt, resource, "qcom,resource-id", 0) ||
	    !topaz_input_cells(fdt, modem, "cx-uV-uA", cx_vote, 2))
		return "modem CX resource";
	memory = topaz_radio_memory(fdt, modem, "memory-region", 0x6900000);
	if (memory < 0)
		return "modem reservation";
	out->modem_mem = fdt_get_phandle(fdt, memory);
	return NULL;
}

static inline int topaz_radio_pin(const void *fdt, unsigned int handle, unsigned int pin,
				  const char *function, const char *bias)
{
	static const char * const name[] = { "gpio8", "gpio9", "gpio10", "gpio11" };
	int node = fdt_node_offset_by_phandle(fdt, handle), mux, config;

	if (pin < 8 || pin > 11)
		return 0;
	pin -= 8;
	mux = fdt_subnode_offset(fdt, node, "mux");
	config = fdt_subnode_offset(fdt, node, "config");
	return node >= 0 && topaz_input_available(fdt, node) && mux >= 0 && config >= 0 &&
	       topaz_ufs_names(fdt, mux, "pins", name[pin], strlen(name[pin]) + 1) &&
	       topaz_ufs_names(fdt, mux, "function", function, strlen(function) + 1) &&
	       topaz_ufs_names(fdt, config, "pins", name[pin], strlen(name[pin]) + 1) &&
	       topaz_fdt_u32(fdt, config, "drive-strength", 2) &&
	       fdt_getprop(fdt, config, bias, NULL);
}

static inline const char *topaz_radio_bt_check(const void *fdt,
					     const struct topaz_input_fdt *board,
					     struct topaz_radio_fdt *out)
{
	static const char * const bias[] = { "bias-disable", "bias-pull-down", "bias-pull-up", "bias-disable" };
	static const char * const property[] = { "pinctrl-0", "pinctrl-1", "pinctrl-2", "pinctrl-3" };
	static const unsigned int reg[] = { 0x4a8c000, 0x4000 }, io[] = { 1700000, 1900000 };
	static const unsigned int core[] = { 1304000, 1304000 }, pa[] = { 3000000, 3312000 };
	static const unsigned int io_config[] = { 1700000, 1900000, 1, 0 };
	static const unsigned int core_config[] = { 1304000, 1304000, 1, 0 };
	static const unsigned int pa_config[] = { 3000000, 3312000, 1, 0 };
	unsigned int irq[] = { 0, 0, 330, 4, board->gpio, 11, 4 };
	unsigned int clocks[] = { board->gcc, 98 }, ctrl[] = { board->gpio, 87, 0 };
	const fdt32_t *pins;
	int bt = fdt_path_offset(fdt, TOPAZ_BT_PATH), uart = fdt_path_offset(fdt, TOPAZ_UART_PATH), len;
	int qcom;
	unsigned int i, j;

	irq[0] = topaz_ufs_provider(fdt, "arm,gic-v3");
	if (bt < 0 || uart < 0)
		return "Bluetooth node missing";
	if (!topaz_input_available(fdt, bt) || !topaz_input_available(fdt, uart))
		return "Bluetooth node disabled";
	if (!irq[0] || !board->gcc || !board->gpio ||
	    fdt_parent_offset(fdt, uart) != board->node[TOPAZ_QUP])
		return "Bluetooth UART providers";
	qcom = topaz_ufs_names(fdt, bt, "compatible", "qcom,wcn3990", sizeof("qcom,wcn3990"));
	if ((!qcom && !topaz_ufs_names(fdt, bt, "compatible", "qca,wcn3990", sizeof("qca,wcn3990"))) ||
	    !topaz_ufs_names(fdt, uart, "compatible", "qcom,msm-geni-serial-hs", sizeof("qcom,msm-geni-serial-hs")))
		return "Bluetooth compatible";
	if (!topaz_input_cells(fdt, uart, "reg", reg, 2))
		return "Bluetooth UART registers";
	if (!topaz_input_cells(fdt, uart, "clocks", clocks, 2))
		return "Bluetooth UART clocks";
	if (!topaz_input_cells(fdt, uart, "interrupts-extended", irq, 7))
		return "Bluetooth UART interrupts";
	if (!topaz_input_cells(fdt, bt, qcom ? "qcom,bt-sw-ctrl-gpio" : "qca,bt-sw-ctrl-gpio", ctrl, 3))
		return "Bluetooth control GPIO";
	if (fdt_first_subnode(fdt, uart) != -FDT_ERR_NOTFOUND)
		return "Bluetooth UART already populated";
	if (qcom) {
		if (!topaz_storage_ldo(fdt, bt, "qcom,bt-vdd-io-supply", 9, 1504000, 2000000, 1800000) ||
		    !topaz_storage_ldo(fdt, bt, "qcom,bt-vdd-xtal-supply", 16, 1700000, 1900000, 1700000) ||
		    !topaz_storage_ldo(fdt, bt, "qcom,bt-vdd-core-supply", 17, 1220000, 1304000, 1220000) ||
		    !topaz_storage_ldo(fdt, bt, "qcom,bt-vdd-pa-supply", 23, 3200000, 3400000, 3200000) ||
		    !topaz_input_cells(fdt, bt, "qcom,bt-vdd-io-config", io_config, 4) ||
		    !topaz_input_cells(fdt, bt, "qcom,bt-vdd-xtal-config", io_config, 4) ||
		    !topaz_input_cells(fdt, bt, "qcom,bt-vdd-core-config", core_config, 4) ||
		    !topaz_input_cells(fdt, bt, "qcom,bt-vdd-pa-config", pa_config, 4))
			return "Bluetooth PM6125 supplies";
	} else if (!topaz_storage_ldo(fdt, bt, "qca,bt-vdd-io-supply", 9, 1504000, 2000000, 1800000) ||
		   !topaz_storage_ldo(fdt, bt, "qca,bt-vdd-xtal-supply", 16, 1700000, 1900000, 1700000) ||
		   !topaz_storage_ldo(fdt, bt, "qca,bt-vdd-core-supply", 17, 1220000, 1304000, 1220000) ||
		   !topaz_storage_ldo(fdt, bt, "qca,bt-vdd-pa-supply", 23, 3200000, 3400000, 3200000) ||
		   !topaz_input_cells(fdt, bt, "qca,bt-vdd-io-voltage-level", io, 2) ||
		   !topaz_input_cells(fdt, bt, "qca,bt-vdd-xtal-voltage-level", io, 2) ||
		   !topaz_input_cells(fdt, bt, "qca,bt-vdd-core-voltage-level", core, 2) ||
		   !topaz_input_cells(fdt, bt, "qca,bt-vdd-pa-voltage-level", pa, 2))
		return "Bluetooth PM6125 supplies";
	for (i = 0; i < 4; i++) {
		pins = fdt_getprop(fdt, uart, property[i], &len);
		if (!pins || len != 16)
			return "Bluetooth pin count";
		for (j = 0; j < 4; j++) {
			int active = i == 1 || (i == 2 && j != 3);
			const char *state_bias = !active && j == 3 ? "bias-pull-down" : bias[j];

			if (!topaz_radio_pin(fdt, fdt32_to_cpu(pins[j]), 8 + j, active ? "qup3" : "gpio", state_bias))
				return "Bluetooth pin wiring";
			if (i == 1)
				out->active[j] = fdt32_to_cpu(pins[j]);
			if (i == 3)
				out->sleep[j] = fdt32_to_cpu(pins[j]);
		}
	}
	out->gic = irq[0];
	return NULL;
}

static inline const char *topaz_radio_wifi_check(const void *fdt, struct topaz_radio_fdt *out)
{
	static const unsigned int reg[] = { 0xc800000, 0x800000, 0xb0000000, 0x10000 };
	static const unsigned int smmu_reg[] = { 0xc600000, 0x80000, 0xc782000, 0x20 };
	static const unsigned int cx[] = { 640000, 640000 }, pa[] = { 3000000, 3312000 };
	unsigned int iommu[] = { 0, 0x1a0, 1 }, irq[36], i;
	int wifi = fdt_path_offset(fdt, TOPAZ_WIFI_PATH), memory;
	int mmu = fdt_path_offset(fdt, "/soc/apps-smmu@0xc600000");

	out->gic = topaz_ufs_provider(fdt, "arm,gic-v3");
	if (mmu >= 0 && !fdt_node_check_compatible(fdt, mmu, "qcom,qsmmu-v500") &&
	    topaz_input_available(fdt, mmu) && topaz_fdt_u32(fdt, mmu, "#iommu-cells", 2) &&
	    topaz_input_cells(fdt, mmu, "reg", smmu_reg, 4))
		iommu[0] = fdt_get_phandle(fdt, mmu);
	for (i = 0; i < 12; i++) {
		irq[3 * i] = 0;
		irq[3 * i + 1] = 358 + i;
		irq[3 * i + 2] = 4;
	}
	if (wifi < 0 || !out->gic || !iommu[0] || !topaz_input_available(fdt, wifi) ||
	    !topaz_ufs_names(fdt, wifi, "compatible", "qcom,icnss", sizeof("qcom,icnss")) ||
	    !topaz_input_cells(fdt, wifi, "reg", reg, 4) ||
	    !topaz_input_cells(fdt, wifi, "interrupts", irq, 36) ||
	    topaz_input_irq_parent(fdt, wifi) != out->gic ||
	    fdt_getprop(fdt, wifi, "interrupts-extended", NULL) ||
	    !topaz_input_cells(fdt, wifi, "iommus", iommu, 3))
		return "WLAN CE or SMMU resources";
	if (!topaz_storage_ldo(fdt, wifi, "vdd-cx-mx-supply", 8, 400000, 728000, 704000) ||
	    !topaz_storage_ldo(fdt, wifi, "vdd-1.8-xo-supply", 16, 1700000, 1900000, 1700000) ||
	    !topaz_storage_ldo(fdt, wifi, "vdd-1.3-rfa-supply", 17, 1220000, 1304000, 1220000) ||
	    !topaz_storage_ldo(fdt, wifi, "vdd-3.3-ch0-supply", 23, 3200000, 3400000, 3200000) ||
	    !topaz_input_cells(fdt, wifi, "qcom,vdd-cx-mx-config", cx, 2) ||
	    !topaz_input_cells(fdt, wifi, "qcom,vdd-3.3-ch0-config", pa, 2))
		return "WLAN PM6125 supplies";
	memory = topaz_radio_memory(fdt, wifi, "qcom,wlan-msa-fixed-region", 0x100000);
	if (memory < 0)
		return "WLAN reservation";
	out->wlan_mem = fdt_get_phandle(fdt, memory);
	return NULL;
}

/* Drop optional fragments and their local fixups without moving node offsets. */
static inline int topaz_radio_prune(void *overlay, const char *path)
{
	char local[256] = "/__local_fixups__";
	int node;

	if (strlen(path) + strlen(local) >= sizeof(local))
		return 0;
	strcat(local, path);
	node = fdt_path_offset(overlay, local);
	if (node >= 0 && fdt_nop_node(overlay, node))
		return 0;
	node = fdt_path_offset(overlay, path);
	return node >= 0 && !fdt_nop_node(overlay, node);
}

static inline int topaz_radio_reuse(void *overlay, const char *provider,
				    const char *consumer, const char *property, unsigned int live)
{
	char local[256] = "/__local_fixups__";
	fdt32_t *value;
	int node, fixup, len, ret;

	if (!live)
		return 1;
	if (strlen(consumer) + strlen(local) >= sizeof(local))
		return 0;
	strcat(local, consumer);
	node = fdt_path_offset(overlay, provider);
	fixup = fdt_path_offset(overlay, local);
	if (node < 0 || fixup < 0 || !topaz_fdt_u32(overlay, fixup, property, 0))
		return 0;
	ret = fdt_nop_property(overlay, node, "phandle");
	if (ret && ret != -FDT_ERR_NOTFOUND)
		return 0;
	ret = fdt_nop_property(overlay, node, "linux,phandle");
	if (ret && ret != -FDT_ERR_NOTFOUND)
		return 0;
	node = fdt_path_offset(overlay, consumer);
	value = fdt_getprop_w(overlay, node, property, &len);
	if (!value || len < 4)
		return 0;
	*value = cpu_to_fdt32(live);
	return !fdt_nop_property(overlay, fixup, property);
}

/* Live handles refer to the storage suppliers or a preceding GPU overlay. */
static inline int topaz_radio_overlay(void *overlay, unsigned int size, unsigned int mask,
				      const struct topaz_radio_fdt *board, const unsigned int live[7])
{
	static const char * const ldo[] = { "l8", "l9", "l16", "l17", "l23" };
	static const char * const bt_supply[] = { NULL, "vddio-supply", "vddxo-supply", "vddrf-supply", "vddch0-supply" };
	static const char * const wifi_supply[] = { "vdd-0.8-cx-mx-supply", NULL, "vdd-1.8-xo-supply", "vdd-1.3-rfa-supply", "vdd-3.3-ch0-supply" };
	const char *modem_path = "/fragment@1/__overlay__", *uart_path = "/fragment@2/__overlay__";
	const char *bt_path = "/fragment@2/__overlay__/bluetooth";
	const char *wifi_path = "/fragment@4/__overlay__/qcom,icnss@C800000";
	const char *power = "/fragment@0/__overlay__/power-controller";
	const char *clock = "/fragment@0/__overlay__/clock-controller";
	fdt32_t *value, pins[4];
	unsigned int i;
	char path[128];
	int node, symbols, len;

	if (!mask || (mask & ~7U) || size < sizeof(struct fdt_header) || fdt_check_header(overlay) ||
	    fdt_totalsize(overlay) > size || fdt_path_offset(overlay, "/__fixups__") != -FDT_ERR_NOTFOUND)
		return 0;
	symbols = fdt_path_offset(overlay, "/__symbols__");
	if (symbols >= 0 && fdt_nop_node(overlay, symbols))
		return 0;
	if (mask & TOPAZ_RADIO_MODEM) {
		if (!board->gic || !board->modem_in ||
		    !topaz_radio_reuse(overlay, clock, modem_path, "clocks", live[0]) ||
		    !topaz_radio_reuse(overlay, power, modem_path, "power-domains", live[1]))
			return 0;
		node = fdt_path_offset(overlay, modem_path);
		value = fdt_getprop_w(overlay, node, "interrupts-extended", &len);
		if (!value || len != 19 * 4)
			return 0;
		value[0] = cpu_to_fdt32(board->gic);
		for (i = 0; i < 5; i++)
			value[4 + i * 3] = cpu_to_fdt32(board->modem_in);
	} else if (!topaz_radio_prune(overlay, "/fragment@1") ||
		   !topaz_radio_prune(overlay, clock) || !topaz_radio_prune(overlay, power)) {
		return 0;
	}
	if (mask & TOPAZ_RADIO_BT) {
		node = fdt_path_offset(overlay, uart_path);
		if (!board->gic || fdt_setprop_inplace_u32(overlay, node, "interrupt-parent", board->gic))
			return 0;
		for (i = 0; i < 4; i++)
			pins[i] = cpu_to_fdt32(board->active[i]);
		if (fdt_setprop_inplace(overlay, node, "pinctrl-0", pins, sizeof(pins)))
			return 0;
		for (i = 0; i < 4; i++)
			pins[i] = cpu_to_fdt32(board->sleep[i]);
		if (fdt_setprop_inplace(overlay, node, "pinctrl-1", pins, sizeof(pins)))
			return 0;
	} else if (!topaz_radio_prune(overlay, "/fragment@2") || !topaz_radio_prune(overlay, "/fragment@3")) {
		return 0;
	}
	if (mask & TOPAZ_RADIO_WIFI) {
		node = fdt_path_offset(overlay, wifi_path);
		if (!board->wlan_mem || fdt_setprop_inplace_u32(overlay, node, "memory-region", board->wlan_mem))
			return 0;
	} else if (!topaz_radio_prune(overlay, "/fragment@4")) {
		return 0;
	}
	for (i = 0; i < 5; i++) {
		strcpy(path, "/fragment@0/__overlay__/regulators/");
		strcat(path, ldo[i]);
		if (((i == 0) && !(mask & TOPAZ_RADIO_WIFI)) ||
		    ((i == 1) && !(mask & TOPAZ_RADIO_BT)) ||
		    !(mask & (TOPAZ_RADIO_BT | TOPAZ_RADIO_WIFI))) {
			if (!topaz_radio_prune(overlay, path))
				return 0;
			continue;
		}
		if (((mask & TOPAZ_RADIO_BT) && bt_supply[i] &&
		     !topaz_radio_reuse(overlay, path, bt_path, bt_supply[i], live[2 + i])) ||
		    ((mask & TOPAZ_RADIO_WIFI) && wifi_supply[i] &&
		     !topaz_radio_reuse(overlay, path, wifi_path, wifi_supply[i], live[2 + i])))
			return 0;
	}
	return 1;
}

#endif
