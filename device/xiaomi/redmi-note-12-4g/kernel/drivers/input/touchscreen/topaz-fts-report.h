/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef TOPAZ_FTS_REPORT_H
#define TOPAZ_FTS_REPORT_H

#define TOPAZ_FTS_CONTACTS 10
#define TOPAZ_FTS_BYTES 64
#define TOPAZ_FTS_SIZE_X 10800
#define TOPAZ_FTS_SIZE_Y 24000

enum topaz_fts_error {
	TOPAZ_FTS_IO, TOPAZ_FTS_FORMAT, TOPAZ_FTS_COUNT, TOPAZ_FTS_SLOT,
	TOPAZ_FTS_RANGE, TOPAZ_FTS_ERRORS
};

struct topaz_fts_point {
	unsigned short x;
	unsigned short y;
};

/* Application IDs in the pinned Topaz FocalTech source, not ROM/bootloader IDs. */
static inline int topaz_fts_chip_supported(int high, int low)
{
	return (high == 0x54 || high == 0x56) && low == 0x52;
}

/* Decode a complete register 0x01 report. Callers discard all points on error. */
static inline int topaz_fts_decode(const unsigned char *data, unsigned int size,
				   struct topaz_fts_point *points)
{
	unsigned int i, count, offset, seen = 0, active = 0, used = 0, lifted = 0;

	if (size != TOPAZ_FTS_BYTES)
		return -TOPAZ_FTS_FORMAT;
	if (data[1] == 0xff)
		return 0;
	switch (data[1] >> 4) {
	case 0:
		offset = 2;
		break;
	case 8:
		offset = 4;
		break;
	default:
		return -TOPAZ_FTS_FORMAT;
	}
	count = data[1] & 15;
	/* Empty frames may retain the last contact's coordinates. */
	if (!count)
		return 0;
	if (count > TOPAZ_FTS_CONTACTS)
		return -TOPAZ_FTS_COUNT;

	for (i = 0; i < TOPAZ_FTS_CONTACTS; i++) {
		const unsigned char *record = data + offset + i * 6;
		unsigned int event = record[0] >> 6, id = record[2] >> 4;
		unsigned int x, y;

		if ((record[0] == 0xff && record[1] == 0xff) || id == 15)
			break;
		if (id >= TOPAZ_FTS_CONTACTS || (seen & (1U << id)))
			return -TOPAZ_FTS_SLOT;
		seen |= 1U << id;
		if (event == 1) {
			lifted++;
			continue;
		}
		if (event == 3)
			continue;

		/* The three low bits on each axis are split across bytes 0 and 4. */
		x = ((record[0] & 15) * 256 + record[1]) * 8;
		y = ((record[2] & 15) * 256 + record[3]) * 8;
		x += (record[4] >> 6) * 2 + ((record[0] >> 5) & 1);
		y += ((record[4] >> 4) & 3) * 2 + ((record[0] >> 4) & 1);
		if (x >= TOPAZ_FTS_SIZE_X || y >= TOPAZ_FTS_SIZE_Y)
			return -TOPAZ_FTS_RANGE;
		points[id].x = x;
		points[id].y = y;
		active |= 1U << id;
		used++;
	}

	/* Accept a count of active contacts or of contacts plus explicit UPs.
	 * An unused record cannot explain a missing contact.
	 */
	if (count != used && count != used + lifted)
		return -TOPAZ_FTS_COUNT;
	return active;
}

#endif
