// SPDX-License-Identifier: GPL-2.0-only
/* Read-only Topaz SM5602 telemetry. Register reference: Siliconmitus 2018,
 * Xiaomi topaz-t-oss drivers/power/supply/nopmi/sm5602_fg.{c,h}.
 */
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/power_supply.h>

#include "sm5602_data.h"

static const enum power_supply_property sm5602_props[] = {
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
};

static int sm5602_property(struct power_supply *psy,
			    enum power_supply_property prop,
			    union power_supply_propval *val)
{
	struct i2c_client *client = power_supply_get_drvdata(psy);
	int status, version, reg, raw, ret;

	switch (prop) {
	case POWER_SUPPLY_PROP_CAPACITY:
		reg = SM5602_SOC;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		reg = SM5602_VOLTAGE;
		break;
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
		reg = SM5602_CYCLES;
		break;
	default:
		return -EINVAL;
	}

	status = i2c_smbus_read_word_data(client, SM5602_OP_STATUS);
	if (status < 0)
		return status;
	version = i2c_smbus_read_word_data(client, SM5602_PARAM_VERSION);
	if (version < 0)
		return version;
	ret = sm5602_ready(status, version);
	if (ret) {
		dev_warn_ratelimited(&client->dev,
				     "telemetry unavailable until gauge initialization and parameter version are valid\n");
		return ret;
	}

	raw = i2c_smbus_read_word_data(client, reg);
	if (raw < 0) {
		if (reg == SM5602_SOC)
			dev_warn_ratelimited(&client->dev, "SOC read failed (%d)\n", raw);
		return raw;
	}
	ret = sm5602_decode(reg, raw);
	if (ret < 0) {
		if (reg == SM5602_SOC)
			dev_warn_ratelimited(&client->dev, "SOC sample rejected (%s)\n",
					     raw == 0xffff ? "sentinel" : "negative sign");
		return ret;
	}
	val->intval = ret;
	return 0;
}

static const struct power_supply_desc sm5602_desc = {
	.name = "sm5602",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = sm5602_props,
	.num_properties = ARRAY_SIZE(sm5602_props),
	.get_property = sm5602_property,
};

static int sm5602_probe(struct i2c_client *client)
{
	struct power_supply_config cfg = {
		.drv_data = client,
		.fwnode = dev_fwnode(&client->dev),
		.no_wakeup_source = true,
	};
	struct power_supply *psy;
	int id;

	if (client->addr != 0x71)
		return dev_err_probe(&client->dev, -ENODEV, "unsupported I2C address\n");
	if (!i2c_check_functionality(client->adapter, I2C_FUNC_SMBUS_READ_WORD_DATA))
		return dev_err_probe(&client->dev, -ENODEV, "SMBus word reads are unavailable\n");
	id = i2c_smbus_read_word_data(client, SM5602_ID);
	if (id < 0)
		return dev_err_probe(&client->dev, id, "failed to read chip identity\n");
	if ((id & 0xf0) != 0x10)
		return dev_err_probe(&client->dev, -ENODEV, "unsupported chip identity\n");
	psy = devm_power_supply_register(&client->dev, &sm5602_desc, &cfg);
	if (IS_ERR(psy))
		return dev_err_probe(&client->dev, PTR_ERR(psy),
				     "failed to register battery power supply\n");
	return 0;
}

static const struct of_device_id sm5602_match[] = {
	{ .compatible = "sm,sm5602" },
	{ }
};
MODULE_DEVICE_TABLE(of, sm5602_match);

static struct i2c_driver sm5602_driver = {
	.probe = sm5602_probe,
	.driver = {
		.name = "sm5602-battery",
		.of_match_table = sm5602_match,
	},
};
module_i2c_driver(sm5602_driver);

MODULE_DESCRIPTION("Read-only SM5602 battery telemetry for Topaz");
MODULE_LICENSE("GPL");
