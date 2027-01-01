/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define EPROBE_DEFER 517
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#define GFP_KERNEL 0
#define ATH10K_BUS_SNOC 1
#define ATH10K_DBG_SNOC 1
#define ATH10K_DEV_TYPE_LL 1
#define ATH10K_SNOC_FLAG_UNREGISTERING 0
#define ATH10K_SNOC_FLAG_REGISTERED 1
#define ATH10K_SNOC_FLAG_RECOVERY 2
#define ATH10K_FLAG_CRASH_FLUSH 0
#define ATH10K_QMI_EVENT_FW_READY_IND 1
#define ATH10K_QMI_EVENT_FW_DOWN_IND 2
#define IS_ERR(value) ((intptr_t)(value) < 0)
#define PTR_ERR(value) ((int)(intptr_t)(value))
#define ERR_PTR(value) ((void *)(intptr_t)(value))

typedef uint32_t u32;
typedef uint64_t u64;
struct device { int unused; };
struct platform_device { struct device dev; };
struct regulator_bulk_data { const char *supply; };
struct clk_bulk_data { const char *id; };
struct ath10k { void *ce_priv; unsigned long dev_flags; };
struct ath10k_snoc_drv_priv { u64 dma_mask; u32 msa_size, num_vregs; int hw_rev; };
struct ath10k_bus_params { int dev_type; u32 chip_id; };
struct ath10k_snoc {
	struct platform_device *dev;
	struct ath10k *ar;
	struct { void *bus_ops; } ce;
	struct { u32 soc_version; } target_info;
	void *pwrseq;
	struct regulator_bulk_data *vregs;
	struct clk_bulk_data *clks;
	u32 num_vregs, num_clks;
	unsigned long flags;
};

static struct platform_device platform;
static struct ath10k ar;
static struct ath10k_snoc snoc;
static struct ath10k_snoc_drv_priv description;
static struct regulator_bulk_data vregs[5];
static struct clk_bulk_data clks[2];
static int ath10k_snoc_hif_ops, ath10k_snoc_bus_ops, sequence;
static unsigned int failed_step, allocations, registered, recovered, probe_errors;
static int failure_errno;
static bool use_pwrseq;
static char cleanup[128], error_message[160], information[256];

static int inject(unsigned int step) { return failed_step == step ? failure_errno : 0; }
static bool test_bit(unsigned int bit, const unsigned long *value) { return *value & (1UL << bit); }
static void set_bit(unsigned int bit, unsigned long *value) { *value |= 1UL << bit; }

static void cleaned(const char *name)
{
	assert(strlen(cleanup) + strlen(name) + 2 < sizeof(cleanup));
	strcat(cleanup, name);
	strcat(cleanup, " ");
}

static int __attribute__((unused)) dev_err_probe(struct device *dev, int error, const char *format, ...)
{
	va_list args;
	int count;

	assert(dev == &platform.dev);
	probe_errors++;
	va_start(args, format);
	count = vsnprintf(error_message, sizeof(error_message), format, args);
	va_end(args);
	assert(count > 0 && (size_t)count < sizeof(error_message));
	return error;
}

static void __attribute__((unused)) ath10k_info(struct ath10k *value, const char *format, ...)
{
	va_list args;
	int count;
	size_t length = strlen(information);

	assert(value == &ar);
	va_start(args, format);
	count = vsnprintf(information + length, sizeof(information) - length, format, args);
	va_end(args);
	assert(count > 0 && (size_t)count < sizeof(information) - length);
}

#define ath10k_warn(value, ...) ((void)(value))
#define ath10k_err(value, ...) ((void)(value))
#define ath10k_dbg(value, mask, ...) ((void)(value), (void)(mask))
#define dev_err(value, ...) ((void)(value))

static const void *device_get_match_data(struct device *dev)
{
	assert(dev == &platform.dev);
	return inject(1) ? NULL : &description;
}

static int dma_set_mask_and_coherent(struct device *dev, u64 mask)
{
	assert(dev == &platform.dev && mask == description.dma_mask);
	return inject(2);
}

static struct ath10k *ath10k_core_create(size_t size, struct device *dev, int bus,
				       int revision, void *ops)
{
	assert(size == sizeof(snoc) && dev == &platform.dev && bus == ATH10K_BUS_SNOC);
	assert(revision == description.hw_rev && ops == &ath10k_snoc_hif_ops);
	return inject(3) ? NULL : &ar;
}

static struct ath10k_snoc *ath10k_snoc_priv(struct ath10k *value)
{
	assert(value == &ar);
	return &snoc;
}

static void platform_set_drvdata(struct platform_device *device, struct ath10k *value)
{
	assert(device == &platform && value == &ar);
}

static void ath10k_snoc_quirks_init(struct ath10k *value) { assert(value == &ar); }
#define SNOC_STEP(name, step) \
	static int name(struct ath10k *value) { assert(value == &ar); return inject(step); }
SNOC_STEP(ath10k_snoc_resource_init, 4)
SNOC_STEP(ath10k_snoc_setup_resource, 5)
SNOC_STEP(ath10k_snoc_request_irq, 6)
SNOC_STEP(ath10k_fw_init, 13)
SNOC_STEP(ath10k_modem_init, 15)

static void *devm_pwrseq_get(struct device *dev, const char *name)
{
	assert(dev == &platform.dev && !strcmp(name, "wlan"));
	if (inject(7))
		return ERR_PTR(failure_errno);
	return use_pwrseq ? &sequence : ERR_PTR(-EPROBE_DEFER);
}

static void *devm_kcalloc(struct device *dev, size_t count, size_t size, int flags)
{
	assert(dev == &platform.dev && flags == GFP_KERNEL);
	allocations++;
	if (allocations == 1) {
		assert(count >= 1 && count <= 5 && size == sizeof(*vregs));
		return inject(8) ? NULL : vregs;
	}
	assert(allocations == 2 && count == 2 && size == sizeof(*clks));
	return inject(10) ? NULL : clks;
}

static int devm_regulator_bulk_get(struct device *dev, unsigned int count,
				  struct regulator_bulk_data *values)
{
	static const char * const names[] = { "vdd-0.8-cx-mx", "vdd-1.8-xo", "vdd-1.3-rfa",
		"vdd-3.3-ch0", "vdd-3.3-ch1" };
	unsigned int expected = use_pwrseq ? 1 : description.num_vregs ?: ARRAY_SIZE(names), i;

	assert(dev == &platform.dev && count == expected && values == vregs);
	for (i = 0; i < count; i++)
		assert(!strcmp(values[i].supply, names[i]));
	return inject(9);
}

static int devm_clk_bulk_get_optional(struct device *dev, unsigned int count,
				      struct clk_bulk_data *values)
{
	assert(dev == &platform.dev && count == 2 && values == clks);
	assert(!strcmp(values[0].id, "cxo_ref_clk_pin") && !strcmp(values[1].id, "qdss"));
	return inject(11);
}

static int ath10k_setup_msa_resources(struct ath10k *value, u32 size)
{
	assert(value == &ar && size == description.msa_size);
	return inject(12);
}

static int ath10k_qmi_init(struct ath10k *value, u32 size)
{
	assert(value == &ar && size == description.msa_size);
	return inject(14);
}

#define SNOC_CLEAN(name, label) \
	static void name(struct ath10k *value) { assert(value == &ar); cleaned(label); }
SNOC_CLEAN(ath10k_qmi_deinit, "qmi")
SNOC_CLEAN(ath10k_fw_deinit, "firmware")
SNOC_CLEAN(ath10k_snoc_free_irq, "irq")
SNOC_CLEAN(ath10k_snoc_release_resource, "resources")
SNOC_CLEAN(ath10k_core_destroy, "core")

static int ath10k_core_register(struct ath10k *value, struct ath10k_bus_params *params)
{
	assert(value == &ar && params->dev_type == ATH10K_DEV_TYPE_LL);
	assert(params->chip_id == snoc.target_info.soc_version);
	registered++;
	return inject(100);
}

static void ath10k_core_start_recovery(struct ath10k *value)
{
	assert(value == &ar);
	recovered++;
}

#include "radio-snoc-production.h"

static void reset(void)
{
	memset(&ar, 0, sizeof(ar));
	memset(&snoc, 0, sizeof(snoc));
	memset(vregs, 0, sizeof(vregs));
	memset(clks, 0, sizeof(clks));
	cleanup[0] = error_message[0] = information[0] = 0;
	failed_step = allocations = registered = recovered = probe_errors = 0;
	failure_errno = -EIO;
	use_pwrseq = false;
	description = (struct ath10k_snoc_drv_priv){ .dma_mask = (1ULL << 35) - 1,
		.msa_size = 0x100000, .num_vregs = 4, .hw_rev = 1 };
	snoc.target_info.soc_version = 0x3990;
}

int main(void)
{
	static const struct { unsigned int step; const char *stage, *unwind; int fixed_errno; } failures[] = {
		{ 1, "descriptor", "", -EINVAL }, { 2, "DMA mask", "", 0 },
		{ 3, "core allocation", "", -ENOMEM }, { 4, "resources", "core ", 0 },
		{ 5, "copy engines", "core ", 0 }, { 6, "IRQs", "resources core ", 0 },
		{ 7, "power sequence", "irq resources core ", 0 },
		{ 8, "regulator allocation", "irq resources core ", -ENOMEM },
		{ 9, "regulators", "irq resources core ", 0 },
		{ 10, "clock allocation", "irq resources core ", -ENOMEM },
		{ 11, "clocks", "irq resources core ", 0 },
		{ 12, "MSA memory region", "irq resources core ", 0 },
		{ 13, "firmware", "irq resources core ", 0 },
		{ 14, "QMI client", "firmware irq resources core ", 0 },
		{ 15, "modem notifier", "qmi firmware irq resources core ", 0 },
	};
	unsigned int i, variant;
	int expected;
	char message[128];

	for (variant = 0; variant < 3; variant++) {
		reset();
		if (variant == 1) description.num_vregs = 0;
		if (variant == 2) use_pwrseq = true;
		assert(!ath10k_snoc_probe(&platform));
		assert(!registered && !cleanup[0] && !probe_errors);
		assert(strstr(information, "QMI WLFW lookup active"));
		assert(!ath10k_snoc_fw_indication(&ar, ATH10K_QMI_EVENT_FW_READY_IND));
		assert(registered == 1 && test_bit(ATH10K_SNOC_FLAG_REGISTERED, &snoc.flags));
		assert(strstr(information, "firmware ready, core registration queued"));
		assert(!ath10k_snoc_fw_indication(&ar, ATH10K_QMI_EVENT_FW_READY_IND));
		assert(registered == 1 && recovered == 1);
		assert(!ath10k_snoc_fw_indication(&ar, ATH10K_QMI_EVENT_FW_DOWN_IND));
		assert(test_bit(ATH10K_SNOC_FLAG_RECOVERY, &snoc.flags));
		assert(test_bit(ATH10K_FLAG_CRASH_FLUSH, &ar.dev_flags));
	}
	for (i = 0; i < ARRAY_SIZE(failures); i++) {
		for (variant = 0; variant < 2; variant++) {
			if (failures[i].step == 7 && variant == 1) continue;
			reset();
			failed_step = failures[i].step;
			failure_errno = variant ? -EPROBE_DEFER : -EIO;
			expected = failures[i].fixed_errno ?: failure_errno;
			assert(ath10k_snoc_probe(&platform) == expected);
			assert(!strcmp(cleanup, failures[i].unwind));
			snprintf(message, sizeof(message), "ORCA WLAN probe %s failed: %d\n", failures[i].stage, expected);
			assert(probe_errors == 1 && !strcmp(error_message, message));
			assert(!registered && !information[0]);
		}
	}
	reset();
	failed_step = 7;
	failure_errno = -EPROBE_DEFER;
	assert(!ath10k_snoc_probe(&platform) && snoc.num_vregs == 4);
	reset();
	failed_step = 100;
	failure_errno = -EIO;
	assert(ath10k_snoc_fw_indication(&ar, ATH10K_QMI_EVENT_FW_READY_IND) == -EIO);
	assert(registered == 1 && !test_bit(ATH10K_SNOC_FLAG_REGISTERED, &snoc.flags));
	assert(!information[0]);
	reset();
	set_bit(ATH10K_SNOC_FLAG_UNREGISTERING, &snoc.flags);
	assert(!ath10k_snoc_fw_indication(&ar, ATH10K_QMI_EVENT_FW_READY_IND) && !registered);
	puts("SNOC supplier failures and firmware readiness passed");
	return 0;
}
