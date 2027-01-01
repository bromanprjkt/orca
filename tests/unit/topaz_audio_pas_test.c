/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <dt-bindings/power/qcom-rpmpd.h>
#include <dt-bindings/power/qcom,sm6225-audio-rpmpd.h>

struct qcom_pas_data {
	int crash_reason_smem;
	const char *firmware_name;
	int pas_id;
	unsigned int minidump_id;
	bool auto_boot, uses_elf64;
	char **proxy_pd_names;
	unsigned int proxy_pd_state;
	const char *load_state, *ssr_name, *sysmon_name;
	int ssctl_id;
};

struct rpmpd {
	struct { const char *name; } pd;
	int res_type, res_id;
	unsigned int key;
};

struct rpmpd_desc {
	struct rpmpd **rpmpds;
	size_t num_pds;
	unsigned int max_state;
};

#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#define RPMPD_RWLC 0x636c7772
#define RPMPD_RWLM 0x6d6c7772
#define KEY_LEVEL 0x6c766c76

static struct rpmpd cx_rwcx0_lvl, cx_rwcx0_lvl_ao, cx_rwcx0_vfl;
static struct rpmpd mx_rwmx0_lvl, mx_rwmx0_lvl_ao, mx_rwmx0_vfl;

#include "audio-pas-production.h"

int main(void)
{
	const struct qcom_pas_data *adsp = &sm6225_adsp_resource;
	const struct qcom_pas_data *modem = &sm6225_mpss_resource;
	const struct rpmpd *cx = sm6225_rpmpds[SM6225_VDD_LPI_CX];
	const struct rpmpd *mx = sm6225_rpmpds[SM6225_VDD_LPI_MX];

	assert(adsp->crash_reason_smem == 423);
	assert(!strcmp(adsp->firmware_name, "adsp.mdt"));
	assert(adsp->pas_id == 1 && adsp->minidump_id == 5);
	assert(!adsp->auto_boot && !adsp->uses_elf64 && !adsp->load_state);
	assert(!strcmp(adsp->proxy_pd_names[0], "lcx"));
	assert(!strcmp(adsp->proxy_pd_names[1], "lmx") && !adsp->proxy_pd_names[2]);
	assert(adsp->proxy_pd_state == RPM_SMD_LEVEL_TURBO);
	assert(adsp->proxy_pd_state == 384);
	assert(!strcmp(adsp->ssr_name, "lpass"));
	assert(!strcmp(adsp->sysmon_name, "adsp") && adsp->ssctl_id == 0x14);
	assert(SM6225_VDD_LPI_CX == 6 && SM6225_VDD_LPI_MX == 7);
	assert(ARRAY_SIZE(sm6225_rpmpds) == 8);
	assert(sm6225_rpmpds[SM6225_VDDCX] == &cx_rwcx0_lvl);
	assert(sm6225_rpmpds[SM6225_VDDCX_AO] == &cx_rwcx0_lvl_ao);
	assert(sm6225_rpmpds[SM6225_VDDCX_VFL] == &cx_rwcx0_vfl);
	assert(sm6225_rpmpds[SM6225_VDDMX] == &mx_rwmx0_lvl);
	assert(sm6225_rpmpds[SM6225_VDDMX_AO] == &mx_rwmx0_lvl_ao);
	assert(sm6225_rpmpds[SM6225_VDDMX_VFL] == &mx_rwmx0_vfl);
	assert(cx == &lpi_cx_rwlc0_lvl && mx == &lpi_mx_rwlm0_lvl);
	assert(cx->res_type == RPMPD_RWLC && cx->res_id == 0 && cx->key == KEY_LEVEL);
	assert(mx->res_type == RPMPD_RWLM && mx->res_id == 0 && mx->key == KEY_LEVEL);
	assert(!strcmp(cx->pd.name, "lpi_cx") && !strcmp(mx->pd.name, "lpi_mx"));
	assert(sm6225_desc.rpmpds == sm6225_rpmpds && sm6225_desc.num_pds == 8);
	assert(sm6225_desc.max_state == RPM_SMD_LEVEL_TURBO_NO_CPR);
	assert(modem->pas_id == 4 && modem->uses_elf64 && !modem->auto_boot);
	assert(!strcmp(modem->firmware_name, "modem.mdt"));
	assert(modem->crash_reason_smem == 421 && modem->ssctl_id == 0x12);
	puts("ADSP PAS production descriptor and RPM resource checks passed");
	return 0;
}
