/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define EPROBE_DEFER 517
#define MAX_ASSIGN_COUNT 3
#define ELFCLASS32 1
#define ELFCLASS64 2
#define EM_NONE 0
#define RPROC_COREDUMP_DISABLED 0
#define RPROC_DETACHED 9
#define min_t(type, a, b) ((type)(a) < (type)(b) ? (type)(a) : (type)(b))
#define IS_ERR(value) ((intptr_t)(value) < 0)
#define PTR_ERR(value) ((int)(intptr_t)(value))

struct device_node { int unused; };
struct device { struct device_node *of_node; };
struct platform_device { struct device dev; };
struct rproc_ops { int unused; };
struct rproc { void *priv; bool has_iommu, auto_boot; int dump_conf, state; };
struct pas_context { bool use_tzmem; };
struct qcom_pas {
	struct device *dev;
	struct rproc *rproc;
	struct device *proxy_pds[3];
	struct platform_device *bam_dmux;
	struct pas_context *pas_ctx, *dtb_pas_ctx;
	const char *info_name, *dtb_firmware_name;
	int minidump_id, pas_id, lite_pas_id, lite_dtb_pas_id, smem_host_id;
	int region_assign_idx, region_assign_count, region_assign_vmid, dtb_pas_id;
	int proxy_pd_count, q6v5, glink_subdev, smd_subdev, pdm_subdev, ssr_subdev;
	unsigned int proxy_pd_state;
	bool decrypt_shutdown, region_assign_shared, uses_elf64;
	void *sysmon;
};
struct qcom_pas_data {
	const char *firmware_name, *dtb_firmware_name, *sysmon_name, *load_state, *ssr_name;
	char **proxy_pd_names;
	int minidump_id, pas_id, lite_pas_id, lite_dtb_pas_id, smem_host_id;
	int region_assign_idx, region_assign_count, region_assign_vmid, dtb_pas_id;
	int crash_reason_smem, ssctl_id;
	unsigned int proxy_pd_state;
	bool auto_boot, uses_elf64, decrypt_shutdown, region_assign_shared, needs_tzmem, early_boot;
};

static struct rproc_ops qcom_pas_ops, qcom_pas_minidump_ops;
static struct qcom_pas_data description;
static struct qcom_pas pas;
static struct rproc remoteproc;
static struct pas_context context, dtb_context;
static unsigned int failed_step;
static int failure_errno, error_count;
static char error_message[128], cleanup[256];

static int inject(unsigned int step)
{
	return failed_step == step ? failure_errno : 0;
}

static void cleaned(const char *name)
{
	assert(strlen(cleanup) + strlen(name) + 1 < sizeof(cleanup));
	strcat(cleanup, name);
	strcat(cleanup, " ");
}

static const void *of_device_get_match_data(struct device *dev)
{
	(void)dev;
	return inject(1) ? NULL : &description;
}

static bool qcom_pas_is_available(void) { return !inject(2); }

static int dev_err_probe(struct device *dev, int error, const char *format, ...)
{
	va_list args;
	int count;

	(void)dev;
	error_count++;
	va_start(args, format);
	count = vsnprintf(error_message, sizeof(error_message), format, args);
	va_end(args);
	assert(count > 0 && (size_t)count < sizeof(error_message));
	return error;
}

static int of_property_read_string(struct device_node *node, const char *name, const char **value)
{
	(void)node; (void)value;
	assert(!strcmp(name, "firmware-name"));
	return inject(3) ?: -EINVAL;
}

static int of_property_read_string_index(struct device_node *node, const char *name,
					 unsigned int index, const char **value)
{
	(void)node; (void)value;
	assert(!strcmp(name, "firmware-name") && index == 1);
	return inject(4) ?: -EINVAL;
}

static struct rproc *devm_rproc_alloc(struct device *dev, const char *name,
				     const struct rproc_ops *ops, const char *firmware, size_t size)
{
	(void)dev;
	assert(name == description.sysmon_name && firmware == description.firmware_name);
	assert(ops == &qcom_pas_ops && size == sizeof(pas));
	remoteproc.priv = &pas;
	pas.pas_ctx = &context;
	pas.dtb_pas_ctx = &dtb_context;
	return inject(5) ? NULL : &remoteproc;
}

static bool of_property_present(struct device_node *node, const char *name)
{
	(void)node;
	assert(!strcmp(name, "iommus"));
	return false;
}

static void rproc_coredump_set_elf_info(struct rproc *rproc, int elf, int machine)
{
	assert(rproc == &remoteproc && elf == ELFCLASS64 && machine == EM_NONE);
}

static void platform_set_drvdata(struct platform_device *device, struct qcom_pas *value)
{
	(void)device;
	assert(value == &pas);
}

static int device_init_wakeup(struct device *dev, bool enable)
{
	(void)dev;
	if (enable)
		return inject(6);
	cleaned("wakeup");
	return 0;
}

#define PAS_STEP(name, step) \
	static int name(struct qcom_pas *value) { assert(value == &pas); return inject(step); }
PAS_STEP(qcom_pas_alloc_memory_region, 7)
PAS_STEP(qcom_pas_assign_memory_region, 8)
PAS_STEP(qcom_pas_init_clock, 9)
PAS_STEP(qcom_pas_init_regulator, 10)

static int qcom_pas_pds_attach(struct device *dev, struct device **pds, char **names)
{
	(void)dev;
	assert(pds == pas.proxy_pds && names == description.proxy_pd_names);
	return inject(11) ?: 1;
}

static void qcom_pas_handover(void *value) { (void)value; }

static int qcom_q6v5_init(int *q6, struct platform_device *dev, struct rproc *rproc,
			    int smem, const char *load, void (*handover)(void *))
{
	(void)dev;
	assert(q6 == &pas.q6v5 && rproc == &remoteproc && smem == 421);
	assert(load == description.load_state && handover == qcom_pas_handover);
	return inject(12);
}

static void qcom_add_glink_subdev(struct rproc *rproc, int *subdev, const char *name)
{
	assert(rproc == &remoteproc && subdev == &pas.glink_subdev && name == description.ssr_name);
}

#define ADD_SUBDEV(name, member) \
	static void name(struct rproc *rproc, int *subdev) \
	{ assert(rproc == &remoteproc && subdev == &pas.member); }
ADD_SUBDEV(qcom_add_smd_subdev, smd_subdev)
ADD_SUBDEV(qcom_add_pdm_subdev, pdm_subdev)

static void *qcom_add_sysmon_subdev(struct rproc *rproc, const char *name, int ssctl)
{
	assert(rproc == &remoteproc && name == description.sysmon_name && ssctl == 0x12);
	return inject(13) ? (void *)(intptr_t)failure_errno : (void *)1;
}

static void qcom_add_ssr_subdev(struct rproc *rproc, int *subdev, const char *name)
{
	assert(rproc == &remoteproc && subdev == &pas.ssr_subdev && name == description.ssr_name);
}

static int rproc_add(struct rproc *rproc)
{
	assert(rproc == &remoteproc);
	return inject(14);
}

static struct device_node *of_get_compatible_child(struct device_node *node, const char *name)
{
	(void)node;
	assert(!strcmp(name, "qcom,bam-dmux"));
	return NULL;
}

static struct platform_device *of_platform_device_create(struct device_node *node,
						const char *name, struct device *dev)
{
	(void)dev;
	assert(!node && !name);
	return NULL;
}

static void of_node_put(struct device_node *node) { assert(!node); }

#define REMOVE_SUBDEV(name, member, event) \
	static void name(struct rproc *rproc, int *subdev) \
	{ assert(rproc == &remoteproc && subdev == &pas.member); cleaned(event); }
REMOVE_SUBDEV(qcom_remove_ssr_subdev, ssr_subdev, "ssr")
REMOVE_SUBDEV(qcom_remove_pdm_subdev, pdm_subdev, "pdm")
REMOVE_SUBDEV(qcom_remove_smd_subdev, smd_subdev, "smd")
REMOVE_SUBDEV(qcom_remove_glink_subdev, glink_subdev, "glink")

static void qcom_remove_sysmon_subdev(void *sysmon) { assert(sysmon == (void *)1); cleaned("sysmon"); }
static void qcom_q6v5_deinit(int *q6) { assert(q6 == &pas.q6v5); cleaned("q6"); }
static void qcom_pas_unassign_memory_region(struct qcom_pas *value) { assert(value == &pas); cleaned("memory"); }

static void qcom_pas_pds_detach(struct qcom_pas *value, struct device **pds, int count)
{
	assert(value == &pas && pds == pas.proxy_pds && count == 1);
	cleaned("pds");
}

#include "radio-probe-production.h"

static void reset(unsigned int step, int error)
{
	memset(&pas, 0, sizeof(pas));
	memset(&remoteproc, 0, sizeof(remoteproc));
	memset(error_message, 0, sizeof(error_message));
	memset(cleanup, 0, sizeof(cleanup));
	error_count = 0;
	failed_step = step;
	failure_errno = error;
	description = (struct qcom_pas_data){ .firmware_name = "modem.mdt",
		.dtb_firmware_name = "modem-dtb.mdt", .sysmon_name = "modem",
		.pas_id = 4, .dtb_pas_id = 5, .uses_elf64 = true, .crash_reason_smem = 421,
		.ssr_name = "mpss", .ssctl_id = 0x12, .proxy_pd_state = 384 };
}

int main(void)
{
	static const char * const stages[] = { NULL, "descriptor", "SCM availability",
		"firmware property", "DTB firmware property", "remoteproc allocation",
		"wakeup", "memory region", "memory assignment", "clocks", "regulators",
		"proxy power domains", "Q6V5 initialization", "sysmon", "remoteproc registration" };
	struct platform_device device = {};
	char expected[128];
	unsigned int i, deferred;
	const char *expected_cleanup;
	int error;

	for (deferred = 0; deferred <= 1; deferred++) {
		for (i = 1; i < sizeof(stages) / sizeof(stages[0]); i++) {
			error = deferred ? -EPROBE_DEFER : -EIO;
			reset(i, error);
			if (i == 1) error = -EINVAL;
			if (i == 2) error = -EPROBE_DEFER;
			if (i == 5) error = -ENOMEM;
			assert(qcom_pas_probe(&device) == error);
			snprintf(expected, sizeof(expected), "ORCA PAS probe %s failed: %d\n", stages[i], error);
			assert(error_count == 1 && !strcmp(error_message, expected));
			expected_cleanup = "";
			if (i >= 6) expected_cleanup = "wakeup ";
			if (i >= 9) expected_cleanup = "memory wakeup ";
			if (i == 12) expected_cleanup = "pds memory wakeup ";
			if (i == 13) expected_cleanup = "pdm smd glink q6 pds memory wakeup ";
			if (i == 14) expected_cleanup = "ssr sysmon pdm smd glink q6 pds memory wakeup ";
			assert(!strcmp(cleanup, expected_cleanup));
		}
	}
	reset(0, 0);
	assert(!qcom_pas_probe(&device) && !error_count && !*cleanup);
	assert(pas.uses_elf64 && pas.proxy_pd_state == 384 && pas.proxy_pd_count == 1);
	assert(!remoteproc.auto_boot && remoteproc.dump_conf == RPROC_COREDUMP_DISABLED);
	puts("PAS probe stages and cleanup passed");
	return 0;
}
