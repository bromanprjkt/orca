/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef SM5602_DATA_H
#define SM5602_DATA_H

#include <linux/errno.h>
#include <linux/types.h>

#define SM5602_ID		0x00
#define SM5602_SOC		0x05
#define SM5602_VOLTAGE		0x07
#define SM5602_CYCLES		0x0b
#define SM5602_OP_STATUS	0x11
#define SM5602_PARAM_VERSION	0x1e

/* The four known Topaz battery tables require version 1 or 2. Without a
 * pack ID accept only the stricter minimum. Never attempt recalibration.
 */
static inline int sm5602_ready(__u16 status, __u16 version)
{
	if (status == 0xffff || version == 0xffff || !(status & 0x10))
		return -ENODATA;
	if ((version >> 8) < 6 || (version & 0xff) < 2)
		return -ENODATA;
	return 0;
}

static inline int sm5602_decode(unsigned int reg, __u16 raw)
{
	int delta;

	if (raw == 0xffff)
		return -ENODATA;
	switch (reg) {
	case SM5602_SOC:
		if (raw > 100 * 256)
			return -ENODATA;
		return raw >> 8;
	case SM5602_VOLTAGE:
		/* Signed magnitude relative to 2700 mV. sysfs uses microvolts. */
		delta = 1800 * (raw & 0x7fff) / 19622;
		if (raw & 0x8000)
			delta = -delta;
		if (2700 + delta <= 0)
			return -ENODATA;
		return (2700 + delta) * 1000;
	case SM5602_CYCLES:
		return raw & 0x1ff;
	default:
		return -EINVAL;
	}
}

#endif
