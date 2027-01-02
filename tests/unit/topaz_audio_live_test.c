/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <libfdt.h>
#include "topaz-audio-fdt.h"

#define __init
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
typedef uint32_t u32;
typedef uint64_t u64;
typedef uint64_t phys_addr_t;

struct device_node {
	unsigned int phandle, cells;
	bool present, available, compatible, property;
};
struct reserved_mem { uint64_t base, size; };
struct memblock_region { uint64_t base, size; bool nomap; };
static struct device_node nodes[3];
static struct reserved_mem memory;
static struct memblock_region ranges[2];
static fdt32_t reg[4];
static bool memory_present;
static unsigned int references, released, checks;
#define for_each_mem_region(r) for ((r) = ranges; (r) < ranges + 2; (r)++)

static struct device_node *of_find_node_by_path(const char *path)
{
	unsigned int index;

	if (!strcmp(path, "/soc/rpm-glink/rpm-requests/clock-controller")) index = 0;
	else {
		assert(!strcmp(path, "/soc/rpm-glink/rpm-requests/power-controller"));
		index = 1;
	}
	if (!nodes[index].present) return NULL;
	references++;
	return &nodes[index];
}

static bool of_device_is_available(struct device_node *node)
{
	return node->available;
}

static bool of_device_is_compatible(struct device_node *node, const char *type)
{
	assert(!strcmp(type, node == nodes ? "qcom,rpmcc-sm6225" : "qcom,sm6225-rpmpd"));
	return node->compatible;
}

static int of_property_read_u32(struct device_node *node, const char *name, u32 *value)
{
	assert(!strcmp(name, node == nodes ? "#clock-cells" : "#power-domain-cells"));
	if (!node->property) return -1;
	*value = node->cells;
	return 0;
}

static void of_node_put(struct device_node *node)
{
	if (node) released++;
}

static struct device_node *of_find_node_by_phandle(unsigned int handle)
{
	assert(handle == 0x52);
	if (!nodes[2].present) return NULL;
	references++;
	return &nodes[2];
}

static struct reserved_mem *of_reserved_mem_lookup(struct device_node *node)
{
	assert(node == nodes + 2);
	return memory_present ? &memory : NULL;
}

int fdt_node_offset_by_phandle(const void *fdt, uint32_t handle)
{
	assert(fdt == reg && handle == 0x52);
	return 1;
}

const void *fdt_getprop(const void *fdt, int offset, const char *name, int *length)
{
	assert(fdt == reg && offset == 1 && !strcmp(name, "reg") && !length);
	return reg;
}

static bool memblock_is_nomap(struct memblock_region *region)
{
	return region->nomap;
}

#include "audio-live-production.h"

static void reset(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(nodes); i++)
		nodes[i] = (struct device_node){ .phandle = 0x60 + i, .cells = 1,
			.present = true, .available = true, .compatible = true, .property = true };
	ranges[0] = (struct memblock_region){ .base = 0x50000000, .size = 0x10000000, .nomap = true };
	ranges[1] = (struct memblock_region){};
	memory = (struct reserved_mem){ .base = 0x53800000, .size = 0x1e00000 };
	reg[0] = 0; reg[1] = cpu_to_fdt32(0x53800000);
	reg[2] = 0; reg[3] = cpu_to_fdt32(0x1e00000);
	memory_present = true;
	references = released = 0;
}

static void valid(void)
{
	struct topaz_audio_fdt board = { .pas_memory = 0x52 };

	assert(!topaz_audio_pas_live(reg, &board));
	assert(board.rpmcc == 0x60 && board.rpmpd == 0x61 && references == released);
	checks++;
}

static void invalid(const char *wanted)
{
	struct topaz_audio_fdt board = { .pas_memory = 0x52 };
	const char *reason = topaz_audio_pas_live(reg, &board);

	assert(reason && !strcmp(reason, wanted));
	assert(!board.rpmcc && !board.rpmpd && references == released);
	checks++;
}

int main(void)
{
	unsigned int i;

	reset(); valid();
	for (i = 0; i < 2; i++) {
		reset(); nodes[i].present = false; invalid("ADSP RPM suppliers");
		reset(); nodes[i].phandle = 0; invalid("ADSP RPM suppliers");
		reset(); nodes[i].available = false; invalid("ADSP RPM suppliers");
		reset(); nodes[i].compatible = false; invalid("ADSP RPM suppliers");
		reset(); nodes[i].property = false; invalid("ADSP RPM suppliers");
		reset(); nodes[i].cells = 0; invalid("ADSP RPM suppliers");
		reset(); nodes[i].cells = 2; invalid("ADSP RPM suppliers");
	}
	reset(); nodes[2].present = false; invalid("ADSP Linux reservation");
	reset(); memory_present = false; invalid("ADSP Linux reservation");
	reset(); memory.base += 4096; invalid("ADSP Linux reservation");
	reset(); memory.size -= 4096; invalid("ADSP Linux reservation");
	reset(); memory.size = 0x2300000; reg[3] = cpu_to_fdt32(0x2300000); valid();
	reset(); memory.size = 0; reg[3] = 0; invalid("ADSP Linux reservation");
	reset(); memory.size = 0x2300001; reg[3] = cpu_to_fdt32(0x2300001);
	invalid("ADSP Linux reservation");
	reset(); ranges[0].nomap = false; invalid("ADSP Linux reservation");
	reset(); ranges[0].base = memory.base + 4096; invalid("ADSP Linux reservation");
	reset(); ranges[0].size = memory.base + memory.size - ranges[0].base - 4096;
	invalid("ADSP Linux reservation");
	reset(); ranges[1] = ranges[0]; ranges[0].nomap = false; valid();
	reset();
	memory.base += UINT64_C(0x100000000);
	ranges[0].base += UINT64_C(0x100000000);
	reg[0] = cpu_to_fdt32(1);
	valid();
	printf("ADSP live resource fixture passed %u checks\n", checks);
	return 0;
}
