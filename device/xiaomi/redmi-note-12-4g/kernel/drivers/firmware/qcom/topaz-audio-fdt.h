/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_AUDIO_FDT_H
#define ORCA_TOPAZ_AUDIO_FDT_H

#include "topaz-input-fdt.h"

#define TOPAZ_AUDIO_PAS_PATH "/soc/remoteproc-adsp@ab00000"
#define TOPAZ_AUDIO_EDGE_PATH TOPAZ_AUDIO_PAS_PATH "/glink-edge"
#define TOPAZ_AUDIO_GPR_PATH TOPAZ_AUDIO_EDGE_PATH "/qcom,gpr"
#define TOPAZ_AUDIO_ION_PATH "/soc/spf_core_platform/qcom,msm-audio-ion"

struct topaz_audio_fdt {
	unsigned int iommu;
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
	return !fdt_setprop_inplace(fdt, dais, "iommus", cells, sizeof(cells));
}

#endif
