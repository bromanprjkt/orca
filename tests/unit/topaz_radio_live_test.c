/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define __init

typedef unsigned int u32;

struct device_node {
	unsigned int phandle;
	bool compatible;
};

static struct device_node supplier;
static bool present;
static unsigned int references, released;
static const char *lookup = "/supplier";
static char regulator_name[24];
static u32 regulator_min, regulator_max;
static unsigned int missing_properties;

static struct device_node *of_find_node_by_path(const char *path)
{
	assert(!strcmp(path, lookup));
	if (present)
		references++;
	return present ? &supplier : NULL;
}

static bool of_device_is_compatible(struct device_node *node, const char *type)
{
	assert(node == &supplier && !strcmp(type, "qcom,rpmcc-sm6225"));
	return node->compatible;
}

static void of_node_put(struct device_node *node)
{
	if (node) {
		assert(node == &supplier);
		released++;
	}
}

static int of_property_read_string(struct device_node *node, const char *name,
				   const char **value)
{
	assert(node == &supplier && !strcmp(name, "regulator-name"));
	if (missing_properties & 1)
		return -1;
	*value = regulator_name;
	return 0;
}

static int of_property_read_u32(struct device_node *node, const char *name, u32 *value)
{
	assert(node == &supplier);
	if (!strcmp(name, "regulator-min-microvolt")) {
		if (missing_properties & 2)
			return -1;
		*value = regulator_min;
	} else {
		assert(!strcmp(name, "regulator-max-microvolt"));
		if (missing_properties & 4)
			return -1;
		*value = regulator_max;
	}
	return 0;
}

#include "radio-live-production.h"

static void regulators(void)
{
	static const struct { const char *name; u32 low, high; } rails[] = {
		{ "l8", 640000, 640000 }, { "l9", 1800000, 1800000 },
		{ "l16", 1800000, 1800000 }, { "l17", 1304000, 1304000 },
		{ "l23", 3200000, 3312000 },
	};
	char path[128];
	unsigned int i, missing, handle;

	for (i = 0; i < sizeof(rails) / sizeof(rails[0]); i++) {
		snprintf(path, sizeof(path), "/soc/rpm-glink/rpm-requests/regulators/%s", rails[i].name);
		lookup = path;
		snprintf(regulator_name, sizeof(regulator_name), "pm6125_%s", rails[i].name);
		regulator_min = rails[i].low;
		regulator_max = rails[i].high;
		present = false;
		handle = 0;
		assert(topaz_radio_ldo(rails[i].name, rails[i].low, rails[i].high, &handle));
		assert(!handle);
		present = true;
		supplier.phandle = 0;
		handle = 123;
		assert(!topaz_radio_ldo(rails[i].name, rails[i].low, rails[i].high, &handle));
		assert(handle == 123);
		supplier.phandle = 20 + i;
		assert(topaz_radio_ldo(rails[i].name, rails[i].low, rails[i].high, &handle));
		assert(handle == supplier.phandle);
		regulator_name[0] = 'x';
		assert(!topaz_radio_ldo(rails[i].name, rails[i].low, rails[i].high, &handle));
		regulator_name[0] = 'p';
		regulator_min++;
		assert(!topaz_radio_ldo(rails[i].name, rails[i].low, rails[i].high, &handle));
		regulator_min--;
		regulator_max++;
		assert(!topaz_radio_ldo(rails[i].name, rails[i].low, rails[i].high, &handle));
		regulator_max--;
		for (missing = 1; missing <= 4; missing <<= 1) {
			missing_properties = missing;
			assert(!topaz_radio_ldo(rails[i].name, rails[i].low, rails[i].high, &handle));
		}
		missing_properties = 0;
		assert(handle == supplier.phandle && references == released);
	}
}

int main(void)
{
	unsigned int handle = 123;

	assert(!topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", &handle, true));
	assert(handle == 123);
	assert(topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", &handle, false));
	assert(handle == 123);
	assert(topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", NULL, false));
	present = supplier.compatible = true;
	assert(!topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", &handle, true));
	assert(handle == 123);
	assert(!topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", &handle, false));
	assert(topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", NULL, true));
	supplier.phandle = 17;
	assert(topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", &handle, true));
	assert(handle == 17);
	assert(topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", NULL, true));
	supplier.compatible = false;
	assert(!topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", &handle, true));
	assert(!topaz_radio_live("/supplier", "qcom,rpmcc-sm6225", NULL, true));
	assert(handle == 17 && references == released);
	regulators();
	puts("Production radio live supplier phandle and compatibility cases passed");
	return 0;
}
