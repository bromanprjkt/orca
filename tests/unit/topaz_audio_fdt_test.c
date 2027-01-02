/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libfdt.h>
#include "topaz-audio-fdt.h"

static unsigned char tree[65536] __attribute__((aligned(8)));
static unsigned char original[65536] __attribute__((aligned(8)));
static unsigned char overlay[65536] __attribute__((aligned(8)));
static unsigned char overlay_original[65536] __attribute__((aligned(8)));
static unsigned char pas_original[65536] __attribute__((aligned(8)));
static unsigned int checks;
static const char *pas_path = "edge case", *pas_property = "none";
static int pas_byte = -1, pas_bit = -1;

static int node(const char *path)
{
	int offset = fdt_path_offset(tree, path);

	assert(offset >= 0);
	return offset;
}

static void add(const char *path)
{
	char parent[200], *last;
	int offset;

	assert(strlen(path) < sizeof(parent));
	strcpy(parent, path);
	last = strrchr(parent, '/');
	assert(last);
	*last = 0;
	offset = node(*parent ? parent : "/");
	assert(fdt_add_subnode(tree, offset, last + 1) >= 0);
}

static void string(const char *path, const char *name, const char *value)
{
	assert(!fdt_setprop_string(tree, node(path), name, value));
}

static void cells(const char *path, const char *name, const unsigned int *value, unsigned int count)
{
	fdt32_t encoded[16];
	unsigned int i;

	assert(count <= 16);
	for (i = 0; i < count; i++)
		encoded[i] = cpu_to_fdt32(value[i]);
	assert(!fdt_setprop(tree, node(path), name, encoded, count * 4));
}

static void scalar(const char *path, const char *name, unsigned int value)
{
	cells(path, name, &value, 1);
}

static void valid(void)
{
	struct topaz_audio_fdt board = {};
	const char *reason = topaz_audio_check(tree, &board);

	if (reason)
		fprintf(stderr, "GPR fixture rejected (%s)\n", reason);
	assert(!reason && board.iommu == 0x45);
	checks++;
}

static void invalid(void)
{
	struct topaz_audio_fdt board = {};

	assert(topaz_audio_check(tree, &board));
	checks++;
}

static void restore(void)
{
	memcpy(tree, original, sizeof(tree));
}

static void fixture(void)
{
	const unsigned int board_id[] = { 0x30022, 0 };
	const unsigned int msm_id[] = { 518, 0x10000 };
	const unsigned int splash[] = { 0, TOPAZ_FB_BASE, 0, TOPAZ_FB_RESERVED };
	const unsigned int pas_reg[] = { 0xab00000, 0x100 };
	const unsigned int intents[] = { 512, 20 };
	const unsigned int iommu[] = { 0x45, 0x1c1, 0 };
	const unsigned int mask[] = { 0, 0xf };
	const unsigned int pool[] = { 0x10000000, 0x10000000 };
	const unsigned int clocks[] = { 0x46, 0 };
	const char *smmu = "/soc/apps-smmu@0xc600000";
	const char *splash_path = "/reserved-memory/cont-splash-region";
	const char *child_types[] = { "qcom,spf_core", "qcom,audio-pkt", "qcom,audio_prm" };
	const unsigned int child_ids[] = { 3, 0x17, 7 };
	char path[200];
	unsigned int i;

	assert(!fdt_create_empty_tree(tree, sizeof(tree)));
	string("/", "compatible", "qcom,khaje");
	cells("/", "qcom,board-id", board_id, 2);
	cells("/", "qcom,msm-id", msm_id, 2);
	add("/reserved-memory");
	scalar("/reserved-memory", "#address-cells", 2);
	scalar("/reserved-memory", "#size-cells", 2);
	add(splash_path);
	string(splash_path, "label", "cont_splash_region");
	cells(splash_path, "reg", splash, 4);
	add("/soc");
	scalar("/soc", "#address-cells", 1);
	scalar("/soc", "#size-cells", 1);
	add(smmu);
	scalar(smmu, "phandle", 0x45);
	scalar(smmu, "#iommu-cells", 2);
	add(TOPAZ_AUDIO_PAS_PATH);
	string(TOPAZ_AUDIO_PAS_PATH, "compatible", "qcom,khaje-adsp-pas");
	cells(TOPAZ_AUDIO_PAS_PATH, "reg", pas_reg, 2);
	scalar(TOPAZ_AUDIO_PAS_PATH, "cx-supply", 0x47);
	scalar(TOPAZ_AUDIO_PAS_PATH, "mx-supply", 0x48);
	cells(TOPAZ_AUDIO_PAS_PATH, "clocks", clocks, 2);
	string(TOPAZ_AUDIO_PAS_PATH, "clock-names", "xo");
	add(TOPAZ_AUDIO_EDGE_PATH);
	scalar(TOPAZ_AUDIO_EDGE_PATH, "qcom,remote-pid", 2);
	string(TOPAZ_AUDIO_EDGE_PATH, "transport", "smem");
	string(TOPAZ_AUDIO_EDGE_PATH, "label", "adsp");
	string(TOPAZ_AUDIO_EDGE_PATH, "qcom,glink-label", "lpass");
	add(TOPAZ_AUDIO_GPR_PATH);
	string(TOPAZ_AUDIO_GPR_PATH, "compatible", "qcom,gpr");
	string(TOPAZ_AUDIO_GPR_PATH, "qcom,glink-channels", "adsp_apps");
	cells(TOPAZ_AUDIO_GPR_PATH, "qcom,intents", intents, 2);
	scalar(TOPAZ_AUDIO_GPR_PATH, "reg", 2);
	for (i = 0; i < 3; i++) {
		assert(snprintf(path, sizeof(path), "%s/%s", TOPAZ_AUDIO_GPR_PATH,
				topaz_audio_legacy_child(i)) < (int)sizeof(path));
		add(path);
		string(path, "compatible", child_types[i]);
		scalar(path, "reg", child_ids[i]);
	}
	string(TOPAZ_AUDIO_GPR_PATH "/audio-pkt", "qcom,audiopkt-ch-name", "apr_audio_svc");
	add("/soc/spf_core_platform");
	add(TOPAZ_AUDIO_ION_PATH);
	string(TOPAZ_AUDIO_ION_PATH, "compatible", "qcom,msm-audio-ion");
	scalar(TOPAZ_AUDIO_ION_PATH, "qcom,smmu-version", 2);
	assert(!fdt_setprop(tree, node(TOPAZ_AUDIO_ION_PATH), "qcom,smmu-enabled", NULL, 0));
	cells(TOPAZ_AUDIO_ION_PATH, "iommus", iommu, 3);
	cells(TOPAZ_AUDIO_ION_PATH, "qcom,smmu-sid-mask", mask, 2);
	cells(TOPAZ_AUDIO_ION_PATH, "qcom,iommu-dma-addr-pool", pool, 2);
	add("/soc/wcd937x-codec");
	string("/soc/wcd937x-codec", "compatible", "qcom,wcd937x-codec");
	scalar("/soc/wcd937x-codec", "qcom,cdc-micbias1-mv", 2700);
	memcpy(original, tree, sizeof(original));
	valid();
	assert(!topaz_audio_legacy_child(3));
	assert(!topaz_audio_legacy_child(~0U));
	assert(topaz_audio_check(tree, NULL));
	checks += 3;
}

static void mutations(void)
{
	static const struct { const char *path, *name; } properties[] = {
		{ "/", "qcom,board-id" },
		{ "/", "qcom,msm-id" },
		{ "/soc", "#address-cells" },
		{ "/soc", "#size-cells" },
		{ TOPAZ_AUDIO_PAS_PATH, "compatible" },
		{ TOPAZ_AUDIO_PAS_PATH, "reg" },
		{ TOPAZ_AUDIO_EDGE_PATH, "qcom,remote-pid" },
		{ TOPAZ_AUDIO_EDGE_PATH, "transport" },
		{ TOPAZ_AUDIO_EDGE_PATH, "label" },
		{ TOPAZ_AUDIO_EDGE_PATH, "qcom,glink-label" },
		{ TOPAZ_AUDIO_GPR_PATH, "compatible" },
		{ TOPAZ_AUDIO_GPR_PATH, "qcom,glink-channels" },
		{ TOPAZ_AUDIO_GPR_PATH, "qcom,intents" },
		{ TOPAZ_AUDIO_GPR_PATH, "reg" },
		{ TOPAZ_AUDIO_GPR_PATH "/spf_core", "compatible" },
		{ TOPAZ_AUDIO_GPR_PATH "/spf_core", "reg" },
		{ TOPAZ_AUDIO_GPR_PATH "/audio-pkt", "compatible" },
		{ TOPAZ_AUDIO_GPR_PATH "/audio-pkt", "reg" },
		{ TOPAZ_AUDIO_GPR_PATH "/audio-pkt", "qcom,audiopkt-ch-name" },
		{ TOPAZ_AUDIO_GPR_PATH "/q6prm", "compatible" },
		{ TOPAZ_AUDIO_GPR_PATH "/q6prm", "reg" },
		{ TOPAZ_AUDIO_ION_PATH, "compatible" },
		{ TOPAZ_AUDIO_ION_PATH, "qcom,smmu-version" },
		{ TOPAZ_AUDIO_ION_PATH, "qcom,smmu-sid-mask" },
		{ TOPAZ_AUDIO_ION_PATH, "qcom,iommu-dma-addr-pool" },
		{ TOPAZ_AUDIO_ION_PATH, "iommus" },
		{ "/soc/apps-smmu@0xc600000", "#iommu-cells" },
		{ "/soc/apps-smmu@0xc600000", "phandle" },
	};
	static const char * const unavailable[] = {
		"/", "/soc", TOPAZ_AUDIO_PAS_PATH, TOPAZ_AUDIO_EDGE_PATH,
		TOPAZ_AUDIO_GPR_PATH, TOPAZ_AUDIO_GPR_PATH "/spf_core",
		TOPAZ_AUDIO_GPR_PATH "/audio-pkt", TOPAZ_AUDIO_GPR_PATH "/q6prm",
		"/soc/spf_core_platform", TOPAZ_AUDIO_ION_PATH, "/soc/apps-smmu@0xc600000",
	};
	static const char * const forbidden[] = {
		"qcom,domain", "qcom,apr-domain", "qcom,smd-channels", "power-domains",
	};
	unsigned char bytes[128], *value;
	unsigned int i, bit;
	int length, j;

	for (i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) {
		restore();
		value = fdt_getprop_w(tree, node(properties[i].path), properties[i].name, &length);
		assert(value && length > 0 && length + 4 < (int)sizeof(bytes));
		memset(bytes, 0, sizeof(bytes));
		memcpy(bytes, value, length);
		for (j = 0; j < length; j++) {
			for (bit = 0; bit < 8; bit++) {
				value[j] ^= 1U << bit;
				invalid();
				value[j] ^= 1U << bit;
			}
		}
		for (j = 0; j <= length + 4; j++) {
			if (j == length)
				continue;
			restore();
			assert(!fdt_setprop(tree, node(properties[i].path), properties[i].name, bytes, j));
			invalid();
		}
		restore();
		assert(!fdt_delprop(tree, node(properties[i].path), properties[i].name));
		invalid();
	}
	for (i = 0; i < sizeof(unavailable) / sizeof(unavailable[0]); i++) {
		restore();
		string(unavailable[i], "status", "disabled");
		invalid();
	}
	for (i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); i++) {
		restore();
		assert(!fdt_setprop(tree, node(TOPAZ_AUDIO_GPR_PATH), forbidden[i], NULL, 0));
		invalid();
	}
	restore();
	string(TOPAZ_AUDIO_GPR_PATH, "status", "okay");
	valid();
	string(TOPAZ_AUDIO_GPR_PATH, "status", "ok");
	valid();
	string(TOPAZ_AUDIO_GPR_PATH, "status", "ok-extra");
	invalid();
	restore();
	add(TOPAZ_AUDIO_GPR_PATH "/extra");
	invalid();
	restore();
	add(TOPAZ_AUDIO_GPR_PATH "/spf_core/extra");
	invalid();
	restore();
	add(TOPAZ_AUDIO_EDGE_PATH "/duplicate");
	string(TOPAZ_AUDIO_EDGE_PATH "/duplicate", "qcom,glink-channels", "adsp_apps");
	invalid();
	restore();
	add(TOPAZ_AUDIO_EDGE_PATH "/duplicate");
	string(TOPAZ_AUDIO_EDGE_PATH "/duplicate", "compatible", "qcom,gpr");
	invalid();
	restore();
	scalar(TOPAZ_AUDIO_ION_PATH, "qcom,smmu-enabled", 1);
	invalid();
	restore();
	assert(!fdt_delprop(tree, node(TOPAZ_AUDIO_ION_PATH), "qcom,smmu-enabled"));
	invalid();
	restore();
	fdt_set_magic(tree, 0);
	invalid();
	restore();
	fdt_set_totalsize(tree, 0x200001);
	invalid();
	restore();
	valid();
	assert(!memcmp(tree, original, sizeof(tree)));
	checks++;
}

static void load_overlay(const char *path)
{
	FILE *file = fopen(path, "rb");
	size_t length;

	assert(file);
	length = fread(overlay, 1, sizeof(overlay), file);
	assert(!ferror(file) && feof(file));
	assert(!fclose(file));
	assert(length > 40 && !fdt_check_header(overlay));
	assert(length == fdt_totalsize(overlay));
	assert(!fdt_open_into(overlay, overlay, sizeof(overlay)));
	memcpy(overlay_original, overlay, sizeof(overlay));
}

static void overlay_mutations(void)
{
	static const struct { const char *path, *name; } properties[] = {
		{ "/fragment@0", "target-path" },
		{ "/fragment@0/__overlay__", "compatible" },
		{ "/fragment@0/__overlay__", "qcom,domain" },
		{ "/fragment@0/__overlay__", "qcom,glink-channels" },
		{ "/fragment@0/__overlay__", "qcom,intents" },
		{ "/fragment@0/__overlay__", "#address-cells" },
		{ "/fragment@0/__overlay__", "#size-cells" },
		{ "/fragment@0/__overlay__/service@1", "compatible" },
		{ "/fragment@0/__overlay__/service@1", "reg" },
		{ "/fragment@0/__overlay__/service@1", "#sound-dai-cells" },
		{ "/fragment@0/__overlay__/service@2", "compatible" },
		{ "/fragment@0/__overlay__/service@2", "reg" },
		{ "/fragment@0/__overlay__/service@2/clock-controller", "compatible" },
		{ "/fragment@0/__overlay__/service@2/clock-controller", "#clock-cells" },
		{ "/fragment@0/__overlay__/service@1/dais", "compatible" },
		{ "/fragment@0/__overlay__/service@1/dais", "status" },
		{ "/fragment@0/__overlay__/service@1/dais", "iommus" },
		{ "/fragment@0/__overlay__/service@1/bedais", "compatible" },
		{ "/fragment@0/__overlay__/service@1/bedais", "status" },
		{ "/fragment@0/__overlay__/service@1/bedais", "#sound-dai-cells" },
		{ "/fragment@1", "target-path" },
		{ "/fragment@1/__overlay__", "compatible" },
		{ "/fragment@1/__overlay__", "clocks" },
		{ "/fragment@1/__overlay__", "power-domains" },
		{ "/fragment@1/__overlay__", "power-domain-names" },
		{ "/fragment@1/__overlay__", "interrupts-extended" },
		{ "/fragment@1/__overlay__", "interrupt-names" },
	};
	struct topaz_audio_fdt board = { .iommu = 0x45 }, empty = {};
	unsigned char bytes[128], *value;
	unsigned int i, bit;
	int length, j, n;

	assert(!topaz_audio_overlay(overlay, NULL));
	assert(!topaz_audio_overlay(overlay, &empty));
	checks += 2;
	for (i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) {
		memcpy(overlay, overlay_original, sizeof(overlay));
		n = fdt_path_offset(overlay, properties[i].path);
		assert(n >= 0);
		value = fdt_getprop_w(overlay, n, properties[i].name, &length);
		assert(value && length > 0 && length + 4 < (int)sizeof(bytes));
		memset(bytes, 0, sizeof(bytes));
		memcpy(bytes, value, length);
		for (j = 0; j < length; j++) {
			for (bit = 0; bit < 8; bit++) {
				value[j] ^= 1U << bit;
				assert(!topaz_audio_overlay(overlay, &board));
				checks++;
				value[j] ^= 1U << bit;
			}
		}
		for (j = 0; j <= length + 4; j++) {
			if (j == length)
				continue;
			memcpy(overlay, overlay_original, sizeof(overlay));
			n = fdt_path_offset(overlay, properties[i].path);
			assert(!fdt_setprop(overlay, n, properties[i].name, bytes, j));
			assert(!topaz_audio_overlay(overlay, &board));
			checks++;
		}
	}
}

static void apply_overlay(void)
{
	static const char * const passthrough[] = {
		"compatible", "reg", "cx-supply", "mx-supply", "clocks", "clock-names",
	};
	struct topaz_audio_fdt board = {};
	const unsigned int iommu[] = { 0x45, 0x1c1, 0 };
	const void *before, *after;
	char path[200];
	unsigned int i;
	int length_before, length_after, source;

	restore();
	assert(!topaz_audio_check(tree, &board));
	memcpy(overlay, overlay_original, sizeof(overlay));
	assert(topaz_audio_overlay(overlay, &board));
	assert(!memcmp(tree, original, sizeof(tree)));
	for (i = 0; i < 3; i++) {
		assert(snprintf(path, sizeof(path), "%s/%s", TOPAZ_AUDIO_GPR_PATH,
				topaz_audio_legacy_child(i)) < (int)sizeof(path));
		assert(!fdt_del_node(tree, node(path)));
	}
	assert(!fdt_delprop(tree, node(TOPAZ_AUDIO_GPR_PATH), "reg"));
	assert(!fdt_overlay_apply(tree, overlay));
	assert(topaz_fdt_u32(tree, node(TOPAZ_AUDIO_GPR_PATH), "qcom,domain", 2));
	assert(topaz_fdt_u32(tree, node(TOPAZ_AUDIO_GPR_PATH "/service@1"), "reg", 1));
	assert(topaz_fdt_u32(tree, node(TOPAZ_AUDIO_GPR_PATH "/service@2"), "reg", 2));
	assert(topaz_audio_string(tree, node(TOPAZ_AUDIO_GPR_PATH "/service@1/dais"),
				  "status", "disabled"));
	assert(topaz_audio_string(tree, node(TOPAZ_AUDIO_GPR_PATH "/service@1/bedais"),
				  "status", "disabled"));
	assert(topaz_input_cells(tree, node(TOPAZ_AUDIO_GPR_PATH "/service@1/dais"),
				"iommus", iommu, 3));
	assert(!fdt_getprop(tree, node(TOPAZ_AUDIO_GPR_PATH), "reg", NULL));
	source = fdt_path_offset(original, TOPAZ_AUDIO_PAS_PATH);
	assert(source >= 0);
	for (i = 0; i < sizeof(passthrough) / sizeof(passthrough[0]); i++) {
		before = fdt_getprop(original, source, passthrough[i], &length_before);
		after = fdt_getprop(tree, node(TOPAZ_AUDIO_PAS_PATH), passthrough[i], &length_after);
		assert(before && after && length_before == length_after);
		assert(!memcmp(before, after, length_before));
		checks++;
	}
	assert(topaz_fdt_u32(tree, node("/soc/wcd937x-codec"), "qcom,cdc-micbias1-mv", 2700));
	assert(topaz_audio_string(tree, node("/soc/wcd937x-codec"), "compatible",
				  "qcom,wcd937x-codec"));
	assert(topaz_input_cells(tree, node(TOPAZ_AUDIO_ION_PATH), "iommus", iommu, 3));
	checks += 14;
}

static void pas_valid(void)
{
	struct topaz_audio_fdt board = {};
	const char *reason = topaz_audio_pas_check(tree, &board);

	if (reason)
		fprintf(stderr, "ADSP PAS fixture rejected (%s)\n", reason);
	assert(!reason && board.pas_memory == 0x52 && board.pas_gic == 0x50 &&
	       board.pas_input == 0x53 && board.pas_output == 0x54 && !board.rpmcc && !board.rpmpd);
	checks++;
}

static void pas_invalid(void)
{
	struct topaz_audio_fdt board = {};

	if (!topaz_audio_pas_check(tree, &board)) {
		fprintf(stderr, "ADSP mutation accepted at %s %s byte %d bit %d\n",
			pas_path, pas_property, pas_byte, pas_bit);
		abort();
	}
	assert(!board.pas_memory && !board.pas_input && !board.pas_gic);
	checks++;
}

static void pas_fixture(void)
{
	const unsigned int memory[] = { 0, 0x53800000, 0, 0x1e00000 };
	const unsigned int smem[] = { 443, 429 }, irq[] = { 0, 279, 1 };
	const unsigned int mbox[] = { 0x51, 10 }, edge_mbox[] = { 0x51, 8 };
	const unsigned int edge_irq[] = { 0, 277, 1 }, vote[] = { 384, 0 };
	const unsigned int extended[] = { 0x50, 0, 282, 1, 0x53, 0, 0,
					0x53, 2, 0, 0x53, 1, 0, 0x53, 3, 0 };
	const unsigned int states[] = { 0x54, 0 };
	const char names[] = "wdog\0fatal\0handover\0ready\0stop-ack";
	const char rail_names[] = "cx\0mx";
	const char *smp2p = "/soc/qcom,smp2p-adsp";
	const char *resources[] = { "/soc/regulator-ldoa3", "/soc/regulator-ldoa2" };
	const char *rails[] = { "/soc/regulator-ldoa3/level", "/soc/regulator-ldoa2/level" };
	unsigned int i;

	restore();
	add("/soc/gic");
	string("/soc/gic", "compatible", "arm,gic-v3");
	scalar("/soc/gic", "phandle", 0x50);
	scalar("/soc/gic", "#interrupt-cells", 3);
	scalar("/soc", "interrupt-parent", 0x50);
	add("/soc/apcs");
	string("/soc/apcs", "compatible", "qcom,bengal-apcs-hmss-global");
	scalar("/soc/apcs", "phandle", 0x51);
	scalar("/soc/apcs", "#mbox-cells", 1);
	add("/soc/rpmcc");
	string("/soc/rpmcc", "compatible", "qcom,rpmcc-khaje");
	scalar("/soc/rpmcc", "phandle", 0x46);
	scalar("/soc/rpmcc", "#clock-cells", 1);
	add("/reserved-memory/adsp");
	scalar("/reserved-memory/adsp", "phandle", 0x52);
	assert(!fdt_setprop(tree, node("/reserved-memory/adsp"), "no-map", NULL, 0));
	cells("/reserved-memory/adsp", "reg", memory, 4);
	scalar(TOPAZ_AUDIO_PAS_PATH, "memory-region", 0x52);
	add(smp2p);
	string(smp2p, "compatible", "qcom,smp2p");
	cells(smp2p, "qcom,smem", smem, 2);
	cells(smp2p, "interrupts", irq, 3);
	cells(smp2p, "mboxes", mbox, 2);
	scalar(smp2p, "qcom,local-pid", 0);
	scalar(smp2p, "qcom,remote-pid", 2);
	add("/soc/qcom,smp2p-adsp/slave-kernel");
	string("/soc/qcom,smp2p-adsp/slave-kernel", "qcom,entry-name", "slave-kernel");
	scalar("/soc/qcom,smp2p-adsp/slave-kernel", "phandle", 0x53);
	scalar("/soc/qcom,smp2p-adsp/slave-kernel", "#interrupt-cells", 2);
	assert(!fdt_setprop(tree, node("/soc/qcom,smp2p-adsp/slave-kernel"),
			   "interrupt-controller", NULL, 0));
	add("/soc/qcom,smp2p-adsp/master-kernel");
	string("/soc/qcom,smp2p-adsp/master-kernel", "qcom,entry-name", "master-kernel");
	scalar("/soc/qcom,smp2p-adsp/master-kernel", "phandle", 0x54);
	scalar("/soc/qcom,smp2p-adsp/master-kernel", "#qcom,smem-state-cells", 1);
	cells(TOPAZ_AUDIO_PAS_PATH, "interrupts-extended", extended, 16);
	assert(!fdt_setprop(tree, node(TOPAZ_AUDIO_PAS_PATH), "interrupt-names", names, sizeof(names)));
	cells(TOPAZ_AUDIO_PAS_PATH, "qcom,smem-states", states, 2);
	string(TOPAZ_AUDIO_PAS_PATH, "qcom,smem-state-names", "stop");
	cells(TOPAZ_AUDIO_PAS_PATH, "qcom,vdd_lpi_cx-uV-uA", vote, 2);
	cells(TOPAZ_AUDIO_PAS_PATH, "mx-uV-uA", vote, 2);
	assert(!fdt_setprop(tree, node(TOPAZ_AUDIO_PAS_PATH), "reg-names", rail_names, sizeof(rail_names)));
	cells(TOPAZ_AUDIO_EDGE_PATH, "mboxes", edge_mbox, 2);
	cells(TOPAZ_AUDIO_EDGE_PATH, "interrupts", edge_irq, 3);
	for (i = 0; i < 2; i++) {
		add(resources[i]);
		string(resources[i], "compatible", "qcom,rpm-smd-regulator-resource");
		string(resources[i], "qcom,resource-name", i ? "rwlm" : "rwlc");
		scalar(resources[i], "qcom,resource-id", 0);
		add(rails[i]);
		string(rails[i], "compatible", "qcom,rpm-smd-regulator");
		string(rails[i], "regulator-name", i ? "pm6125_l2_level" : "pm6125_l3_level");
		scalar(rails[i], "phandle", 0x47 + i);
		scalar(rails[i], "qcom,set", 3);
		scalar(rails[i], "regulator-min-microvolt", 16);
		scalar(rails[i], "regulator-max-microvolt", 512);
		assert(!fdt_setprop(tree, node(rails[i]), "qcom,use-voltage-level", NULL, 0));
	}
	memcpy(pas_original, tree, sizeof(tree));
	pas_valid();
}

static void pas_mutations(void)
{
	static const struct { const char *path, *name; } properties[] = {
		{ TOPAZ_AUDIO_PAS_PATH, "compatible" }, { TOPAZ_AUDIO_PAS_PATH, "reg" },
		{ TOPAZ_AUDIO_PAS_PATH, "reg-names" }, { TOPAZ_AUDIO_PAS_PATH, "cx-supply" },
		{ TOPAZ_AUDIO_PAS_PATH, "mx-supply" }, { TOPAZ_AUDIO_PAS_PATH, "qcom,vdd_lpi_cx-uV-uA" },
		{ TOPAZ_AUDIO_PAS_PATH, "mx-uV-uA" }, { TOPAZ_AUDIO_PAS_PATH, "memory-region" },
		{ TOPAZ_AUDIO_PAS_PATH, "clocks" }, { TOPAZ_AUDIO_PAS_PATH, "clock-names" },
		{ TOPAZ_AUDIO_PAS_PATH, "interrupts-extended" }, { TOPAZ_AUDIO_PAS_PATH, "interrupt-names" },
		{ TOPAZ_AUDIO_PAS_PATH, "qcom,smem-states" }, { TOPAZ_AUDIO_PAS_PATH, "qcom,smem-state-names" },
		{ TOPAZ_AUDIO_EDGE_PATH, "label" }, { TOPAZ_AUDIO_EDGE_PATH, "qcom,remote-pid" },
		{ TOPAZ_AUDIO_EDGE_PATH, "interrupts" }, { TOPAZ_AUDIO_EDGE_PATH, "mboxes" },
		{ "/soc/gic", "#interrupt-cells" }, { "/soc/apcs", "#mbox-cells" },
		{ "/soc/rpmcc", "#clock-cells" },
		{ "/soc/qcom,smp2p-adsp", "compatible" }, { "/soc/qcom,smp2p-adsp", "qcom,smem" },
		{ "/soc/qcom,smp2p-adsp", "interrupts" }, { "/soc/qcom,smp2p-adsp", "mboxes" },
		{ "/soc/qcom,smp2p-adsp", "qcom,local-pid" }, { "/soc/qcom,smp2p-adsp", "qcom,remote-pid" },
		{ "/soc/qcom,smp2p-adsp/slave-kernel", "phandle" },
		{ "/soc/qcom,smp2p-adsp/slave-kernel", "#interrupt-cells" },
		{ "/soc/qcom,smp2p-adsp/slave-kernel", "qcom,entry-name" },
		{ "/soc/qcom,smp2p-adsp/master-kernel", "phandle" },
		{ "/soc/qcom,smp2p-adsp/master-kernel", "#qcom,smem-state-cells" },
		{ "/soc/qcom,smp2p-adsp/master-kernel", "qcom,entry-name" },
		{ "/soc/regulator-ldoa3", "compatible" }, { "/soc/regulator-ldoa3", "qcom,resource-name" },
		{ "/soc/regulator-ldoa3", "qcom,resource-id" },
		{ "/soc/regulator-ldoa2", "compatible" }, { "/soc/regulator-ldoa2", "qcom,resource-name" },
		{ "/soc/regulator-ldoa2", "qcom,resource-id" },
		{ "/soc/regulator-ldoa3/level", "compatible" }, { "/soc/regulator-ldoa3/level", "regulator-name" },
		{ "/soc/regulator-ldoa3/level", "qcom,set" },
		{ "/soc/regulator-ldoa3/level", "regulator-min-microvolt" },
		{ "/soc/regulator-ldoa3/level", "regulator-max-microvolt" },
		{ "/soc/regulator-ldoa2/level", "compatible" }, { "/soc/regulator-ldoa2/level", "regulator-name" },
		{ "/soc/regulator-ldoa2/level", "qcom,set" },
		{ "/soc/regulator-ldoa2/level", "regulator-min-microvolt" },
		{ "/soc/regulator-ldoa2/level", "regulator-max-microvolt" },
	};
	const char *unavailable[] = { TOPAZ_AUDIO_PAS_PATH, TOPAZ_AUDIO_EDGE_PATH,
		"/soc/gic", "/soc/apcs", "/soc/rpmcc", "/soc/qcom,smp2p-adsp",
		"/soc/qcom,smp2p-adsp/master-kernel", "/soc/qcom,smp2p-adsp/slave-kernel",
		"/soc/regulator-ldoa3", "/soc/regulator-ldoa3/level",
		"/soc/regulator-ldoa2", "/soc/regulator-ldoa2/level", "/reserved-memory/adsp" };
	const char *booleans[] = { "/reserved-memory/adsp", "/soc/qcom,smp2p-adsp/slave-kernel",
		"/soc/regulator-ldoa3/level", "/soc/regulator-ldoa2/level" };
	const char *boolean_names[] = { "no-map", "interrupt-controller", "qcom,use-voltage-level", "qcom,use-voltage-level" };
	const char *forbidden[] = { "power-domains", "iommus", "firmware-name" };
	const unsigned int moved[] = { 1, 0x23800000, 0, 0x1e00000 };
	const unsigned int resized[] = { 0, 0x53800000, 0, 0x2300000 };
	const unsigned int empty[] = { 0, 0x53800000, 0, 0 };
	const unsigned int unaligned_size[] = { 0, 0x53800000, 0, 0x2300001 };
	const unsigned int overlap[] = { 0, 0x54000000, 0, 0x1000 };
	const unsigned int malformed[] = { 0, 0x23800001, 0, 0x1e00000 };
	unsigned char bytes[128], *value;
	unsigned int i, bit;
	int length, j;

	for (i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) {
		pas_path = properties[i].path;
		pas_property = properties[i].name;
		memcpy(tree, pas_original, sizeof(tree));
		value = fdt_getprop_w(tree, node(properties[i].path), properties[i].name, &length);
		assert(value && length > 0 && length + 4 < (int)sizeof(bytes));
		memset(bytes, 0, sizeof(bytes));
		memcpy(bytes, value, length);
		for (j = 0; j < length; j++) {
			for (bit = 0; bit < 8; bit++) {
				pas_byte = j;
				pas_bit = bit;
				value[j] ^= 1U << bit;
				pas_invalid();
				value[j] ^= 1U << bit;
			}
		}
		for (j = 0; j <= length + 4; j++) {
			if (j == length)
				continue;
			memcpy(tree, pas_original, sizeof(tree));
			assert(!fdt_setprop(tree, node(properties[i].path), properties[i].name, bytes, j));
			pas_invalid();
		}
		memcpy(tree, pas_original, sizeof(tree));
		assert(!fdt_delprop(tree, node(properties[i].path), properties[i].name));
		pas_invalid();
	}
	for (i = 0; i < sizeof(unavailable) / sizeof(unavailable[0]); i++) {
		memcpy(tree, pas_original, sizeof(tree));
		string(unavailable[i], "status", "disabled");
		pas_invalid();
	}
	for (i = 0; i < sizeof(booleans) / sizeof(booleans[0]); i++) {
		memcpy(tree, pas_original, sizeof(tree));
		assert(!fdt_delprop(tree, node(booleans[i]), boolean_names[i]));
		pas_invalid();
		memcpy(tree, pas_original, sizeof(tree));
		scalar(booleans[i], boolean_names[i], 1);
		pas_invalid();
	}
	for (i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); i++) {
		memcpy(tree, pas_original, sizeof(tree));
		scalar(TOPAZ_AUDIO_PAS_PATH, forbidden[i], 1);
		pas_invalid();
	}
	memcpy(tree, pas_original, sizeof(tree));
	cells("/reserved-memory/adsp", "reg", moved, 4);
	pas_valid();
	memcpy(tree, pas_original, sizeof(tree));
	cells("/reserved-memory/adsp", "reg", resized, 4);
	pas_valid();
	memcpy(tree, pas_original, sizeof(tree));
	cells("/reserved-memory/adsp", "reg", empty, 4);
	pas_invalid();
	memcpy(tree, pas_original, sizeof(tree));
	cells("/reserved-memory/adsp", "reg", unaligned_size, 4);
	pas_invalid();
	memcpy(tree, pas_original, sizeof(tree));
	cells("/reserved-memory/adsp", "reg", malformed, 4);
	pas_invalid();
	memcpy(tree, pas_original, sizeof(tree));
	add("/reserved-memory/overlap");
	cells("/reserved-memory/overlap", "reg", overlap, 4);
	pas_invalid();
	memcpy(tree, pas_original, sizeof(tree));
	assert(!fdt_setprop(tree, node("/reserved-memory/adsp"), "reusable", NULL, 0));
	pas_invalid();
	memcpy(tree, pas_original, sizeof(tree));
	assert(!topaz_audio_pas_check(tree, &(struct topaz_audio_fdt){}));
	assert(topaz_audio_pas_check(tree, NULL));
	checks += 2;
}

static void pas_apply_overlay(void)
{
	struct topaz_audio_fdt board = {}, partial;
	const unsigned int clocks[] = { 0x60, 0 }, domains[] = { 0x61, 6, 0x61, 7 };
	const unsigned int extended[] = { 0x50, 0, 282, 1, 0x53, 0, 1, 0x53, 1, 1,
					0x53, 2, 1, 0x53, 3, 1 };
	const unsigned int state[] = { 0x54, 0 }, memory[] = { 0, 0x53800000, 0, 0x1e00000 };
	const char *removed[] = { "cx-supply", "mx-supply", "reg-names", "qcom,vdd_lpi_cx-uV-uA", "mx-uV-uA" };
	char path[200];
	unsigned int i;
	int owner;

	memcpy(tree, pas_original, sizeof(tree));
	assert(!topaz_audio_check(tree, &board));
	assert(!topaz_audio_pas_check(tree, &board));
	partial = board;
	memcpy(overlay, overlay_original, sizeof(overlay));
	assert(!topaz_audio_overlay(overlay, &partial));
	board.rpmcc = 0x60;
	board.rpmpd = 0x61;
	memcpy(overlay, overlay_original, sizeof(overlay));
	assert(topaz_audio_overlay(overlay, &board));
	assert(!memcmp(tree, pas_original, sizeof(tree)));
	for (i = 0; i < 3; i++) {
		assert(snprintf(path, sizeof(path), "%s/%s", TOPAZ_AUDIO_GPR_PATH,
				topaz_audio_legacy_child(i)) < (int)sizeof(path));
		assert(!fdt_del_node(tree, node(path)));
	}
	assert(!fdt_delprop(tree, node(TOPAZ_AUDIO_GPR_PATH), "reg"));
	for (i = 0; i < sizeof(removed) / sizeof(removed[0]); i++)
		assert(!fdt_delprop(tree, node(TOPAZ_AUDIO_PAS_PATH), removed[i]));
	assert(!fdt_overlay_apply(tree, overlay));
	owner = node(TOPAZ_AUDIO_PAS_PATH);
	assert(topaz_audio_string(tree, owner, "compatible", "qcom,sm6225-adsp-pas"));
	assert(topaz_input_cells(tree, owner, "clocks", clocks, 2));
	assert(topaz_input_cells(tree, owner, "power-domains", domains, 4));
	assert(topaz_input_cells(tree, owner, "interrupts-extended", extended, 16));
	assert(topaz_input_cells(tree, owner, "qcom,smem-states", state, 2));
	assert(topaz_fdt_u32(tree, owner, "memory-region", 0x52));
	assert(topaz_input_cells(tree, node("/reserved-memory/adsp"), "reg", memory, 4));
	assert(!fdt_getprop(tree, owner, "firmware-name", NULL));
	for (i = 0; i < sizeof(removed) / sizeof(removed[0]); i++)
		assert(!fdt_getprop(tree, owner, removed[i], NULL));
	assert(topaz_audio_string(tree, node(TOPAZ_AUDIO_GPR_PATH "/service@1/dais"), "status", "disabled"));
	assert(topaz_audio_string(tree, node(TOPAZ_AUDIO_GPR_PATH "/service@1/bedais"), "status", "disabled"));
	assert(topaz_fdt_u32(tree, node("/soc/wcd937x-codec"), "qcom,cdc-micbias1-mv", 2700));
	checks += 18;
}

int main(int argc, char **argv)
{
	FILE *file;

	assert(argc == 2 || argc == 3);
	fixture();
	mutations();
	load_overlay(argv[1]);
	overlay_mutations();
	apply_overlay();
	if (argc == 3) {
		assert(!fdt_pack(tree));
		file = fopen(argv[2], "wb");
		assert(file);
		assert(fwrite(tree, 1, fdt_totalsize(tree), file) == fdt_totalsize(tree));
		assert(!fclose(file));
	}
	pas_fixture();
	pas_mutations();
	pas_apply_overlay();
	printf("GPR fixture passed %u checks\n", checks);
	return 0;
}
