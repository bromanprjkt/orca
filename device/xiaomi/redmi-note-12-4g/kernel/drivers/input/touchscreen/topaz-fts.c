// SPDX-License-Identifier: GPL-2.0-only
/* High-resolution Topaz FTS input, GPIO power and reset. No firmware writes. */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>

#include "topaz-fts-report.h"

struct topaz_fts {
	struct i2c_client *client;
	struct input_dev *input;
	struct gpio_desc *avdd;
	struct gpio_desc *reset;
	struct gpio_desc *irq_gpio;
	unsigned int irq_count, reports, errors[TOPAZ_FTS_ERRORS];
	u8 report_reg;
	u8 data[TOPAZ_FTS_BYTES];
};

static irqreturn_t topaz_fts_irq(int irq, void *context)
{
	struct topaz_fts *ts = context;
	struct topaz_fts_point points[TOPAZ_FTS_CONTACTS];
	struct input_dev *input = ts->input;
	struct i2c_client *client = ts->client;
	struct i2c_msg msgs[] = {
		{ .addr = client->addr, .len = 1, .buf = &ts->report_reg },
		{ .addr = client->addr, .flags = I2C_M_RD,
		  .len = sizeof(ts->data), .buf = ts->data },
	};
	int active, ret, slot;

	/* Only the threaded IRQ handler updates these counters. */
	WRITE_ONCE(ts->irq_count, ts->irq_count + 1);
	ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));
	if (ret != ARRAY_SIZE(msgs)) {
		WRITE_ONCE(ts->errors[TOPAZ_FTS_IO], ts->errors[TOPAZ_FTS_IO] + 1);
		dev_warn_ratelimited(&client->dev, "report read failed (%d)\n", ret);
		return IRQ_HANDLED;
	}
	active = topaz_fts_decode(ts->data, sizeof(ts->data), points);
	if (active < 0) {
		WRITE_ONCE(ts->errors[-active], ts->errors[-active] + 1);
		dev_warn_ratelimited(&client->dev, "invalid touch report (reason %d)\n", -active);
		return IRQ_HANDLED;
	}

	for (slot = 0; slot < TOPAZ_FTS_CONTACTS; slot++) {
		if (!(active & BIT(slot)))
			continue;
		input_mt_slot(input, slot);
		input_mt_report_slot_state(input, MT_TOOL_FINGER, true);
		input_report_abs(input, ABS_MT_POSITION_X, points[slot].x);
		input_report_abs(input, ABS_MT_POSITION_Y, points[slot].y);
	}
	input_mt_sync_frame(input);
	input_sync(input);
	WRITE_ONCE(ts->reports, ts->reports + 1);
	return IRQ_HANDLED;
}

static ssize_t stats_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct topaz_fts *ts = dev_get_drvdata(dev);
	unsigned int errors[TOPAZ_FTS_ERRORS], total = 0, i;

	/* Counts only, never record contact coordinates or a hardware identifier. */
	for (i = 0; i < TOPAZ_FTS_ERRORS; i++) {
		errors[i] = READ_ONCE(ts->errors[i]);
		total += errors[i];
	}
	return sysfs_emit(buf,
		"irq=%u reports=%u errors=%u i2c=%u format=%u count=%u slot=%u range=%u\n",
		READ_ONCE(ts->irq_count), READ_ONCE(ts->reports), total,
		errors[TOPAZ_FTS_IO], errors[TOPAZ_FTS_FORMAT], errors[TOPAZ_FTS_COUNT],
		errors[TOPAZ_FTS_SLOT], errors[TOPAZ_FTS_RANGE]);
}
static DEVICE_ATTR_RO(stats);

static struct attribute *topaz_fts_attrs[] = {
	&dev_attr_stats.attr,
	NULL
};
ATTRIBUTE_GROUPS(topaz_fts);

static void topaz_fts_power_off(void *context)
{
	struct topaz_fts *ts = context;

	gpiod_set_value_cansleep(ts->reset, 1);
	gpiod_set_value_cansleep(ts->avdd, 0);
}

static int topaz_fts_start(struct topaz_fts *ts)
{
	struct device *dev = &ts->client->dev;
	int hi = 0, lo = 0, retry, ret;

	ts->irq_gpio = devm_gpiod_get(dev, "irq", GPIOD_IN);
	if (IS_ERR(ts->irq_gpio))
		return dev_err_probe(dev, PTR_ERR(ts->irq_gpio), "IRQ GPIO unavailable\n");
	ret = gpiod_to_irq(ts->irq_gpio);
	if (ret < 0)
		return dev_err_probe(dev, ret, "IRQ mapping unavailable\n");
	if (ret != ts->client->irq)
		return dev_err_probe(dev, -EINVAL, "IRQ mapping disagrees with DT\n");
	ts->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ts->reset))
		return dev_err_probe(dev, PTR_ERR(ts->reset), "reset GPIO unavailable\n");
	ts->avdd = devm_gpiod_get(dev, "avdd", GPIOD_OUT_HIGH);
	if (IS_ERR(ts->avdd))
		return dev_err_probe(dev, PTR_ERR(ts->avdd), "AVDD GPIO unavailable\n");
	ret = devm_add_action_or_reset(dev, topaz_fts_power_off, ts);
	if (ret)
		return ret;
	usleep_range(10000, 12000);
	/* reset-gpios is active-low. 0 releases reset after AVDD has settled. */
	gpiod_set_value_cansleep(ts->reset, 0);
	msleep(200);
	for (retry = 0; retry < 40; retry++) {
		hi = i2c_smbus_read_byte_data(ts->client, 0xa3);
		lo = i2c_smbus_read_byte_data(ts->client, 0x9f);
		if (topaz_fts_chip_supported(hi, lo)) {
			dev_info(dev, "FTS firmware ID %02x%02x ready, IRQ %d\n",
				 hi, lo, ts->client->irq);
			return 0;
		}
		msleep(50);
	}
	dev_err(dev, "FTS firmware not ready or unsupported ID (%d, %d)\n", hi, lo);
	return -ENODEV;
}

static int topaz_fts_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct input_dev *input;
	struct topaz_fts *ts;
	u32 x, y;
	int ret;

	/* Do not infer this wire format from a generic FTS compatible or address. */
	if (!of_device_is_compatible(dev->of_node, "xiaomi,topaz-fts") ||
	    client->addr != 0x38 || client->irq <= 0 ||
	    device_property_read_u32(dev, "touchscreen-size-x", &x) ||
	    device_property_read_u32(dev, "touchscreen-size-y", &y) ||
	    x != TOPAZ_FTS_SIZE_X || y != TOPAZ_FTS_SIZE_Y)
		return -ENODEV;
	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -EOPNOTSUPP;

	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;
	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	ts->input = input;
	ts->client = client;
	ts->report_reg = 0x01;
	i2c_set_clientdata(client, ts);
	ret = topaz_fts_start(ts);
	if (ret)
		return ret;
	input->name = "Topaz FTS";
	input->id.bustype = BUS_I2C;
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, x - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, y - 1, 0, 0);
	ret = input_mt_init_slots(input, TOPAZ_FTS_CONTACTS,
				  INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (ret)
		return ret;
	ret = input_register_device(input);
	if (ret)
		return ret;
	return devm_request_threaded_irq(dev, client->irq, NULL, topaz_fts_irq,
					 IRQF_ONESHOT, dev_name(dev), ts);
}

static const struct of_device_id topaz_fts_of_match[] = {
	{ .compatible = "xiaomi,topaz-fts" },
	{ }
};
MODULE_DEVICE_TABLE(of, topaz_fts_of_match);

static struct i2c_driver topaz_fts_driver = {
	.driver = {
		.name = "topaz-fts",
		.of_match_table = topaz_fts_of_match,
		.dev_groups = topaz_fts_groups,
	},
	.probe = topaz_fts_probe,
};
module_i2c_driver(topaz_fts_driver);

MODULE_DESCRIPTION("Topaz high-resolution FTS reports");
MODULE_LICENSE("GPL");
