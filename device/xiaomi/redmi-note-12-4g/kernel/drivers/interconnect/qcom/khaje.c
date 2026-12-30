// SPDX-License-Identifier: GPL-2.0-only
/*
 * Khaje UFS, application processor and TCU routes, using the original
 * Bengal one-cell IDs. Topology from the Qualcomm Bengal interconnect driver.
 * Copyright (c) 2021, The Linux Foundation. All rights reserved.
 * Copyright (c) 2022, Qualcomm Innovation Center, Inc. All rights reserved.
 *
 * RPM owns bus clocks and aggregate bandwidth. Leave firmware QoS and
 * display programming alone. Do not register unverified endpoints.
 */
#include <linux/interconnect-provider.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#include "icc-rpm.h"

enum {
	APPS = 0, SNOC_BIMC_IN = 3, SNOC_CNOC_IN = 8, ANOC_SNOC_IN = 17,
	BIMC_SNOC_IN = 18, UFS = 29, DDR = 512, BIMC_SNOC_OUT = 513,
	SNOC_CNOC_OUT = 566, SNOC_BIMC_OUT = 569, TCU = 572,
	ANOC_SNOC_OUT = 573, UFS_CFG = 574,
};

#define KHAJE_NODE(_name, _id, _width, _master, _slave, ...) \
	static const u16 _name##_links[] = { __VA_ARGS__ }; \
	static struct qcom_icc_node _name = { \
		.name = #_name, .id = _id, .channels = 1, .buswidth = _width, \
		.mas_rpm_id = _master, .slv_rpm_id = _slave, \
		.links = _name##_links, .num_links = ARRAY_SIZE(_name##_links), \
	}

KHAJE_NODE(apps_proc, APPS, 16, 0, -1, DDR, BIMC_SNOC_OUT);
KHAJE_NODE(mas_snoc_bimc, SNOC_BIMC_IN, 16, 3, -1, DDR);
KHAJE_NODE(ebi, DDR, 8, -1, 0);
KHAJE_NODE(slv_bimc_snoc, BIMC_SNOC_OUT, 16, -1, 2, BIMC_SNOC_IN);
KHAJE_NODE(mas_anoc_snoc, ANOC_SNOC_IN, 16, -1, -1, SNOC_BIMC_OUT, SNOC_CNOC_OUT, TCU);
KHAJE_NODE(mas_bimc_snoc, BIMC_SNOC_IN, 8, 21, -1, SNOC_CNOC_OUT, TCU);
KHAJE_NODE(xm_ufs, UFS, 8, -1, -1, ANOC_SNOC_OUT);
KHAJE_NODE(slv_snoc_cnoc, SNOC_CNOC_OUT, 8, -1, 25, SNOC_CNOC_IN);
KHAJE_NODE(slv_snoc_bimc, SNOC_BIMC_OUT, 16, -1, 24, SNOC_BIMC_IN);
KHAJE_NODE(xs_sys_tcu_cfg, TCU, 8, -1, -1);
KHAJE_NODE(slv_anoc_snoc, ANOC_SNOC_OUT, 16, -1, -1, ANOC_SNOC_IN);
KHAJE_NODE(mas_snoc_cnoc, SNOC_CNOC_IN, 8, -1, -1, UFS_CFG);
KHAJE_NODE(qhs_ufs, UFS_CFG, 4, -1, -1);

static struct qcom_icc_node * const bimc_nodes[] = {
	[APPS] = &apps_proc,
	[SNOC_BIMC_IN] = &mas_snoc_bimc,
	[DDR] = &ebi,
	[BIMC_SNOC_OUT] = &slv_bimc_snoc,
};
static const struct qcom_icc_desc khaje_bimc = {
	.type = QCOM_ICC_BIMC,
	.nodes = bimc_nodes,
	.num_nodes = ARRAY_SIZE(bimc_nodes),
	.bus_clk_desc = &bimc_clk,
	.keep_alive = true,
	.ab_coeff = 153,
};

static struct qcom_icc_node * const snoc_nodes[] = {
	[ANOC_SNOC_IN] = &mas_anoc_snoc,
	[BIMC_SNOC_IN] = &mas_bimc_snoc,
	[UFS] = &xm_ufs,
	[SNOC_CNOC_OUT] = &slv_snoc_cnoc,
	[SNOC_BIMC_OUT] = &slv_snoc_bimc,
	[TCU] = &xs_sys_tcu_cfg,
	[ANOC_SNOC_OUT] = &slv_anoc_snoc,
};
static const struct qcom_icc_desc khaje_snoc = {
	.type = QCOM_ICC_QNOC,
	.nodes = snoc_nodes,
	.num_nodes = ARRAY_SIZE(snoc_nodes),
	.bus_clk_desc = &bus_2_clk,
	.keep_alive = true,
};

static struct qcom_icc_node * const cnoc_nodes[] = {
	[SNOC_CNOC_IN] = &mas_snoc_cnoc,
	[UFS_CFG] = &qhs_ufs,
};
static const struct qcom_icc_desc khaje_cnoc = {
	.type = QCOM_ICC_QNOC,
	.nodes = cnoc_nodes,
	.num_nodes = ARRAY_SIZE(cnoc_nodes),
	.bus_clk_desc = &bus_1_clk,
	.keep_alive = true,
};

static const struct of_device_id khaje_noc_match[] = {
	{ .compatible = "qcom,sm6225-bimc", .data = &khaje_bimc },
	{ .compatible = "qcom,sm6225-snoc", .data = &khaje_snoc },
	{ .compatible = "qcom,sm6225-cnoc", .data = &khaje_cnoc },
	{}
};

static struct platform_driver khaje_noc_driver = {
	.probe = qnoc_probe,
	.remove = qnoc_remove,
	.driver = {
		.name = "qnoc-khaje",
		.of_match_table = khaje_noc_match,
		.sync_state = icc_sync_state,
	},
};
builtin_platform_driver(khaje_noc_driver);
