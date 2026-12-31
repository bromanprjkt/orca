/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_CPU_FDT_H
#define ORCA_TOPAZ_CPU_FDT_H

#include "topaz-ufs-fdt.h"

struct topaz_cpu_fdt {
	int controller, cpu[8];
	unsigned int phandle;
};

static inline const char *topaz_cpu_check(const void *fdt,
					const struct topaz_input_fdt *board,
					struct topaz_cpu_fdt *out)
{
	const unsigned int regions[] = { 0xf521000, 0x1000, 0xf523000, 0x1000 };
	const unsigned int clocks[] = { topaz_ufs_provider(fdt, "qcom,rpmcc-khaje"),
		0, board->gcc, 162 };
	const char clock_names[] = "xo\0alternate";
	const char * const paths[] = { "/cpus/cpu@0", "/cpus/cpu@1", "/cpus/cpu@2", "/cpus/cpu@3",
		"/cpus/cpu@100", "/cpus/cpu@101", "/cpus/cpu@102", "/cpus/cpu@103" };
	unsigned int i;
	int n = fdt_path_offset(fdt, "/soc/qcom,cpufreq-hw");

	if (n < 0 || !topaz_input_available(fdt, n) ||
	    fdt_node_check_compatible(fdt, n, "qcom,cpufreq-hw") ||
	    !topaz_input_cells(fdt, n, "reg", regions, 4) ||
	    !topaz_input_cells(fdt, n, "clocks", clocks, 4) ||
	    !topaz_ufs_names(fdt, n, "clock-names", clock_names, sizeof(clock_names)) ||
	    !topaz_fdt_u32(fdt, n, "#freq-domain-cells", 2))
		return "CPUFreq controller resources";
	out->controller = n;
	out->phandle = fdt_get_phandle(fdt, n);
	if (!out->phandle || !clocks[0])
		return "CPUFreq provider";
	for (i = 0; i < 8; i++) {
		unsigned int reg[] = { 0, i < 4 ? i : 0x100 + i - 4 };
		unsigned int domain[] = { out->phandle, i / 4, 7 };

		n = fdt_path_offset(fdt, paths[i]);
		if (n < 0 || !topaz_input_available(fdt, n) ||
		    !topaz_ufs_names(fdt, n, "device_type", "cpu", 4) ||
		    !topaz_input_cells(fdt, n, "reg", reg, 2) ||
		    !topaz_input_cells(fdt, n, "qcom,freq-domain", domain, 3))
			return "CPUFreq cluster topology";
		out->cpu[i] = n;
	}
	return NULL;
}

#endif
