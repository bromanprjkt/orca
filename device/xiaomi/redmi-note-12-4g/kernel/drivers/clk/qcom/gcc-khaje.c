// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022, Qualcomm Innovation Center, Inc. All rights reserved.
 * QUPv3 subset adapted from MiCode topaz-t-oss gcc-khaje.c for ORCA.
 * Only the lowest QUP rate tier is described. No PLL reprogramming or
 * unmanaged vendor voltage votes. Keep disabled until RPM votes are known.
 */
#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#include <dt-bindings/clock/qcom,gcc-khaje.h>

#include "clk-alpha-pll.h"
#include "clk-branch.h"
#include "clk-rcg.h"
#include "clk-regmap.h"
#include "common.h"

enum {
	P_BI_TCXO,
	P_GPLL0_OUT_MAIN,
	P_GPLL0_OUT_EVEN,
	P_GPLL6_OUT_EVEN,
};

static struct clk_alpha_pll gpll0 = {
	.offset = 0x0,
	.regs = clk_alpha_pll_regs[CLK_ALPHA_PLL_TYPE_LUCID],
	.clkr = {
		.enable_reg = 0x79000,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gpll0",
			.parent_data = &(const struct clk_parent_data){
				.fw_name = "bi_tcxo",
			},
			.num_parents = 1,
			.ops = &clk_alpha_pll_fixed_lucid_ops,
		},
	},
};

static const struct clk_div_table even_div[] = {
	{ 0x1, 2 },
	{ }
};

static struct clk_alpha_pll_postdiv gpll0_out_even = {
	.offset = 0x0,
	.post_div_shift = 8,
	.post_div_table = even_div,
	.num_post_div = ARRAY_SIZE(even_div),
	.width = 4,
	.regs = clk_alpha_pll_regs[CLK_ALPHA_PLL_TYPE_LUCID],
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gpll0_out_even",
		.parent_hws = (const struct clk_hw *[]){
			&gpll0.clkr.hw,
		},
		.num_parents = 1,
		.ops = &clk_alpha_pll_postdiv_lucid_ops,
	},
};

static struct clk_alpha_pll gpll6 = {
	.offset = 0x6000,
	.regs = clk_alpha_pll_regs[CLK_ALPHA_PLL_TYPE_LUCID],
	.clkr = {
		.enable_reg = 0x79000,
		.enable_mask = BIT(6),
		.hw.init = &(const struct clk_init_data){
			.name = "gpll6",
			.parent_data = &(const struct clk_parent_data){
				.fw_name = "bi_tcxo",
			},
			.num_parents = 1,
			.ops = &clk_alpha_pll_fixed_lucid_ops,
		},
	},
};

static struct clk_alpha_pll_postdiv gpll6_out_even = {
	.offset = 0x6000,
	.post_div_shift = 8,
	.post_div_table = even_div,
	.num_post_div = ARRAY_SIZE(even_div),
	.width = 4,
	.regs = clk_alpha_pll_regs[CLK_ALPHA_PLL_TYPE_LUCID],
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gpll6_out_even",
		.parent_hws = (const struct clk_hw *[]){
			&gpll6.clkr.hw,
		},
		.num_parents = 1,
		.ops = &clk_alpha_pll_postdiv_lucid_ops,
	},
};

static const struct parent_map qup_map[] = {
	{ P_BI_TCXO, 0 },
	{ P_GPLL0_OUT_MAIN, 1 },
	{ P_GPLL0_OUT_EVEN, 2 },
	{ P_GPLL6_OUT_EVEN, 4 },
};

static const struct clk_parent_data qup_parents[] = {
	{ .fw_name = "bi_tcxo" },
	{ .hw = &gpll0.clkr.hw },
	{ .hw = &gpll0_out_even.clkr.hw },
	{ .hw = &gpll6_out_even.clkr.hw },
};

static const struct freq_tbl qup_rates[] = {
	F(7372800, P_GPLL0_OUT_EVEN, 1, 384, 15625),
	F(14745600, P_GPLL0_OUT_EVEN, 1, 768, 15625),
	F(19200000, P_BI_TCXO, 1, 0, 0),
	F(29491200, P_GPLL0_OUT_EVEN, 1, 1536, 15625),
	F(32000000, P_GPLL0_OUT_EVEN, 1, 8, 75),
	F(48000000, P_GPLL0_OUT_EVEN, 1, 4, 25),
	F(64000000, P_GPLL0_OUT_EVEN, 1, 16, 75),
	F(75000000, P_GPLL0_OUT_EVEN, 4, 0, 0),
	{ }
};

#define QUP_SE(n, reg) \
static struct clk_init_data se##n##_src_init = { \
	.name = "gcc_qupv3_wrap0_s" #n "_clk_src", \
	.parent_data = qup_parents, \
	.num_parents = ARRAY_SIZE(qup_parents), \
	.ops = &clk_rcg2_ops, \
}; \
static struct clk_rcg2 se##n##_src = { \
	.cmd_rcgr = (reg) + 4, \
	.mnd_width = 16, \
	.hid_width = 5, \
	.parent_map = qup_map, \
	.freq_tbl = qup_rates, \
	.clkr.hw.init = &se##n##_src_init, \
}; \
static struct clk_branch se##n = { \
	.halt_reg = (reg), \
	.halt_check = BRANCH_HALT_VOTED, \
	.clkr = { \
		.enable_reg = 0x7900c, \
		.enable_mask = BIT(10 + (n)), \
		.hw.init = &(const struct clk_init_data){ \
			.name = "gcc_qupv3_wrap0_s" #n "_clk", \
			.parent_hws = (const struct clk_hw *[]){ &se##n##_src.clkr.hw }, \
			.num_parents = 1, \
			.flags = CLK_SET_RATE_PARENT, \
			.ops = &clk_branch2_ops, \
		}, \
	}, \
}

QUP_SE(0, 0x1f144);
QUP_SE(1, 0x1f274);
QUP_SE(2, 0x1f3a4);
QUP_SE(3, 0x1f4d4);
QUP_SE(4, 0x1f604);
QUP_SE(5, 0x1f734);

#define QUP_GATE(id, reg, bit, hwcg) \
static struct clk_branch id = { \
	.halt_reg = (reg), \
	.halt_check = BRANCH_HALT_VOTED, \
	.hwcg_reg = (hwcg) ? (reg) : 0, \
	.hwcg_bit = (hwcg) ? 1 : 0, \
	.clkr = { \
		.enable_reg = 0x7900c, \
		.enable_mask = BIT(bit), \
		.hw.init = &(const struct clk_init_data){ \
			.name = #id, \
			.ops = &clk_branch2_ops, \
		}, \
	}, \
}

QUP_GATE(gcc_qupv3_wrap_0_m_ahb_clk, 0x1f004, 6, true);
QUP_GATE(gcc_qupv3_wrap_0_s_ahb_clk, 0x1f008, 7, true);
QUP_GATE(gcc_qupv3_wrap0_core_clk, 0x1f00c, 8, false);
QUP_GATE(gcc_qupv3_wrap0_core_2x_clk, 0x1f014, 9, false);

static const struct clk_rcg_dfs_data qup_dfs[] = {
	DEFINE_RCG_DFS(se0_src),
	DEFINE_RCG_DFS(se1_src),
	DEFINE_RCG_DFS(se2_src),
	DEFINE_RCG_DFS(se3_src),
	DEFINE_RCG_DFS(se4_src),
	DEFINE_RCG_DFS(se5_src),
};

static struct clk_regmap *gcc_khaje_clocks[] = {
	[GPLL0] = &gpll0.clkr,
	[GPLL0_OUT_EVEN] = &gpll0_out_even.clkr,
	[GPLL6] = &gpll6.clkr,
	[GPLL6_OUT_EVEN] = &gpll6_out_even.clkr,
	[GCC_QUPV3_WRAP_0_M_AHB_CLK] = &gcc_qupv3_wrap_0_m_ahb_clk.clkr,
	[GCC_QUPV3_WRAP_0_S_AHB_CLK] = &gcc_qupv3_wrap_0_s_ahb_clk.clkr,
	[GCC_QUPV3_WRAP0_CORE_CLK] = &gcc_qupv3_wrap0_core_clk.clkr,
	[GCC_QUPV3_WRAP0_CORE_2X_CLK] = &gcc_qupv3_wrap0_core_2x_clk.clkr,
	[GCC_QUPV3_WRAP0_S0_CLK_SRC] = &se0_src.clkr,
	[GCC_QUPV3_WRAP0_S0_CLK] = &se0.clkr,
	[GCC_QUPV3_WRAP0_S1_CLK_SRC] = &se1_src.clkr,
	[GCC_QUPV3_WRAP0_S1_CLK] = &se1.clkr,
	[GCC_QUPV3_WRAP0_S2_CLK_SRC] = &se2_src.clkr,
	[GCC_QUPV3_WRAP0_S2_CLK] = &se2.clkr,
	[GCC_QUPV3_WRAP0_S3_CLK_SRC] = &se3_src.clkr,
	[GCC_QUPV3_WRAP0_S3_CLK] = &se3.clkr,
	[GCC_QUPV3_WRAP0_S4_CLK_SRC] = &se4_src.clkr,
	[GCC_QUPV3_WRAP0_S4_CLK] = &se4.clkr,
	[GCC_QUPV3_WRAP0_S5_CLK_SRC] = &se5_src.clkr,
	[GCC_QUPV3_WRAP0_S5_CLK] = &se5.clkr,
};

static const struct regmap_config gcc_khaje_regmap_config = {
	.reg_bits = 32,
	.reg_stride = 4,
	.val_bits = 32,
	.max_register = 0x7900c,
	.fast_io = true,
};

static const struct qcom_cc_driver_data gcc_khaje_data = {
	.dfs_rcgs = qup_dfs,
	.num_dfs_rcgs = ARRAY_SIZE(qup_dfs),
};

static const struct qcom_cc_desc gcc_khaje_desc = {
	.config = &gcc_khaje_regmap_config,
	.clks = gcc_khaje_clocks,
	.num_clks = ARRAY_SIZE(gcc_khaje_clocks),
	.driver_data = &gcc_khaje_data,
};

static int gcc_khaje_probe(struct platform_device *pdev)
{
	return qcom_cc_probe(pdev, &gcc_khaje_desc);
}

static const struct of_device_id gcc_khaje_match[] = {
	{ .compatible = "qcom,khaje-gcc" },
	{ }
};
MODULE_DEVICE_TABLE(of, gcc_khaje_match);

static struct platform_driver gcc_khaje_driver = {
	.probe = gcc_khaje_probe,
	.driver = {
		.name = "gcc-khaje",
		.of_match_table = gcc_khaje_match,
	},
};
builtin_platform_driver(gcc_khaje_driver);

MODULE_DESCRIPTION("Qualcomm Khaje QUPv3 clocks");
MODULE_LICENSE("GPL");
