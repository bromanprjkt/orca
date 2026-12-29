// SPDX-License-Identifier: GPL-2.0-only
/* High-resolution FTS reports on Topaz. Requires an already running controller. */
#include <linux/i2c.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>

#include "topaz-fts-report.h"

struct topaz_fts {
	struct i2c_client *client;
	struct input_dev *input;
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

	ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));
	if (ret != ARRAY_SIZE(msgs)) {
		dev_warn_ratelimited(&client->dev, "report read failed (%d)\n", ret);
		return IRQ_HANDLED;
	}
	active = topaz_fts_decode(ts->data, sizeof(ts->data), points);
	if (active < 0) {
		dev_warn_ratelimited(&client->dev, "invalid touch report\n");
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
	return IRQ_HANDLED;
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
	},
	.probe = topaz_fts_probe,
};
module_i2c_driver(topaz_fts_driver);

MODULE_DESCRIPTION("Topaz high-resolution FTS reports");
MODULE_LICENSE("GPL");
