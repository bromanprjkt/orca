/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libfdt.h>
#include "topaz-radio-fdt.h"

static unsigned char tree[65536] __attribute__((aligned(8)));
static unsigned char original[65536] __attribute__((aligned(8)));
static unsigned char overlay[65536] __attribute__((aligned(8)));
static struct topaz_input_fdt input;
static struct topaz_radio_fdt board;

static int node(const char *path)
{
	int result = fdt_path_offset(tree, path);

	assert(result >= 0);
	return result;
}

static void load(const char *path, unsigned char *buffer)
{
	FILE *file = fopen(path, "rb");
	size_t count;

	assert(file);
	count = fread(buffer, 1, sizeof(tree), file);
	assert(!ferror(file) && feof(file) && !fclose(file));
	assert(count > 40 && !fdt_check_header(buffer) && count == fdt_totalsize(buffer));
}

static void check(void)
{
	const char *reason;

	input.node[TOPAZ_QUP] = node("/soc/qcom,qupv3_0_geni_se@4ac0000");
	input.gcc = fdt_get_phandle(tree, node("/soc/clock-controller@1400000"));
	input.gpio = fdt_get_phandle(tree, node("/soc/pinctrl@400000"));
	reason = topaz_radio_modem_check(tree, &board);
	if (reason) fprintf(stderr, "modem fixture rejected (%s)\n", reason);
	assert(!reason);
	reason = topaz_radio_bt_check(tree, &input, &board);
	if (reason) fprintf(stderr, "Bluetooth fixture rejected (%s)\n", reason);
	assert(!reason);
	reason = topaz_radio_wifi_check(tree, &board);
	if (reason) fprintf(stderr, "WLAN fixture rejected (%s)\n", reason);
	assert(!reason);
}

static void prepare(void)
{
	memcpy(tree, original, sizeof(tree));
	assert(!fdt_open_into(tree, tree, sizeof(tree)));
	memset(&input, 0, sizeof(input));
	memset(&board, 0, sizeof(board));
	check();
}

static const char *reason(unsigned int feature)
{
	if (feature == TOPAZ_RADIO_MODEM) return topaz_radio_modem_check(tree, &board);
	if (feature == TOPAZ_RADIO_BT) return topaz_radio_bt_check(tree, &input, &board);
	return topaz_radio_wifi_check(tree, &board);
}

static void bluetooth_reason(const char *expected)
{
	const char *actual = reason(TOPAZ_RADIO_BT);

	if (!actual || strcmp(actual, expected))
		fprintf(stderr, "Bluetooth reason %s, expected %s\n", actual ?: "none", expected);
	assert(actual && !strcmp(actual, expected));
}

static void bluetooth_rejections(void)
{
	static const struct { const char *path, *property, *reason; } fields[] = {
		{ TOPAZ_UART_PATH, "reg", "Bluetooth UART registers" },
		{ TOPAZ_UART_PATH, "clocks", "Bluetooth UART clocks" },
		{ TOPAZ_UART_PATH, "interrupts-extended", "Bluetooth UART interrupts" },
		{ TOPAZ_BT_PATH, "qca,bt-sw-ctrl-gpio", "Bluetooth control GPIO" },
	};
	static const char * const paths[] = { TOPAZ_BT_PATH, TOPAZ_UART_PATH };
	fdt32_t *value;
	unsigned int i, j, count;
	int len;

	for (i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
		prepare();
		assert(!fdt_del_node(tree, node(paths[i])));
		bluetooth_reason("Bluetooth node missing");
		prepare();
		assert(!fdt_setprop_string(tree, node(paths[i]), "status", "disabled"));
		bluetooth_reason("Bluetooth node disabled");
		prepare();
		assert(!fdt_setprop_string(tree, node(paths[i]), "compatible", "qcom,unknown"));
		bluetooth_reason("Bluetooth compatible");
	}
	prepare();
	input.gcc = 0;
	bluetooth_reason("Bluetooth UART providers");
	prepare();
	input.gpio = 0;
	bluetooth_reason("Bluetooth UART providers");
	prepare();
	input.node[TOPAZ_QUP] = node("/soc");
	bluetooth_reason("Bluetooth UART providers");
	prepare();
	assert(!fdt_setprop_string(tree, node("/soc/interrupt-controller@f200000"),
				  "status", "disabled"));
	bluetooth_reason("Bluetooth UART providers");
	for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		prepare();
		value = fdt_getprop_w(tree, node(fields[i].path), fields[i].property, &len);
		assert(value && len > 0 && !(len % 4));
		count = len / 4;
		for (j = 0; j < count; j++) {
			prepare();
			value = fdt_getprop_w(tree, node(fields[i].path), fields[i].property, NULL);
			value[j] ^= cpu_to_fdt32(1);
			bluetooth_reason(fields[i].reason);
		}
		prepare();
		assert(!fdt_delprop(tree, node(fields[i].path), fields[i].property));
		bluetooth_reason(fields[i].reason);
		prepare();
		assert(!fdt_setprop(tree, node(fields[i].path), fields[i].property, "x", 1));
		bluetooth_reason(fields[i].reason);
	}
	prepare();
	assert(fdt_add_subnode(tree, node(TOPAZ_UART_PATH), "occupied") >= 0);
	bluetooth_reason("Bluetooth UART already populated");
}

static void bluetooth_qcom(void)
{
	static const char * const rails[] = { "io", "xtal", "core", "pa" };
	static const unsigned int levels[][4] = { { 1700000, 1900000, 1, 0 },
		{ 1700000, 1900000, 1, 0 }, { 1304000, 1304000, 1, 0 },
		{ 3000000, 3312000, 1, 0 } };
	char old[64], name[64];
	fdt32_t values[4], handle;
	const fdt32_t *supply;
	unsigned int i, j;

	/* The locked bt/khaje-bt.dtsi overlay adds these beside the qca properties. */
	assert(!fdt_setprop_string(tree, node(TOPAZ_BT_PATH), "compatible", "qcom,wcn3990"));
	supply = fdt_getprop(tree, node(TOPAZ_BT_PATH), "qca,bt-sw-ctrl-gpio", NULL);
	assert(supply);
	memcpy(values, supply, 3 * sizeof(*values));
	assert(!fdt_setprop(tree, node(TOPAZ_BT_PATH), "qcom,bt-sw-ctrl-gpio", values, 3 * sizeof(*values)));
	for (i = 0; i < 4; i++) {
		snprintf(old, sizeof(old), "qca,bt-vdd-%s-supply", rails[i]);
		snprintf(name, sizeof(name), "qcom,bt-vdd-%s-supply", rails[i]);
		supply = fdt_getprop(tree, node(TOPAZ_BT_PATH), old, NULL);
		assert(supply);
		handle = *supply;
		assert(!fdt_setprop(tree, node(TOPAZ_BT_PATH), name, &handle, sizeof(handle)));
		snprintf(name, sizeof(name), "qcom,bt-vdd-%s-config", rails[i]);
		for (j = 0; j < 4; j++)
			values[j] = cpu_to_fdt32(levels[i][j]);
		assert(!fdt_setprop(tree, node(TOPAZ_BT_PATH), name, values, sizeof(values)));
	}
}

static void bluetooth_overlay_rejections(void)
{
	static const char * const properties[] = { "qcom,bt-sw-ctrl-gpio",
		"qcom,bt-vdd-io-supply", "qcom,bt-vdd-xtal-supply",
		"qcom,bt-vdd-core-supply", "qcom,bt-vdd-pa-supply",
		"qcom,bt-vdd-io-config", "qcom,bt-vdd-xtal-config",
		"qcom,bt-vdd-core-config", "qcom,bt-vdd-pa-config" };
	fdt32_t *value;
	unsigned int i, j, count;
	int length;

	prepare();
	bluetooth_qcom();
	assert(!reason(TOPAZ_RADIO_BT));
	for (i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) {
		prepare();
		bluetooth_qcom();
		value = fdt_getprop_w(tree, node(TOPAZ_BT_PATH), properties[i], &length);
		assert(value && length > 0 && !(length % 4));
		count = length / 4;
		for (j = 0; j < count; j++) {
			prepare();
			bluetooth_qcom();
			value = fdt_getprop_w(tree, node(TOPAZ_BT_PATH), properties[i], NULL);
			value[j] ^= cpu_to_fdt32(1);
			assert(reason(TOPAZ_RADIO_BT));
		}
		prepare();
		bluetooth_qcom();
		assert(!fdt_delprop(tree, node(TOPAZ_BT_PATH), properties[i]));
		assert(reason(TOPAZ_RADIO_BT));
		prepare();
		bluetooth_qcom();
		assert(!fdt_setprop(tree, node(TOPAZ_BT_PATH), properties[i], "x", 1));
		assert(reason(TOPAZ_RADIO_BT));
	}
	prepare();
	bluetooth_qcom();
	assert(!fdt_setprop(tree, node(TOPAZ_BT_PATH), "compatible",
			    "qcom,wcn3990\0qca,wcn3990", sizeof("qcom,wcn3990\0qca,wcn3990")));
	assert(reason(TOPAZ_RADIO_BT));
	prepare();
	assert(!fdt_setprop_string(tree, node(TOPAZ_BT_PATH), "compatible", "qcom,wcn3990"));
	assert(reason(TOPAZ_RADIO_BT));
}

static void mutations(void)
{
	static const struct { const char *path, *property; unsigned int feature; } fields[] = {
		{ TOPAZ_MODEM_PATH, "reg", TOPAZ_RADIO_MODEM },
		{ TOPAZ_MODEM_PATH, "clocks", TOPAZ_RADIO_MODEM },
		{ TOPAZ_MODEM_PATH, "interrupts-extended", TOPAZ_RADIO_MODEM },
		{ TOPAZ_MODEM_PATH, "qcom,smem-states", TOPAZ_RADIO_MODEM },
		{ "/soc/qcom,smp2p-modem", "qcom,smem", TOPAZ_RADIO_MODEM },
		{ "/soc/qcom,smp2p-modem", "mboxes", TOPAZ_RADIO_MODEM },
		{ TOPAZ_MODEM_PATH "/glink-edge", "interrupts", TOPAZ_RADIO_MODEM },
		{ TOPAZ_UART_PATH, "reg", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "clocks", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "interrupts-extended", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "pinctrl-0", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "pinctrl-1", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "pinctrl-2", TOPAZ_RADIO_BT },
		{ TOPAZ_UART_PATH, "pinctrl-3", TOPAZ_RADIO_BT },
		{ TOPAZ_BT_PATH, "qca,bt-sw-ctrl-gpio", TOPAZ_RADIO_BT },
		{ TOPAZ_BT_PATH, "qca,bt-vdd-core-voltage-level", TOPAZ_RADIO_BT },
		{ TOPAZ_BT_PATH, "qca,bt-vdd-pa-voltage-level", TOPAZ_RADIO_BT },
		{ TOPAZ_WIFI_PATH, "reg", TOPAZ_RADIO_WIFI },
		{ TOPAZ_WIFI_PATH, "interrupts", TOPAZ_RADIO_WIFI },
		{ TOPAZ_WIFI_PATH, "iommus", TOPAZ_RADIO_WIFI },
		{ TOPAZ_WIFI_PATH, "qcom,vdd-cx-mx-config", TOPAZ_RADIO_WIFI },
		{ "/soc/apps-smmu@0xc600000", "reg", TOPAZ_RADIO_WIFI },
	};
	fdt32_t *value;
	unsigned int i, j, count;
	int len;

	for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		prepare();
		value = fdt_getprop_w(tree, node(fields[i].path), fields[i].property, &len);
		assert(value && len > 0 && !(len % 4));
		count = len / 4;
		for (j = 0; j < count; j++) {
			prepare();
			value = fdt_getprop_w(tree, node(fields[i].path), fields[i].property, NULL);
			value[j] ^= cpu_to_fdt32(1);
			if (!reason(fields[i].feature)) fprintf(stderr, "mutation accepted %s %s %u\n", fields[i].path, fields[i].property, j);
			assert(reason(fields[i].feature));
		}
	}
	prepare();
	assert(!fdt_del_node(tree, node("/__symbols__")));
	check();
	prepare();
	assert(!fdt_setprop_string(tree, node(TOPAZ_BT_PATH), "compatible", "qca,unknown"));
	assert(reason(TOPAZ_RADIO_BT));
	assert(!reason(TOPAZ_RADIO_MODEM) && !reason(TOPAZ_RADIO_WIFI));
	prepare();
	assert(!fdt_setprop_string(tree, node(TOPAZ_WIFI_PATH), "status", "disabled"));
	assert(reason(TOPAZ_RADIO_WIFI));
	assert(!reason(TOPAZ_RADIO_MODEM));
	prepare();
	assert(!fdt_delprop(tree, node("/reserved-memory/wlan_msa_region@51900000"), "no-map"));
	assert(reason(TOPAZ_RADIO_WIFI));
	prepare();
	value = fdt_getprop_w(tree, node("/reserved-memory/wlan_msa_region@51900000"), "reg", NULL);
	value[0] = cpu_to_fdt32(1);
	assert(!reason(TOPAZ_RADIO_WIFI));
	value[3] ^= cpu_to_fdt32(1);
	assert(reason(TOPAZ_RADIO_WIFI));
	prepare();
	value = fdt_getprop_w(tree, node("/reserved-memory/wlan_msa_region@51900000"), "reg", NULL);
	value[1] = cpu_to_fdt32(0x4ab00000);
	assert(reason(TOPAZ_RADIO_WIFI) && reason(TOPAZ_RADIO_MODEM));
}

static void drop_vendor_properties(unsigned int mask)
{
	static const char * const uart[] = { "interrupts-extended", "dmas", "dma-names",
		"interconnects", "interconnect-names", "pinctrl-2", "pinctrl-3", "qcom,wrapper-core" };
	unsigned int i;

	if (mask & TOPAZ_RADIO_MODEM) {
		assert(!fdt_delprop(tree, node(TOPAZ_MODEM_PATH), "cx-supply"));
		assert(!fdt_delprop(tree, node(TOPAZ_MODEM_PATH), "reg-names"));
	}
	if (mask & TOPAZ_RADIO_BT)
		for (i = 0; i < sizeof(uart) / sizeof(uart[0]); i++)
			assert(!fdt_delprop(tree, node(TOPAZ_UART_PATH), uart[i]));
	if (mask & TOPAZ_RADIO_WIFI) {
		assert(!fdt_delprop(tree, node(TOPAZ_WIFI_PATH), "vdd-cx-mx-supply"));
		assert(!fdt_delprop(tree, node(TOPAZ_WIFI_PATH), "qcom,wlan-msa-fixed-region"));
	}
}

static void apply(const char *dtbo)
{
	unsigned int mask, live[7] = {}, i, handles[7];
	const char * const paths[] = { "/soc/rpm-glink/rpm-requests/clock-controller",
		"/soc/rpm-glink/rpm-requests/power-controller",
		"/soc/rpm-glink/rpm-requests/regulators/l8", "/soc/rpm-glink/rpm-requests/regulators/l9",
		"/soc/rpm-glink/rpm-requests/regulators/l16", "/soc/rpm-glink/rpm-requests/regulators/l17",
		"/soc/rpm-glink/rpm-requests/regulators/l23" };
	int error, provider, parent;

	for (mask = 1; mask <= 7; mask++) {
		prepare();
		load(dtbo, overlay);
		assert(topaz_radio_overlay(overlay, fdt_totalsize(overlay), mask, &board, live));
		drop_vendor_properties(mask);
		error = fdt_overlay_apply(tree, overlay);
		if (error) fprintf(stderr, "mask %u overlay error %s\n", mask, fdt_strerror(error));
		assert(!error);
		assert(!fdt_node_check_compatible(tree, node(TOPAZ_MODEM_PATH),
			mask & TOPAZ_RADIO_MODEM ? "qcom,sm6225-mpss-pas" : "qcom,khaje-modem-pas"));
		assert(!fdt_node_check_compatible(tree, node(TOPAZ_UART_PATH),
			mask & TOPAZ_RADIO_BT ? "xiaomi,topaz-geni-uart-fifo" : "qcom,msm-geni-serial-hs"));
		assert(!fdt_node_check_compatible(tree, node(TOPAZ_WIFI_PATH),
			mask & TOPAZ_RADIO_WIFI ? "qcom,sm6225-wcn3990-wifi" : "qcom,icnss"));
		if (mask & TOPAZ_RADIO_BT)
			assert(!topaz_fdt_available(tree, node(TOPAZ_BT_PATH)));
		if (mask & TOPAZ_RADIO_WIFI)
			assert(topaz_fdt_u32(tree, node(TOPAZ_WIFI_PATH), "memory-region", board.wlan_mem));
	}
	/* Reusing a live supplier must retain every phandle already held by clients. */
	prepare();
	for (i = 0; i < 7; i++) {
		provider = fdt_path_offset(tree, paths[i]);
		if (provider < 0) {
			char path[160], *name;

			strcpy(path, paths[i]); name = strrchr(path, 47); *name++ = 0;
			parent = node(path); provider = fdt_add_subnode(tree, parent, name); assert(provider >= 0);
		}
		handles[i] = live[i] = 1000 + i;
		assert(!fdt_setprop_u32(tree, provider, "phandle", live[i]));
	}
	load(dtbo, overlay);
	assert(topaz_radio_overlay(overlay, fdt_totalsize(overlay), 7, &board, live));
	drop_vendor_properties(7);
	assert(!fdt_overlay_apply(tree, overlay));
	for (i = 0; i < 7; i++)
		assert(fdt_get_phandle(tree, node(paths[i])) == handles[i]);
	assert(topaz_fdt_u32(tree, node(TOPAZ_UART_PATH "/bluetooth"), "vddio-supply", live[3]));
	assert(topaz_fdt_u32(tree, node(TOPAZ_WIFI_PATH), "vdd-1.3-rfa-supply", live[5]));
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	load(argv[1], original);
	bluetooth_overlay_rejections();
	bluetooth_rejections();
	mutations();
	apply(argv[2]);
	puts("Topaz radio FDT resource and production overlay tests passed");
	return 0;
}
