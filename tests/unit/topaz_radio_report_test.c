/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define __init
#define TOPAZ_QUP 0
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))

typedef uint32_t fdt32_t;
struct topaz_input_fdt { int node[1]; unsigned int gcc, gpio; };

static int present_uart, present_bt, property_bytes, property_reads;
static unsigned int properties;
static fdt32_t cells[9];
static char output[8192];
static size_t output_size;

static uint32_t fdt32_to_cpu(fdt32_t value)
{
	const unsigned char *bytes = (const unsigned char *)&value;

	return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
	       (uint32_t)bytes[2] << 8 | bytes[3];
}

static int scnprintf(char *buffer, size_t size, const char *format, ...)
{
	va_list args;
	int count;

	va_start(args, format);
	count = vsnprintf(buffer, size, format, args);
	va_end(args);
	assert(count >= 0 && size);
	return (size_t)count >= size ? (int)size - 1 : count;
}

static void pr_warn(const char *format, ...)
{
	va_list args;
	int count;

	va_start(args, format);
	count = vsnprintf(output + output_size, sizeof(output) - output_size, format, args);
	va_end(args);
	assert(count >= 0 && (size_t)count < sizeof(output) - output_size);
	output_size += count;
}

static const void *fdt_getprop(const void *fdt, int node, const char *name, int *length)
{
	static const char * const allowed[] = { "reg", "clocks", "interrupts-extended",
		"pinctrl-0", "pinctrl-1", "pinctrl-2", "pinctrl-3", "qca,bt-sw-ctrl-gpio" };
	size_t i;

	(void)fdt;
	assert(node == 2 || node == 3);
	for (i = 0; i < ARRAY_SIZE(allowed); i++)
		if (!strcmp(name, allowed[i]))
			break;
	assert(i < ARRAY_SIZE(allowed));
	assert((node == 3) == (i == 7));
	properties |= 1U << i;
	property_reads++;
	*length = property_bytes;
	return property_bytes < 0 ? NULL : cells;
}

static int fdt_path_offset(const void *fdt, const char *path)
{
	(void)fdt;
	if (strstr(path, "qup_uart"))
		return present_uart ? 2 : -1;
	assert(!strcmp(path, "/soc/bt_wcn3990"));
	return present_bt ? 3 : -1;
}

static int topaz_input_available(const void *fdt, int node)
{
	(void)fdt;
	assert(node == 2 || node == 3);
	return 1;
}

static int fdt_parent_offset(const void *fdt, int node)
{
	(void)fdt;
	assert(node == 2);
	return 1;
}

static int fdt_node_check_compatible(const void *fdt, int node, const char *name)
{
	(void)fdt;
	assert((node == 2 && !strcmp(name, "qcom,msm-geni-serial-hs")) ||
	       (node == 3 && !strcmp(name, "qca,wcn3990")));
	return 0;
}

static int fdt_first_subnode(const void *fdt, int node)
{
	(void)fdt;
	assert(node == 2);
	return -1;
}

static unsigned int topaz_ufs_provider(const void *fdt, const char *name)
{
	(void)fdt;
	assert(!strcmp(name, "arm,gic-v3"));
	return 0x30;
}

#include "radio-report-production.h"

static void reset(int length)
{
	present_uart = present_bt = 1;
	property_bytes = length;
	property_reads = properties = output_size = 0;
	memset(output, 0, sizeof(output));
	memset(cells, 0x11, sizeof(cells));
	memset(&cells[8], 0x77, sizeof(cells[8]));
}

static unsigned int bounded_lines(void)
{
	const char *start = output, *end;
	unsigned int count = 0;

	while ((end = strchr(start, '\n'))) {
		assert(end - start < 200);
		count++;
		start = end + 1;
	}
	assert(!*start);
	return count;
}

int main(void)
{
	const struct topaz_input_fdt input = { .node = { 1 }, .gcc = 0x10, .gpio = 0x20 };
	static const int lengths[] = { -1, 0, 1, 4, 32, 36, INT_MAX & ~3 };
	size_t i;

	for (i = 0; i < ARRAY_SIZE(lengths); i++) {
		reset(lengths[i]);
		topaz_radio_bt_report(NULL, &input);
		assert(property_reads == 8 && properties == 0xff);
		assert(bounded_lines() == 10);
		assert(!strstr(output, "77777777"));
		if (lengths[i] < 4)
			assert(!strstr(output, "11111111"));
	}
	reset(32);
	present_uart = present_bt = 0;
	topaz_radio_bt_report(NULL, &input);
	assert(!property_reads && bounded_lines() == 2);
	puts("bounded public radio diagnostics passed");
	return 0;
}
