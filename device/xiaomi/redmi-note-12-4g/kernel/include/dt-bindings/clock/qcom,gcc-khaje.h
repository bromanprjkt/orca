/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2022, Qualcomm Innovation Center, Inc. All rights reserved.
 */

#ifndef _DT_BINDINGS_CLK_QCOM_GCC_KHAJE_H
#define _DT_BINDINGS_CLK_QCOM_GCC_KHAJE_H

/* Clock IDs from the Khaje GCC binding. */
#define GCC_QUPV3_WRAP0_CORE_2X_CLK				90
#define GCC_QUPV3_WRAP0_CORE_CLK				91
#define GCC_QUPV3_WRAP0_S0_CLK					92
#define GCC_QUPV3_WRAP0_S0_CLK_SRC				93
#define GCC_QUPV3_WRAP0_S1_CLK					94
#define GCC_QUPV3_WRAP0_S1_CLK_SRC				95
#define GCC_QUPV3_WRAP0_S2_CLK					96
#define GCC_QUPV3_WRAP0_S2_CLK_SRC				97
#define GCC_QUPV3_WRAP0_S3_CLK					98
#define GCC_QUPV3_WRAP0_S3_CLK_SRC				99
#define GCC_QUPV3_WRAP0_S4_CLK					100
#define GCC_QUPV3_WRAP0_S4_CLK_SRC				101
#define GCC_QUPV3_WRAP0_S5_CLK					102
#define GCC_QUPV3_WRAP0_S5_CLK_SRC				103
#define GCC_QUPV3_WRAP_0_M_AHB_CLK				104
#define GCC_QUPV3_WRAP_0_S_AHB_CLK				105
#define GCC_SYS_NOC_UFS_PHY_AXI_CLK				115
#define GCC_UFS_CLKREF_CLK					117
#define GCC_UFS_PHY_AHB_CLK					118
#define GCC_UFS_PHY_AXI_CLK					119
#define GCC_UFS_PHY_AXI_CLK_SRC					120
#define GCC_UFS_PHY_ICE_CORE_CLK				121
#define GCC_UFS_PHY_ICE_CORE_CLK_SRC				122
#define GCC_UFS_PHY_PHY_AUX_CLK					123
#define GCC_UFS_PHY_PHY_AUX_CLK_SRC				124
#define GCC_UFS_PHY_RX_SYMBOL_0_CLK				125
#define GCC_UFS_PHY_RX_SYMBOL_0_CLK_SRC				126
#define GCC_UFS_PHY_RX_SYMBOL_1_CLK				127
#define GCC_UFS_PHY_RX_SYMBOL_1_CLK_SRC				128
#define GCC_UFS_PHY_TX_SYMBOL_0_CLK				129
#define GCC_UFS_PHY_TX_SYMBOL_0_CLK_SRC				130
#define GCC_UFS_PHY_UNIPRO_CORE_CLK				131
#define GCC_UFS_PHY_UNIPRO_CORE_CLK_SRC				132
#define GPLL0							162
#define GPLL0_OUT_EVEN						163
#define GPLL6							171
#define GPLL6_OUT_EVEN						172

/* GCC block reset and local power domain indices. */
#define GCC_UFS_PHY_BCR						4
#define GCC_UFS_PHY_GDSC						0

#endif
