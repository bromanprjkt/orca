// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <string.h>
#include "topaz-fts-report.h"

int main(void)
{
	struct topaz_fts_point points[TOPAZ_FTS_CONTACTS] = { 0 };
	unsigned char data[TOPAZ_FTS_BYTES];
	/* Slot 3 at (10799, 23999) and slot 7 at (10, 5). */
	unsigned char max[] = { 0x35, 0x45, 0x3b, 0xb7, 0xf0, 0 };
	unsigned char small[] = { 0x90, 1, 0x70, 0, 0x60, 0 };
	unsigned int i;

	assert(topaz_fts_chip_supported(0x54, 0x52));
	assert(topaz_fts_chip_supported(0x56, 0x52));
	assert(!topaz_fts_chip_supported(-5, 0x52));
	assert(!topaz_fts_chip_supported(0x54, -6));
	assert(!topaz_fts_chip_supported(0x54, 0x5c));
	assert(!topaz_fts_chip_supported(0x87, 0x26));
	assert(!topaz_fts_chip_supported(0xff, 0xff));
	assert(!topaz_fts_chip_supported(0, 0));

	memset(data, 0xff, sizeof(data));
	assert(topaz_fts_decode(data, sizeof(data), points) == 0);
	data[1] = 1;
	memcpy(data + 2, max, sizeof(max));
	assert(topaz_fts_decode(data, sizeof(data), points) == (1 << 3));
	assert(points[3].x == 10799 && points[3].y == 23999);
	for (i = 0; i < sizeof(data); i++)
		assert(topaz_fts_decode(data, i, points) == -TOPAZ_FTS_FORMAT);
	data[1] = 0;
	assert(topaz_fts_decode(data, sizeof(data), points) == 0);
	data[1] = 0x82;
	memcpy(data + 4, small, sizeof(small));
	memcpy(data + 10, max, sizeof(max));
	assert(topaz_fts_decode(data, sizeof(data), points) == ((1 << 7) | (1 << 3)));
	assert(points[7].x == 10 && points[7].y == 5);
	data[1] = 0x81;
	data[4] = 0x40; /* lift */
	assert(topaz_fts_decode(data, sizeof(data), points) == (1 << 3));
	/* The header can include an explicit lift alongside a live contact. */
	data[1] = 0x82;
	assert(topaz_fts_decode(data, sizeof(data), points) == (1 << 3));
	data[1] = 0x83;
	assert(topaz_fts_decode(data, sizeof(data), points) < 0);
	data[1] = 0x81;
	data[4] = 0xc0; /* no event */
	assert(topaz_fts_decode(data, sizeof(data), points) == (1 << 3));
	data[11]++; /* beyond x range */
	assert(topaz_fts_decode(data, sizeof(data), points) == -TOPAZ_FTS_RANGE);
	data[11]--;
	data[13]++; /* beyond y range */
	assert(topaz_fts_decode(data, sizeof(data), points) == -TOPAZ_FTS_RANGE);
	data[13]--;
	data[6] = 0x30; /* duplicate ID */
	assert(topaz_fts_decode(data, sizeof(data), points) == -TOPAZ_FTS_SLOT);
	/* A final UP clears the slot even when the header still reports one. */
	memset(data, 0xff, sizeof(data));
	data[1] = 1;
	memcpy(data + 2, small, sizeof(small));
	data[2] = 0x40;
	assert(topaz_fts_decode(data, sizeof(data), points) == 0);
	data[1] = 2;
	assert(topaz_fts_decode(data, sizeof(data), points) < 0);
	data[1] = 1;
	data[2] = 0xc0;
	assert(topaz_fts_decode(data, sizeof(data), points) < 0);
	memset(data, 0, sizeof(data));
	data[1] = 0x8a;
	for (i = 0; i < 10; i++)
		data[6 + i * 6] = i << 4;
	assert(topaz_fts_decode(data, sizeof(data), points) == 1023);
	data[1] = 0x89; /* count mismatch */
	assert(topaz_fts_decode(data, sizeof(data), points) == -TOPAZ_FTS_COUNT);
	data[1] = 0x8b;
	assert(topaz_fts_decode(data, sizeof(data), points) == -TOPAZ_FTS_COUNT);
	data[1] = 0x4a; /* unsupported format */
	assert(topaz_fts_decode(data, sizeof(data), points) == -TOPAZ_FTS_FORMAT);
	data[1] = 0x8a;
	data[60] = 0xa0; /* invalid slot ID */
	assert(topaz_fts_decode(data, sizeof(data), points) < 0);
	return 0;
}
