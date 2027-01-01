/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef TOPAZ_BQ2589X_DATA_H
#define TOPAZ_BQ2589X_DATA_H

#include <linux/errno.h>

/* REG14 and REG0B fields follow Linux bq25890_charger.c and the locked
 * Xiaomi topaz-t-oss nopmi/bq2589x_{charger,reg}.h definitions.
 */
#define TOPAZ_BQ2589X_STATUS	0x0b
#define TOPAZ_BQ2589X_ID		0x14

struct topaz_bq2589x_state {
	unsigned int online;
	unsigned int charge;
};

static inline int topaz_bq2589x_identify(int raw)
{
	unsigned int part;

	if (raw < 0)
		return raw;
	if (raw > 0xff || (raw & 0x80))
		return -ENODEV;
	part = (raw >> 3) & 7;
	/* Xiaomi also accepts PN1 SY6970D and PN4 SC89890H with these fields. */
	if (part != 1 && part != 3 && part != 4 && part != 7 &&
	    !(part == 0 && ((raw & 3) == 1 || (raw & 3) == 2)))
		return -ENODEV;
	return part;
}

static inline int topaz_bq2589x_decode(int raw, struct topaz_bq2589x_state *state)
{
	if (raw < 0)
		return raw;
	if (raw > 0xff)
		return -ENODATA;
	state->online = !!(raw & 0x04) && ((raw >> 5) & 7) != 7;
	state->charge = (raw >> 3) & 3;
	return 0;
}

#endif
