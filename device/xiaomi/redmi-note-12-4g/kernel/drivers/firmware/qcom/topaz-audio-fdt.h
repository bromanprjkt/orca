/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_AUDIO_FDT_H
#define ORCA_TOPAZ_AUDIO_FDT_H

#include "topaz-ufs-fdt.h"

#define TOPAZ_AUDIO_PAS_PATH "/soc/remoteproc-adsp@ab00000"
#define TOPAZ_AUDIO_EDGE_PATH TOPAZ_AUDIO_PAS_PATH "/glink-edge"
#define TOPAZ_AUDIO_GPR_PATH TOPAZ_AUDIO_EDGE_PATH "/qcom,gpr"
#define TOPAZ_AUDIO_ION_PATH "/soc/spf_core_platform/qcom,msm-audio-ion"

struct topaz_audio_fdt {
	unsigned int iommu;
	unsigned int pas_memory, pas_gic, pas_input, pas_output, rpmcc, rpmpd;
};

static inline const char *topaz_audio_legacy_child(unsigned int index)
{
	static const char * const names[] = { "spf_core", "audio-pkt", "q6prm" };

	return index < 3 ? names[index] : NULL;
}

static inline int topaz_audio_string(const void *fdt, int node, const char *name,
				    const char *wanted)
{
	int length;
	const char *value = fdt_getprop(fdt, node, name, &length);

	return value && length == (int)strlen(wanted) + 1 &&
	       !memcmp(value, wanted, length);
}

static inline const char *topaz_audio_check(const void *fdt, struct topaz_audio_fdt *out)
{
	static const unsigned int pas_reg[] = { 0xab00000, 0x100 };
	static const unsigned int intents[] = { 0x200, 20 };
	static const unsigned int service_id[] = { 3, 0x17, 7 };
	static const char * const types[] = {
		"qcom,spf_core", "qcom,audio-pkt", "qcom,audio_prm",
	};
	static const unsigned int pool[] = { 0x10000000, 0x10000000 };
	static const unsigned int mask[] = { 0, 0xf };
	const fdt32_t *iommu;
	int soc, pas, edge, gpr, ion, smmu, child, length;
	unsigned int i, count = 0;

	if (!out || !topaz_bootfb_fdt(fdt))
		return "board identity";
	soc = fdt_path_offset(fdt, "/soc");
	pas = fdt_path_offset(fdt, TOPAZ_AUDIO_PAS_PATH);
	edge = fdt_path_offset(fdt, TOPAZ_AUDIO_EDGE_PATH);
	gpr = fdt_path_offset(fdt, TOPAZ_AUDIO_GPR_PATH);
	if (soc < 0 || pas < 0 || edge < 0 || gpr < 0 ||
	    !topaz_fdt_u32(fdt, soc, "#address-cells", 1) ||
	    !topaz_fdt_u32(fdt, soc, "#size-cells", 1) ||
	    !topaz_input_available(fdt, gpr) ||
	    !topaz_audio_string(fdt, pas, "compatible", "qcom,khaje-adsp-pas") ||
	    !topaz_input_cells(fdt, pas, "reg", pas_reg, 2))
		return "ADSP owner";
	if (!topaz_fdt_u32(fdt, edge, "qcom,remote-pid", 2) ||
	    !topaz_audio_string(fdt, edge, "transport", "smem") ||
	    !topaz_audio_string(fdt, edge, "label", "adsp") ||
	    !topaz_audio_string(fdt, edge, "qcom,glink-label", "lpass"))
		return "ADSP GLink edge";
	if (!topaz_audio_string(fdt, gpr, "compatible", "qcom,gpr") ||
	    !topaz_audio_string(fdt, gpr, "qcom,glink-channels", "adsp_apps") ||
	    !topaz_fdt_u32(fdt, gpr, "reg", 2) ||
	    !topaz_input_cells(fdt, gpr, "qcom,intents", intents, 2) ||
	    fdt_getprop(fdt, gpr, "qcom,domain", NULL) ||
	    fdt_getprop(fdt, gpr, "qcom,apr-domain", NULL) ||
	    fdt_getprop(fdt, gpr, "qcom,smd-channels", NULL) ||
	    fdt_getprop(fdt, gpr, "power-domains", NULL))
		return "GPR transport";
	fdt_for_each_subnode(child, fdt, edge) {
		if (child != gpr &&
		    (!fdt_node_check_compatible(fdt, child, "qcom,gpr") ||
		     fdt_stringlist_search(fdt, child, "qcom,glink-channels", "adsp_apps") >= 0))
			return "duplicate GPR transport";
	}
	for (i = 0; i < 3; i++) {
		child = fdt_subnode_offset(fdt, gpr, topaz_audio_legacy_child(i));
		if (child < 0 || !topaz_fdt_available(fdt, child) ||
		    !topaz_audio_string(fdt, child, "compatible", types[i]) ||
		    !topaz_fdt_u32(fdt, child, "reg", service_id[i]) ||
		    fdt_first_subnode(fdt, child) != -FDT_ERR_NOTFOUND)
			return "legacy GPR services";
	}
	child = fdt_subnode_offset(fdt, gpr, "audio-pkt");
	if (!topaz_audio_string(fdt, child, "qcom,audiopkt-ch-name", "apr_audio_svc"))
		return "legacy audio packet channel";
	fdt_for_each_subnode(child, fdt, gpr)
		count++;
	if (count != 3)
		return "unexpected GPR service";
	ion = fdt_path_offset(fdt, TOPAZ_AUDIO_ION_PATH);
	if (ion < 0 || !topaz_input_available(fdt, ion) ||
	    !topaz_audio_string(fdt, ion, "compatible", "qcom,msm-audio-ion") ||
	    !topaz_fdt_u32(fdt, ion, "qcom,smmu-version", 2) ||
	    !fdt_getprop(fdt, ion, "qcom,smmu-enabled", &length) || length ||
	    !topaz_input_cells(fdt, ion, "qcom,smmu-sid-mask", mask, 2) ||
	    !topaz_input_cells(fdt, ion, "qcom,iommu-dma-addr-pool", pool, 2))
		return "audio DMA reference";
	iommu = fdt_getprop(fdt, ion, "iommus", &length);
	if (!iommu || length != 12 || !fdt32_to_cpu(iommu[0]) ||
	    fdt32_to_cpu(iommu[1]) != 0x1c1 || fdt32_to_cpu(iommu[2]))
		return "audio IOMMU reference";
	smmu = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(iommu[0]));
	if (smmu < 0 || smmu != fdt_path_offset(fdt, "/soc/apps-smmu@0xc600000") ||
	    !topaz_fdt_u32(fdt, smmu, "#iommu-cells", 2) ||
	    !topaz_input_available(fdt, smmu))
		return "audio IOMMU provider";
	out->iommu = fdt32_to_cpu(iommu[0]);
	return NULL;
}

/* ABL owns the reservation extent. PAS validates each segment against it. */
static inline const char *topaz_audio_pas_memory(const void *fdt, int consumer,
					       unsigned int *result)
{
	unsigned long long base, size, other_base, other_size;
	const fdt32_t *value;
	unsigned int handle;
	int node, parent, other, len, i;

	value = fdt_getprop(fdt, consumer, "memory-region", &len);
	if (!value || len != 4 || !fdt32_to_cpu(*value))
		return "ADSP reservation reference";
	handle = fdt32_to_cpu(*value);
	node = fdt_node_offset_by_phandle(fdt, handle);
	parent = fdt_path_offset(fdt, "/reserved-memory");
	if (node < 0 || parent < 0 || fdt_parent_offset(fdt, node) != parent ||
	    !topaz_input_available(fdt, node) ||
	    !topaz_fdt_u32(fdt, parent, "#address-cells", 2) ||
	    !topaz_fdt_u32(fdt, parent, "#size-cells", 2) ||
	    fdt_getprop(fdt, node, "reusable", NULL) ||
	    !fdt_getprop(fdt, node, "no-map", &len) || len)
		return "ADSP reservation attributes";
	value = fdt_getprop(fdt, node, "reg", &len);
	if (!value || len != 16)
		return "ADSP reservation extent";
	base = (unsigned long long)fdt32_to_cpu(value[0]) << 32 | fdt32_to_cpu(value[1]);
	size = (unsigned long long)fdt32_to_cpu(value[2]) << 32 | fdt32_to_cpu(value[3]);
	if (!base || !size || ((base | size) & 4095) || base > ~0ULL - size ||
	    (base < TOPAZ_FB_BASE + TOPAZ_FB_RESERVED && base + size > TOPAZ_FB_BASE))
		return "ADSP reservation extent";
	fdt_for_each_subnode(other, fdt, parent) {
		if (other == node)
			continue;
		value = fdt_getprop(fdt, other, "reg", &len);
		if (!value)
			continue;
		if (len <= 0 || len % 16)
			return "ADSP reservation neighbor";
		for (i = 0; i < len / 4; i += 4) {
			other_base = (unsigned long long)fdt32_to_cpu(value[i]) << 32 | fdt32_to_cpu(value[i + 1]);
			other_size = (unsigned long long)fdt32_to_cpu(value[i + 2]) << 32 | fdt32_to_cpu(value[i + 3]);
			if (other_base > ~0ULL - other_size ||
			    (base < other_base + other_size && other_base < base + size))
				return "ADSP reservation overlap";
		}
	}
	*result = handle;
	return NULL;
}

static inline int topaz_audio_pas_rail(const void *fdt, int pas, const char *property,
				      const char *name, const char *resource_name)
{
	const fdt32_t *value;
	int rail, resource, length;

	value = fdt_getprop(fdt, pas, property, &length);
	if (!value || length != 4 || !fdt32_to_cpu(*value))
		return 0;
	rail = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*value));
	resource = fdt_parent_offset(fdt, rail);
	return rail >= 0 && resource >= 0 && topaz_input_available(fdt, rail) &&
	       topaz_audio_string(fdt, rail, "compatible", "qcom,rpm-smd-regulator") &&
	       topaz_audio_string(fdt, resource, "compatible", "qcom,rpm-smd-regulator-resource") &&
	       topaz_audio_string(fdt, rail, "regulator-name", name) &&
	       topaz_fdt_u32(fdt, rail, "qcom,set", 3) &&
	       topaz_fdt_u32(fdt, rail, "regulator-min-microvolt", 16) &&
	       topaz_fdt_u32(fdt, rail, "regulator-max-microvolt", 512) &&
	       fdt_getprop(fdt, rail, "qcom,use-voltage-level", &length) && !length &&
	       topaz_audio_string(fdt, resource, "qcom,resource-name", resource_name) &&
	       topaz_fdt_u32(fdt, resource, "qcom,resource-id", 0);
}

static inline const char *topaz_audio_pas_check(const void *fdt, struct topaz_audio_fdt *out)
{
	static const unsigned int reg[] = { 0xab00000, 0x100 }, smem[] = { 443, 429 };
	static const unsigned int irq[] = { 0, 279, 1 }, edge_irq[] = { 0, 277, 1 };
	static const unsigned int vote[] = { 384, 0 };
	static const char names[] = "wdog\0fatal\0handover\0ready\0stop-ack";
	static const char rails[] = "cx\0mx";
	unsigned int gic, apcs, incoming, outgoing, memory, extended[16], cells[2];
	const char *memory_error;
	int pas, smp2p, in, output, edge, length;

	if (!out || !topaz_bootfb_fdt(fdt))
		return "ADSP board identity";
	pas = fdt_path_offset(fdt, TOPAZ_AUDIO_PAS_PATH);
	gic = topaz_ufs_provider(fdt, "arm,gic-v3");
	apcs = topaz_ufs_provider(fdt, "qcom,bengal-apcs-hmss-global");
	if (pas < 0 || !topaz_input_available(fdt, pas) || !gic || !apcs ||
	    !topaz_audio_string(fdt, pas, "compatible", "qcom,khaje-adsp-pas") ||
	    !topaz_input_cells(fdt, pas, "reg", reg, 2) ||
	    fdt_getprop(fdt, pas, "power-domains", NULL) || fdt_getprop(fdt, pas, "iommus", NULL) ||
	    fdt_getprop(fdt, pas, "firmware-name", NULL) ||
	    !topaz_fdt_u32(fdt, fdt_node_offset_by_phandle(fdt, gic), "#interrupt-cells", 3) ||
	    !topaz_fdt_u32(fdt, fdt_node_offset_by_phandle(fdt, apcs), "#mbox-cells", 1))
		return "ADSP PAS owner";
	smp2p = fdt_path_offset(fdt, "/soc/qcom,smp2p-adsp");
	in = fdt_subnode_offset(fdt, smp2p, "slave-kernel");
	output = fdt_subnode_offset(fdt, smp2p, "master-kernel");
	cells[0] = apcs;
	cells[1] = 10;
	if (smp2p < 0 || in < 0 || output < 0 || !topaz_input_available(fdt, in) ||
	    !topaz_input_available(fdt, output) ||
	    !topaz_audio_string(fdt, smp2p, "compatible", "qcom,smp2p") ||
	    !topaz_input_cells(fdt, smp2p, "qcom,smem", smem, 2) ||
	    !topaz_fdt_u32(fdt, smp2p, "qcom,local-pid", 0) ||
	    !topaz_fdt_u32(fdt, smp2p, "qcom,remote-pid", 2) ||
	    topaz_input_irq_parent(fdt, smp2p) != gic ||
	    !topaz_input_cells(fdt, smp2p, "interrupts", irq, 3) ||
	    !topaz_input_cells(fdt, smp2p, "mboxes", cells, 2) ||
	    !topaz_fdt_u32(fdt, in, "#interrupt-cells", 2) ||
	    !fdt_getprop(fdt, in, "interrupt-controller", &length) || length ||
	    !topaz_fdt_u32(fdt, output, "#qcom,smem-state-cells", 1) ||
	    !topaz_audio_string(fdt, in, "qcom,entry-name", "slave-kernel") ||
	    !topaz_audio_string(fdt, output, "qcom,entry-name", "master-kernel"))
		return "ADSP SMP2P";
	incoming = fdt_get_phandle(fdt, in);
	outgoing = fdt_get_phandle(fdt, output);
	if (!incoming || !outgoing)
		return "ADSP SMP2P handles";
	extended[0] = gic;
	extended[1] = 0;
	extended[2] = 282;
	extended[3] = 1;
	for (unsigned int i = 0; i < 4; i++) {
		static const unsigned int bit[] = { 0, 2, 1, 3 };

		extended[4 + 3 * i] = incoming;
		extended[5 + 3 * i] = bit[i];
		extended[6 + 3 * i] = 0;
	}
	cells[0] = topaz_ufs_provider(fdt, "qcom,rpmcc-khaje");
	cells[1] = 0;
	if (!cells[0] ||
	    !topaz_fdt_u32(fdt, fdt_node_offset_by_phandle(fdt, cells[0]), "#clock-cells", 1) ||
	    !topaz_input_cells(fdt, pas, "clocks", cells, 2) ||
	    !topaz_audio_string(fdt, pas, "clock-names", "xo") ||
	    !topaz_input_cells(fdt, pas, "interrupts-extended", extended, 16) ||
	    !topaz_ufs_names(fdt, pas, "interrupt-names", names, sizeof(names)))
		return "ADSP clock or interrupt map";
	cells[0] = outgoing;
	if (!topaz_input_cells(fdt, pas, "qcom,smem-states", cells, 2) ||
	    !topaz_audio_string(fdt, pas, "qcom,smem-state-names", "stop"))
		return "ADSP stop state";
	if (!topaz_ufs_names(fdt, pas, "reg-names", rails, sizeof(rails)) ||
	    !topaz_input_cells(fdt, pas, "qcom,vdd_lpi_cx-uV-uA", vote, 2) ||
	    !topaz_input_cells(fdt, pas, "mx-uV-uA", vote, 2) ||
	    !topaz_audio_pas_rail(fdt, pas, "cx-supply", "pm6125_l3_level", "rwlc") ||
	    !topaz_audio_pas_rail(fdt, pas, "mx-supply", "pm6125_l2_level", "rwlm"))
		return "ADSP LPI resources";
	edge = fdt_path_offset(fdt, TOPAZ_AUDIO_EDGE_PATH);
	cells[0] = apcs;
	cells[1] = 8;
	if (edge < 0 || !topaz_input_available(fdt, edge) ||
	    !topaz_fdt_u32(fdt, edge, "qcom,remote-pid", 2) ||
	    topaz_input_irq_parent(fdt, edge) != gic ||
	    !topaz_input_cells(fdt, edge, "interrupts", edge_irq, 3) ||
	    !topaz_input_cells(fdt, edge, "mboxes", cells, 2) ||
	    !topaz_audio_string(fdt, edge, "label", "adsp"))
		return "ADSP GLink resources";
	memory_error = topaz_audio_pas_memory(fdt, pas, &memory);
	if (memory_error)
		return memory_error;
	out->pas_memory = memory;
	out->pas_gic = gic;
	out->pas_input = incoming;
	out->pas_output = outgoing;
	return NULL;
}

static inline int topaz_audio_pas_overlay(void *fdt, const struct topaz_audio_fdt *board)
{
	static const unsigned int irq[] = { 0, 0, 282, 1, 0, 0, 1, 0, 1, 1, 0, 2, 1, 0, 3, 1 };
	static const unsigned int clocks[] = { 0, 0 }, domains[] = { 0, 6, 0, 7 };
	static const char names[] = "wdog\0fatal\0ready\0handover\0stop-ack";
	static const char domain_names[] = "lcx\0lmx";
	const char *path = "/fragment@1/__overlay__";
	fdt32_t cells[16];
	int fragment = fdt_path_offset(fdt, "/fragment@1");
	int pas = fdt_path_offset(fdt, path);
	unsigned int i;

	if (fragment < 0 || pas < 0 ||
	    !topaz_audio_string(fdt, fragment, "target-path", TOPAZ_AUDIO_PAS_PATH) ||
	    !topaz_audio_string(fdt, pas, "compatible", "qcom,sm6225-adsp-pas") ||
	    !topaz_input_cells(fdt, pas, "clocks", clocks, 2) ||
	    !topaz_input_cells(fdt, pas, "power-domains", domains, 4) ||
	    !topaz_ufs_names(fdt, pas, "power-domain-names", domain_names, sizeof(domain_names)) ||
	    !topaz_input_cells(fdt, pas, "interrupts-extended", irq, 16) ||
	    !topaz_ufs_names(fdt, pas, "interrupt-names", names, sizeof(names)))
		return 0;
	if (!board->pas_memory && !board->pas_gic && !board->pas_input && !board->pas_output &&
	    !board->rpmcc && !board->rpmpd)
		return !fdt_nop_node(fdt, fragment);
	if (!board->pas_memory || !board->pas_gic || !board->pas_input || !board->pas_output ||
	    !board->rpmcc || !board->rpmpd)
		return 0;
	cells[0] = cpu_to_fdt32(board->rpmcc);
	cells[1] = 0;
	if (fdt_setprop_inplace(fdt, pas, "clocks", cells, 8))
		return 0;
	cells[0] = cpu_to_fdt32(board->rpmpd);
	cells[1] = cpu_to_fdt32(6);
	cells[2] = cells[0];
	cells[3] = cpu_to_fdt32(7);
	if (fdt_setprop_inplace(fdt, pas, "power-domains", cells, 16))
		return 0;
	for (i = 0; i < 16; i++)
		cells[i] = cpu_to_fdt32(irq[i]);
	cells[0] = cpu_to_fdt32(board->pas_gic);
	for (i = 0; i < 4; i++)
		cells[4 + 3 * i] = cpu_to_fdt32(board->pas_input);
	return !fdt_setprop_inplace(fdt, pas, "interrupts-extended", cells, sizeof(cells));
}

static inline int topaz_audio_overlay(void *fdt, const struct topaz_audio_fdt *board)
{
	const char *path = "/fragment@0/__overlay__";
	const unsigned int intents[] = { 0x200, 20 };
	const unsigned int dma[] = { 0, 0x1c1, 0 };
	fdt32_t cells[3];
	int fragment, gpr, apm, prm, dais, bedais, clocks;

	if (!board || !board->iommu || fdt_check_header(fdt) || fdt_totalsize(fdt) > 0x10000)
		return 0;
	fragment = fdt_path_offset(fdt, "/fragment@0");
	gpr = fdt_path_offset(fdt, path);
	apm = fdt_subnode_offset(fdt, gpr, "service@1");
	prm = fdt_subnode_offset(fdt, gpr, "service@2");
	dais = fdt_subnode_offset(fdt, apm, "dais");
	bedais = fdt_subnode_offset(fdt, apm, "bedais");
	clocks = fdt_subnode_offset(fdt, prm, "clock-controller");
	if (fragment < 0 || gpr < 0 || apm < 0 || prm < 0 || dais < 0 || bedais < 0 ||
	    clocks < 0 ||
	    !topaz_audio_string(fdt, fragment, "target-path", TOPAZ_AUDIO_GPR_PATH) ||
	    !topaz_audio_string(fdt, gpr, "compatible", "qcom,gpr") ||
	    !topaz_audio_string(fdt, gpr, "qcom,glink-channels", "adsp_apps") ||
	    !topaz_fdt_u32(fdt, gpr, "qcom,domain", 2) ||
	    !topaz_fdt_u32(fdt, gpr, "#address-cells", 1) ||
	    !topaz_fdt_u32(fdt, gpr, "#size-cells", 0) ||
	    !topaz_input_cells(fdt, gpr, "qcom,intents", intents, 2) ||
	    !topaz_audio_string(fdt, apm, "compatible", "qcom,q6apm") ||
	    !topaz_fdt_u32(fdt, apm, "reg", 1) ||
	    !topaz_fdt_u32(fdt, apm, "#sound-dai-cells", 0) ||
	    !topaz_audio_string(fdt, prm, "compatible", "qcom,q6prm") ||
	    !topaz_fdt_u32(fdt, prm, "reg", 2) ||
	    !topaz_audio_string(fdt, clocks, "compatible", "qcom,q6prm-lpass-clocks") ||
	    !topaz_fdt_u32(fdt, clocks, "#clock-cells", 2) ||
	    !topaz_audio_string(fdt, dais, "compatible", "qcom,q6apm-dais") ||
	    !topaz_audio_string(fdt, dais, "status", "disabled") ||
	    !topaz_input_cells(fdt, dais, "iommus", dma, 3) ||
	    !topaz_audio_string(fdt, bedais, "compatible", "qcom,q6apm-lpass-dais") ||
	    !topaz_audio_string(fdt, bedais, "status", "disabled") ||
	    !topaz_fdt_u32(fdt, bedais, "#sound-dai-cells", 1))
		return 0;
	cells[0] = cpu_to_fdt32(board->iommu);
	cells[1] = cpu_to_fdt32(0x1c1);
	cells[2] = 0;
	return !fdt_setprop_inplace(fdt, dais, "iommus", cells, sizeof(cells)) &&
	       topaz_audio_pas_overlay(fdt, board);
}

#endif
