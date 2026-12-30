// SPDX-License-Identifier: GPL-2.0-only
/* A standalone framebuffer probe. No kernel jump, storage or peripheral writes. */
#include <stdint.h>
#include <string.h>
#include <libfdt.h>

#include "topaz-bootfb-fdt.h"
#include "framebuffer.h"

#define SCALE 4U
#define COLUMNS (TOPAZ_FB_WIDTH / (6U * SCALE))
#define ROWS (TOPAZ_FB_HEIGHT / (9U * SCALE))

/* Original 5 by 7 uppercase bitmap alphabet, followed by decimal digits. */
static const unsigned char glyphs[36][7] = {
	{14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30},
	{14, 17, 16, 16, 16, 17, 14}, {30, 17, 17, 17, 17, 17, 30},
	{31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
	{14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17},
	{31, 4, 4, 4, 4, 4, 31}, {7, 2, 2, 2, 18, 18, 12},
	{17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
	{17, 27, 21, 21, 17, 17, 17}, {17, 25, 25, 21, 19, 19, 17},
	{14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16},
	{14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
	{15, 16, 16, 14, 1, 1, 30}, {31, 4, 4, 4, 4, 4, 4},
	{17, 17, 17, 17, 17, 17, 14}, {17, 17, 17, 17, 17, 10, 4},
	{17, 17, 17, 21, 21, 27, 17}, {17, 17, 10, 4, 10, 17, 17},
	{17, 17, 10, 4, 4, 4, 4}, {31, 1, 2, 4, 8, 16, 31},
	{14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},
	{14, 17, 1, 2, 4, 8, 31}, {30, 1, 1, 14, 1, 1, 30},
	{2, 6, 10, 18, 31, 2, 2}, {31, 16, 16, 30, 1, 1, 30},
	{14, 16, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},
	{14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
};
static unsigned int row, column;
static int display_ready, fault_active;

static void put_char(unsigned char ch)
{
	volatile uint32_t *fb = (volatile uint32_t *)(uintptr_t)TOPAZ_FB_BASE;
	unsigned int x, y, bits, index = 36;

	if (ch == '\n') {
		column = 0;
		row++;
		return;
	}
	if (column == COLUMNS) {
		column = 0;
		row++;
	}
	if (row >= ROWS)
		return;
	if (ch >= 'A' && ch <= 'Z')
		index = ch - 'A';
	if (ch >= '0' && ch <= '9')
		index = ch - '0' + 26;
	for (y = 0; y < 7 * SCALE; y++) {
		bits = index < 36 ? glyphs[index][y / SCALE] : 0;
		for (x = 0; x < 5 * SCALE; x++)
			fb[(row * 9 * SCALE + y) * TOPAZ_FB_WIDTH +
			   column * 6 * SCALE + x] = bits & (16U >> (x / SCALE)) ?
				0x00ffffffU : 0x00101820U;
	}
	column++;
}

static void put_text(const char *text)
{
	while (*text)
		put_char(*text++);
}

static void put_hex(const char *label, uint64_t value)
{
	int shift;
	unsigned int digit;

	put_text(label);
	put_char(' ');
	for (shift = 60; shift >= 0; shift -= 4) {
		digit = (value >> shift) & 15;
		put_char(digit < 10 ? '0' + digit : 'A' + digit - 10);
	}
	put_char('\n');
}

static void park(void)
{
	for (;;)
		__asm__ volatile("dsb sy; wfe" ::: "memory");
}

void probe_fault(uint64_t esr, uint64_t elr, uint64_t far, uint64_t vector)
{
	if (display_ready && !fault_active) {
		fault_active = 1;
		put_text("EXCEPTION\n");
		put_hex("VECTOR", vector);
		put_hex("ESR", esr);
		put_hex("ELR", elr);
		put_hex("FAR", far);
	}
	park();
}

void probe_main(const void *fdt, uint64_t el, uint64_t sctlr)
{
	volatile uint32_t *fb = (volatile uint32_t *)(uintptr_t)TOPAZ_FB_BASE;
	const fdt32_t *value;
	uint64_t midr, mmfr0;
	unsigned int i;
	int length;

	if (!probe_framebuffer(fdt))
		park();
	display_ready = 1;
	for (i = 0; i < TOPAZ_FB_WIDTH * TOPAZ_FB_HEIGHT; i++)
		fb[i] = 0x00101820U;
	put_text("ORCA EARLY BOOT PROBE\n\n");
	put_text("ABL ENTRY REACHED\n");
	put_text("FRAMEBUFFER RESERVATION ACCEPTED\n");
	put_hex("CURRENT EL", el >> 2);
	put_hex("SCTLR", sctlr);
	__asm__ volatile("mrs %0, midr_el1" : "=r"(midr));
	__asm__ volatile("mrs %0, id_aa64mmfr0_el1" : "=r"(mmfr0));
	put_hex("MIDR", midr);
	put_hex("MMFR0", mmfr0);
	put_hex("DTB SIZE", fdt_totalsize(fdt));
	value = fdt_getprop(fdt, 0, "qcom,board-id", &length);
	if (value && length == 8) {
		put_hex("BOARD", fdt32_to_cpu(value[0]));
		put_hex("BOARD SUBTYPE", fdt32_to_cpu(value[1]));
	}
	put_hex("KERNEL FB GUARD", topaz_bootfb_fdt(fdt));
	put_text("\nLINUX NOT STARTED\n");
	put_text("NO STORAGE ACCESS\n");
	put_text("NO SLOT COMMANDS\n");
	put_text("TAKE A PHOTO OF THIS SCREEN\n");
	park();
}
