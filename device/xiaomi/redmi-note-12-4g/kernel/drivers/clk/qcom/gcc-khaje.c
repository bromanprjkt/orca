// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022, Qualcomm Innovation Center, Inc. All rights reserved.
 * QUPv3, USB and UFS subsets adapted from MiCode topaz-t-oss gcc-khaje.c.
 * The Topaz input adapter uses XO and holds the QUP wrapper's core gates.
 * Other consumers require verified RPM and voltage votes.
 */
#include <linux/clk.h>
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
#include "clk-regmap-divider.h"
#include "clk-regmap-mux.h"
#include "common.h"
#include "gdsc.h"
#include "reset.h"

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

/* Graphics gates belong to the broad profile, outside the FIFO descriptor. */
static struct clk_branch gcc_bimc_gpu_axi_clk = {
	.halt_reg = 0x71154,
	.halt_check = BRANCH_HALT_DELAY,
	.hwcg_reg = 0x71154,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x71154,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_bimc_gpu_axi_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_gpu_gpll0_clk_src = {
	.halt_check = BRANCH_HALT_DELAY,
	.clkr = {
		.enable_reg = 0x79004,
		.enable_mask = BIT(15),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_gpu_gpll0_clk_src",
			.parent_hws = (const struct clk_hw *[]){
				&gpll0.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_gpu_gpll0_div_clk_src = {
	.halt_check = BRANCH_HALT_DELAY,
	.clkr = {
		.enable_reg = 0x79004,
		.enable_mask = BIT(16),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_gpu_gpll0_div_clk_src",
			.parent_hws = (const struct clk_hw *[]){
				&gpll0_out_even.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_gpu_iref_clk = {
	.halt_reg = 0x36100,
	.halt_check = BRANCH_HALT_DELAY,
	.clkr = {
		.enable_reg = 0x36100,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_gpu_iref_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_gpu_memnoc_gfx_clk = {
	.halt_reg = 0x3600c,
	.halt_check = BRANCH_HALT_VOTED,
	.hwcg_reg = 0x3600c,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x3600c,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_gpu_memnoc_gfx_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_gpu_snoc_dvm_gfx_clk = {
	.halt_reg = 0x36018,
	.halt_check = BRANCH_HALT,
	.clkr = {
		.enable_reg = 0x36018,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_gpu_snoc_dvm_gfx_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_gpu_throttle_core_clk = {
	.halt_reg = 0x36048,
	.halt_check = BRANCH_HALT_VOTED,
	.hwcg_reg = 0x36048,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x79004,
		.enable_mask = BIT(31),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_gpu_throttle_core_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

/* UFS uses GPLL0 and TCXO. The rate tables do not cast CX voltage votes. */
static const struct parent_map ufs_map[] = {
	{ P_BI_TCXO, 0 },
	{ P_GPLL0_OUT_MAIN, 1 },
	{ P_GPLL0_OUT_EVEN, 2 },
};

static const struct clk_parent_data ufs_parents[] = {
	{ .fw_name = "bi_tcxo" },
	{ .hw = &gpll0.clkr.hw },
	{ .hw = &gpll0_out_even.clkr.hw },
};

/* USB rates and PHY power are inherited from ABL. No PLL or RPM votes. */
static const struct freq_tbl usb_master_rates[] = {
	F(66666667, P_GPLL0_OUT_EVEN, 4.5, 0, 0),
	F(133333333, P_GPLL0_OUT_MAIN, 4.5, 0, 0),
	F(200000000, P_GPLL0_OUT_MAIN, 3, 0, 0),
	F(240000000, P_GPLL0_OUT_MAIN, 2.5, 0, 0),
	{ }
};

static struct clk_rcg2 gcc_usb30_prim_master_clk_src = {
	.cmd_rcgr = 0x1a01c,
	.mnd_width = 8,
	.hid_width = 5,
	.parent_map = ufs_map,
	.freq_tbl = usb_master_rates,
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gcc_usb30_prim_master_clk_src",
		.parent_data = ufs_parents,
		.num_parents = ARRAY_SIZE(ufs_parents),
		.ops = &clk_rcg2_ops,
	},
};

static const struct freq_tbl usb_utmi_rates[] = {
	F(19200000, P_BI_TCXO, 1, 0, 0),
	{ }
};

static struct clk_rcg2 gcc_usb30_prim_mock_utmi_clk_src = {
	.cmd_rcgr = 0x1a034,
	.hid_width = 5,
	.parent_map = ufs_map,
	.freq_tbl = usb_utmi_rates,
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gcc_usb30_prim_mock_utmi_clk_src",
		.parent_data = ufs_parents,
		.num_parents = ARRAY_SIZE(ufs_parents),
		.ops = &clk_rcg2_ops,
	},
};

static struct clk_regmap_div gcc_usb30_prim_mock_utmi_postdiv_clk_src = {
	.reg = 0x1a04c,
	.width = 4,
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gcc_usb30_prim_mock_utmi_postdiv_clk_src",
		.parent_hws = (const struct clk_hw *[]){
			&gcc_usb30_prim_mock_utmi_clk_src.clkr.hw,
		},
		.num_parents = 1,
		.ops = &clk_regmap_div_ro_ops,
	},
};

#define USB_BRANCH(id, reg, hwcg, parent) \
static struct clk_branch id = { \
	.halt_reg = (reg), \
	.halt_check = BRANCH_HALT, \
	.hwcg_reg = (hwcg) ? (reg) : 0, \
	.hwcg_bit = (hwcg) ? 1 : 0, \
	.clkr = { \
		.enable_reg = (reg), \
		.enable_mask = BIT(0), \
		.hw.init = &(const struct clk_init_data){ \
			.name = #id, \
			.parent_hws = (const struct clk_hw *[]){ (parent) }, \
			.num_parents = !!(parent), \
			.ops = &clk_branch2_ops, \
		}, \
	}, \
}

USB_BRANCH(gcc_cfg_noc_usb3_prim_axi_clk, 0x1a084, true,
	   &gcc_usb30_prim_master_clk_src.clkr.hw);
USB_BRANCH(gcc_sys_noc_usb3_prim_axi_clk, 0x1a080, true,
	   &gcc_usb30_prim_master_clk_src.clkr.hw);
USB_BRANCH(gcc_usb30_prim_master_clk, 0x1a010, false,
	   &gcc_usb30_prim_master_clk_src.clkr.hw);
USB_BRANCH(gcc_usb30_prim_mock_utmi_clk, 0x1a018, false,
	   &gcc_usb30_prim_mock_utmi_postdiv_clk_src.clkr.hw);
USB_BRANCH(gcc_usb30_prim_sleep_clk, 0x1a014, false, NULL);
USB_BRANCH(gcc_usb3_prim_clkref_clk, 0x9f000, false, NULL);
USB_BRANCH(gcc_ahb2phy_usb_clk, 0x1d008, true, NULL);

static const struct freq_tbl ftbl_gcc_ufs_phy_axi_clk_src[] = {
	F(25000000, P_GPLL0_OUT_EVEN, 12, 0, 0),
	F(50000000, P_GPLL0_OUT_EVEN, 6, 0, 0),
	F(100000000, P_GPLL0_OUT_EVEN, 3, 0, 0),
	F(200000000, P_GPLL0_OUT_MAIN, 3, 0, 0),
	{ }
};

static struct clk_rcg2 gcc_ufs_phy_axi_clk_src = {
	.cmd_rcgr = 0x45020,
	.mnd_width = 8,
	.hid_width = 5,
	.parent_map = ufs_map,
	.freq_tbl = ftbl_gcc_ufs_phy_axi_clk_src,
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gcc_ufs_phy_axi_clk_src",
		.parent_data = ufs_parents,
		.num_parents = ARRAY_SIZE(ufs_parents),
		.ops = &clk_rcg2_ops,
	},
};

static const struct freq_tbl ftbl_gcc_ufs_phy_ice_core_clk_src[] = {
	F(37500000, P_GPLL0_OUT_EVEN, 8, 0, 0),
	F(75000000, P_GPLL0_OUT_EVEN, 4, 0, 0),
	F(150000000, P_GPLL0_OUT_EVEN, 2, 0, 0),
	F(300000000, P_GPLL0_OUT_EVEN, 1, 0, 0),
	{ }
};

static struct clk_rcg2 gcc_ufs_phy_ice_core_clk_src = {
	.cmd_rcgr = 0x45048,
	.mnd_width = 0,
	.hid_width = 5,
	.parent_map = ufs_map,
	.freq_tbl = ftbl_gcc_ufs_phy_ice_core_clk_src,
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gcc_ufs_phy_ice_core_clk_src",
		.parent_data = ufs_parents,
		.num_parents = ARRAY_SIZE(ufs_parents),
		.ops = &clk_rcg2_ops,
	},
};

static const struct freq_tbl ftbl_gcc_ufs_phy_phy_aux_clk_src[] = {
	F(9600000, P_BI_TCXO, 2, 0, 0),
	F(19200000, P_BI_TCXO, 1, 0, 0),
	{ }
};

static struct clk_rcg2 gcc_ufs_phy_phy_aux_clk_src = {
	.cmd_rcgr = 0x4507c,
	.mnd_width = 0,
	.hid_width = 5,
	.parent_map = ufs_map,
	.freq_tbl = ftbl_gcc_ufs_phy_phy_aux_clk_src,
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gcc_ufs_phy_phy_aux_clk_src",
		.parent_data = ufs_parents,
		.num_parents = ARRAY_SIZE(ufs_parents),
		.ops = &clk_rcg2_ops,
	},
};

static const struct freq_tbl ftbl_gcc_ufs_phy_unipro_core_clk_src[] = {
	F(37500000, P_GPLL0_OUT_EVEN, 8, 0, 0),
	F(75000000, P_GPLL0_OUT_EVEN, 4, 0, 0),
	F(150000000, P_GPLL0_OUT_EVEN, 2, 0, 0),
	{ }
};

static struct clk_rcg2 gcc_ufs_phy_unipro_core_clk_src = {
	.cmd_rcgr = 0x45060,
	.mnd_width = 0,
	.hid_width = 5,
	.parent_map = ufs_map,
	.freq_tbl = ftbl_gcc_ufs_phy_unipro_core_clk_src,
	.clkr.hw.init = &(const struct clk_init_data){
		.name = "gcc_ufs_phy_unipro_core_clk_src",
		.parent_data = ufs_parents,
		.num_parents = ARRAY_SIZE(ufs_parents),
		.ops = &clk_rcg2_ops,
	},
};

static struct clk_regmap_mux gcc_ufs_phy_rx_symbol_0_clk_src = {
	.reg = 0x4503c,
	.shift = 0,
	.width = 2,
	.clkr = {
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_rx_symbol_0_clk_src",
			.parent_data = &(const struct clk_parent_data){
				.fw_name = "ufs_phy_rx_symbol_0_clk",
			},
			.num_parents = 1,
			.ops = &clk_regmap_mux_closest_ops,
		},
	},
};

static struct clk_regmap_mux gcc_ufs_phy_rx_symbol_1_clk_src = {
	.reg = 0x45094,
	.shift = 0,
	.width = 2,
	.clkr = {
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_rx_symbol_1_clk_src",
			.parent_data = &(const struct clk_parent_data){
				.fw_name = "ufs_phy_rx_symbol_1_clk",
			},
			.num_parents = 1,
			.ops = &clk_regmap_mux_closest_ops,
		},
	},
};

static struct clk_regmap_mux gcc_ufs_phy_tx_symbol_0_clk_src = {
	.reg = 0x45038,
	.shift = 0,
	.width = 2,
	.clkr = {
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_tx_symbol_0_clk_src",
			.parent_data = &(const struct clk_parent_data){
				.fw_name = "ufs_phy_tx_symbol_0_clk",
			},
			.num_parents = 1,
			.ops = &clk_regmap_mux_closest_ops,
		},
	},
};

static struct clk_branch gcc_sys_noc_ufs_phy_axi_clk = {
	.halt_reg = 0x45098,
	.halt_check = BRANCH_HALT,
	.clkr = {
		.enable_reg = 0x45098,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_sys_noc_ufs_phy_axi_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_axi_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_clkref_clk = {
	.halt_reg = 0x8c000,
	.halt_check = BRANCH_HALT,
	.clkr = {
		.enable_reg = 0x8c000,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_clkref_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_ahb_clk = {
	.halt_reg = 0x45014,
	.halt_check = BRANCH_HALT,
	.hwcg_reg = 0x45014,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x45014,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_ahb_clk",
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_axi_clk = {
	.halt_reg = 0x45010,
	.halt_check = BRANCH_HALT,
	.hwcg_reg = 0x45010,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x45010,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_axi_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_axi_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_ice_core_clk = {
	.halt_reg = 0x45044,
	.halt_check = BRANCH_HALT_VOTED,
	.hwcg_reg = 0x45044,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x45044,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_ice_core_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_ice_core_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_phy_aux_clk = {
	.halt_reg = 0x45078,
	.halt_check = BRANCH_HALT,
	.hwcg_reg = 0x45078,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x45078,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_phy_aux_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_phy_aux_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_rx_symbol_0_clk = {
	.halt_reg = 0x4501c,
	.halt_check = BRANCH_HALT_SKIP,
	.clkr = {
		.enable_reg = 0x4501c,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_rx_symbol_0_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_rx_symbol_0_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_rx_symbol_1_clk = {
	.halt_reg = 0x4509c,
	.halt_check = BRANCH_HALT_SKIP,
	.clkr = {
		.enable_reg = 0x4509c,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_rx_symbol_1_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_rx_symbol_1_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_tx_symbol_0_clk = {
	.halt_reg = 0x45018,
	.halt_check = BRANCH_HALT_SKIP,
	.clkr = {
		.enable_reg = 0x45018,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_tx_symbol_0_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_tx_symbol_0_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct clk_branch gcc_ufs_phy_unipro_core_clk = {
	.halt_reg = 0x45040,
	.halt_check = BRANCH_HALT,
	.hwcg_reg = 0x45040,
	.hwcg_bit = 1,
	.clkr = {
		.enable_reg = 0x45040,
		.enable_mask = BIT(0),
		.hw.init = &(const struct clk_init_data){
			.name = "gcc_ufs_phy_unipro_core_clk",
			.parent_hws = (const struct clk_hw *[]){
				&gcc_ufs_phy_unipro_core_clk_src.clkr.hw,
			},
			.num_parents = 1,
			.flags = CLK_SET_RATE_PARENT,
			.ops = &clk_branch2_ops,
		},
	},
};

static struct gdsc gcc_ufs_phy_gdsc = {
	.gdscr = 0x45004,
	.pd = { .name = "gcc_ufs_phy" },
	.pwrsts = PWRSTS_OFF_ON,
};

static struct gdsc *gcc_khaje_gdscs[] = {
	[GCC_UFS_PHY_GDSC] = &gcc_ufs_phy_gdsc,
};

static const struct qcom_reset_map gcc_khaje_resets[] = {
	[GCC_QUSB2PHY_PRIM_BCR] = { 0x1c000 },
	[GCC_UFS_PHY_BCR] = { 0x45000 },
};

static const struct clk_rcg_dfs_data qup_dfs[] = {
	DEFINE_RCG_DFS(se0_src),
	DEFINE_RCG_DFS(se1_src),
	DEFINE_RCG_DFS(se2_src),
	DEFINE_RCG_DFS(se3_src),
	DEFINE_RCG_DFS(se4_src),
	DEFINE_RCG_DFS(se5_src),
};

static struct clk_regmap *gcc_khaje_clocks[] = {
	[GCC_BIMC_GPU_AXI_CLK] = &gcc_bimc_gpu_axi_clk.clkr,
	[GCC_GPU_GPLL0_CLK_SRC] = &gcc_gpu_gpll0_clk_src.clkr,
	[GCC_GPU_GPLL0_DIV_CLK_SRC] = &gcc_gpu_gpll0_div_clk_src.clkr,
	[GCC_GPU_IREF_CLK] = &gcc_gpu_iref_clk.clkr,
	[GCC_GPU_MEMNOC_GFX_CLK] = &gcc_gpu_memnoc_gfx_clk.clkr,
	[GCC_GPU_SNOC_DVM_GFX_CLK] = &gcc_gpu_snoc_dvm_gfx_clk.clkr,
	[GCC_GPU_THROTTLE_CORE_CLK] = &gcc_gpu_throttle_core_clk.clkr,
	[GCC_AHB2PHY_USB_CLK] = &gcc_ahb2phy_usb_clk.clkr,
	[GCC_CFG_NOC_USB3_PRIM_AXI_CLK] = &gcc_cfg_noc_usb3_prim_axi_clk.clkr,
	[GCC_SYS_NOC_USB3_PRIM_AXI_CLK] = &gcc_sys_noc_usb3_prim_axi_clk.clkr,
	[GCC_USB30_PRIM_MASTER_CLK] = &gcc_usb30_prim_master_clk.clkr,
	[GCC_USB30_PRIM_MASTER_CLK_SRC] = &gcc_usb30_prim_master_clk_src.clkr,
	[GCC_USB30_PRIM_MOCK_UTMI_CLK] = &gcc_usb30_prim_mock_utmi_clk.clkr,
	[GCC_USB30_PRIM_MOCK_UTMI_CLK_SRC] = &gcc_usb30_prim_mock_utmi_clk_src.clkr,
	[GCC_USB30_PRIM_MOCK_UTMI_POSTDIV_CLK_SRC] = &gcc_usb30_prim_mock_utmi_postdiv_clk_src.clkr,
	[GCC_USB30_PRIM_SLEEP_CLK] = &gcc_usb30_prim_sleep_clk.clkr,
	[GCC_USB3_PRIM_CLKREF_CLK] = &gcc_usb3_prim_clkref_clk.clkr,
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
	[GCC_SYS_NOC_UFS_PHY_AXI_CLK] = &gcc_sys_noc_ufs_phy_axi_clk.clkr,
	[GCC_UFS_CLKREF_CLK] = &gcc_ufs_clkref_clk.clkr,
	[GCC_UFS_PHY_AHB_CLK] = &gcc_ufs_phy_ahb_clk.clkr,
	[GCC_UFS_PHY_AXI_CLK] = &gcc_ufs_phy_axi_clk.clkr,
	[GCC_UFS_PHY_AXI_CLK_SRC] = &gcc_ufs_phy_axi_clk_src.clkr,
	[GCC_UFS_PHY_ICE_CORE_CLK] = &gcc_ufs_phy_ice_core_clk.clkr,
	[GCC_UFS_PHY_ICE_CORE_CLK_SRC] = &gcc_ufs_phy_ice_core_clk_src.clkr,
	[GCC_UFS_PHY_PHY_AUX_CLK] = &gcc_ufs_phy_phy_aux_clk.clkr,
	[GCC_UFS_PHY_PHY_AUX_CLK_SRC] = &gcc_ufs_phy_phy_aux_clk_src.clkr,
	[GCC_UFS_PHY_RX_SYMBOL_0_CLK] = &gcc_ufs_phy_rx_symbol_0_clk.clkr,
	[GCC_UFS_PHY_RX_SYMBOL_0_CLK_SRC] = &gcc_ufs_phy_rx_symbol_0_clk_src.clkr,
	[GCC_UFS_PHY_RX_SYMBOL_1_CLK] = &gcc_ufs_phy_rx_symbol_1_clk.clkr,
	[GCC_UFS_PHY_RX_SYMBOL_1_CLK_SRC] = &gcc_ufs_phy_rx_symbol_1_clk_src.clkr,
	[GCC_UFS_PHY_TX_SYMBOL_0_CLK] = &gcc_ufs_phy_tx_symbol_0_clk.clkr,
	[GCC_UFS_PHY_TX_SYMBOL_0_CLK_SRC] = &gcc_ufs_phy_tx_symbol_0_clk_src.clkr,
	[GCC_UFS_PHY_UNIPRO_CORE_CLK] = &gcc_ufs_phy_unipro_core_clk.clkr,
	[GCC_UFS_PHY_UNIPRO_CORE_CLK_SRC] = &gcc_ufs_phy_unipro_core_clk_src.clkr,
};

static const struct regmap_config gcc_khaje_regmap_config = {
	.reg_bits = 32,
	.reg_stride = 4,
	.val_bits = 32,
	.max_register = 0x9f000,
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
	.resets = gcc_khaje_resets,
	.num_resets = ARRAY_SIZE(gcc_khaje_resets),
	.gdscs = gcc_khaje_gdscs,
	.num_gdscs = ARRAY_SIZE(gcc_khaje_gdscs),
	.driver_data = &gcc_khaje_data,
};

/* Limit clocks to input and USB until the UFS resource map is validated. */
static struct clk_regmap *gcc_khaje_fifo_clocks[] = {
	[GCC_AHB2PHY_USB_CLK] = &gcc_ahb2phy_usb_clk.clkr,
	[GCC_CFG_NOC_USB3_PRIM_AXI_CLK] = &gcc_cfg_noc_usb3_prim_axi_clk.clkr,
	[GCC_SYS_NOC_USB3_PRIM_AXI_CLK] = &gcc_sys_noc_usb3_prim_axi_clk.clkr,
	[GCC_USB30_PRIM_MASTER_CLK] = &gcc_usb30_prim_master_clk.clkr,
	[GCC_USB30_PRIM_MASTER_CLK_SRC] = &gcc_usb30_prim_master_clk_src.clkr,
	[GCC_USB30_PRIM_MOCK_UTMI_CLK] = &gcc_usb30_prim_mock_utmi_clk.clkr,
	[GCC_USB30_PRIM_MOCK_UTMI_CLK_SRC] = &gcc_usb30_prim_mock_utmi_clk_src.clkr,
	[GCC_USB30_PRIM_MOCK_UTMI_POSTDIV_CLK_SRC] = &gcc_usb30_prim_mock_utmi_postdiv_clk_src.clkr,
	[GCC_USB30_PRIM_SLEEP_CLK] = &gcc_usb30_prim_sleep_clk.clkr,
	[GCC_USB3_PRIM_CLKREF_CLK] = &gcc_usb3_prim_clkref_clk.clkr,
	[GPLL0] = &gpll0.clkr,
	[GPLL0_OUT_EVEN] = &gpll0_out_even.clkr,
	[GPLL6] = &gpll6.clkr,
	[GPLL6_OUT_EVEN] = &gpll6_out_even.clkr,
	[GCC_QUPV3_WRAP_0_M_AHB_CLK] = &gcc_qupv3_wrap_0_m_ahb_clk.clkr,
	[GCC_QUPV3_WRAP_0_S_AHB_CLK] = &gcc_qupv3_wrap_0_s_ahb_clk.clkr,
	[GCC_QUPV3_WRAP0_CORE_CLK] = &gcc_qupv3_wrap0_core_clk.clkr,
	[GCC_QUPV3_WRAP0_CORE_2X_CLK] = &gcc_qupv3_wrap0_core_2x_clk.clkr,
	[GCC_QUPV3_WRAP0_S1_CLK_SRC] = &se1_src.clkr,
	[GCC_QUPV3_WRAP0_S1_CLK] = &se1.clkr,
	[GCC_QUPV3_WRAP0_S2_CLK_SRC] = &se2_src.clkr,
	[GCC_QUPV3_WRAP0_S2_CLK] = &se2.clkr,
};

static const struct clk_rcg_dfs_data fifo_qup_dfs[] = {
	DEFINE_RCG_DFS(se1_src),
	DEFINE_RCG_DFS(se2_src),
};

static const struct qcom_cc_driver_data gcc_khaje_fifo_data = {
	.dfs_rcgs = fifo_qup_dfs,
	.num_dfs_rcgs = ARRAY_SIZE(fifo_qup_dfs),
};

static const struct qcom_reset_map gcc_khaje_fifo_resets[] = {
	[GCC_QUSB2PHY_PRIM_BCR] = { 0x1c000 },
};

static const struct qcom_cc_desc gcc_khaje_fifo_desc = {
	.config = &gcc_khaje_regmap_config,
	.clks = gcc_khaje_fifo_clocks,
	.num_clks = ARRAY_SIZE(gcc_khaje_fifo_clocks),
	.resets = gcc_khaje_fifo_resets,
	.num_resets = ARRAY_SIZE(gcc_khaje_fifo_resets),
	.driver_data = &gcc_khaje_fifo_data,
};

static void gcc_khaje_release_qup(void *clock)
{
	clk_disable_unprepare(clock);
}

static int gcc_khaje_probe(struct platform_device *pdev)
{
	struct clk_hw *core[] = { &gcc_qupv3_wrap0_core_clk.clkr.hw,
				 &gcc_qupv3_wrap0_core_2x_clk.clkr.hw };
	bool fifo = device_property_read_bool(&pdev->dev, "xiaomi,topaz-fifo-clocks");
	bool storage = device_property_read_bool(&pdev->dev, "xiaomi,topaz-ufs-clocks");
	struct clk *clock;
	int i, ret;

	ret = qcom_cc_probe(pdev, fifo && !storage ? &gcc_khaje_fifo_desc : &gcc_khaje_desc);
	if (ret)
		return dev_err_probe(&pdev->dev, ret, "Cannot register GCC clocks\n");
	if (!fifo)
		return 0;
	/* This property is installed only after the Topaz input binding validation. */
	for (i = 0; i < ARRAY_SIZE(core); i++) {
		clock = devm_clk_hw_get_clk(&pdev->dev, core[i], NULL);
		if (IS_ERR(clock))
			return PTR_ERR(clock);
		ret = clk_prepare_enable(clock);
		if (ret)
			return dev_err_probe(&pdev->dev, ret, "QUP core gate unavailable\n");
		ret = devm_add_action_or_reset(&pdev->dev, gcc_khaje_release_qup, clock);
		if (ret)
			return ret;
	}
	dev_info(&pdev->dev, "Topaz QUP clocks ready\n");
	return 0;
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

MODULE_DESCRIPTION("Qualcomm Khaje QUPv3, USB and UFS clocks");
MODULE_LICENSE("GPL");
