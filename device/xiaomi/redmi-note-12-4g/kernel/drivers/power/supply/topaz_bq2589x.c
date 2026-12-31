// SPDX-License-Identifier: GPL-2.0-only
/* Topaz BQ2589x telemetry. Field definitions follow Linux bq25890_charger.c.
 * Read REG0B and REG14 only. REG0C contains latched faults, do not consume it.
 */
#include <linux/bitfield.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/power_supply.h>

static const enum power_supply_property topaz_usb_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_STATUS,
};

static int topaz_usb_property(struct power_supply *psy,
			      enum power_supply_property prop,
			      union power_supply_propval *val)
{
	struct i2c_client *client = power_supply_get_drvdata(psy);
	int state = i2c_smbus_read_byte_data(client, 0x0b);
	bool online;

	if (state < 0)
		return state;
	online = (state & BIT(2)) && FIELD_GET(GENMASK(7, 5), state) != 7;
	if (prop == POWER_SUPPLY_PROP_ONLINE) {
		val->intval = online;
		return 0;
	}
	if (prop != POWER_SUPPLY_PROP_STATUS)
		return -EINVAL;
	if (!online) {
		val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
		return 0;
	}
	switch (FIELD_GET(GENMASK(4, 3), state)) {
	case 0:
		val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		break;
	case 3:
		val->intval = POWER_SUPPLY_STATUS_FULL;
		break;
	default:
		val->intval = POWER_SUPPLY_STATUS_CHARGING;
	}
	return 0;
}

static const struct power_supply_desc topaz_usb_desc = {
	.name = "topaz-usb",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = topaz_usb_props,
	.num_properties = ARRAY_SIZE(topaz_usb_props),
	.get_property = topaz_usb_property,
};

static int topaz_bq_probe(struct i2c_client *client)
{
	struct power_supply_config cfg = {
		.drv_data = client, .fwnode = dev_fwnode(&client->dev),
		.no_wakeup_source = true,
	};
	struct power_supply *psy;
	int id, part;

	if (client->addr != 0x6a)
		return dev_err_probe(&client->dev, -ENODEV, "unsupported I2C address\n");
	if (!i2c_check_functionality(client->adapter, I2C_FUNC_SMBUS_READ_BYTE_DATA))
		return dev_err_probe(&client->dev, -ENODEV, "SMBus byte reads are unavailable\n");
	id = i2c_smbus_read_byte_data(client, 0x14);
	if (id < 0)
		return dev_err_probe(&client->dev, id, "failed to read chip identity\n");
	part = FIELD_GET(GENMASK(5, 3), id);
	if ((id & BIT(7)) || (part != 3 && part != 7 &&
			      !(part == 0 && ((id & 3) == 1 || (id & 3) == 2))))
		return dev_err_probe(&client->dev, -ENODEV, "unsupported chip identity\n");
	psy = devm_power_supply_register(&client->dev, &topaz_usb_desc, &cfg);
	if (IS_ERR(psy))
		return dev_err_probe(&client->dev, PTR_ERR(psy),
				     "failed to register USB power supply\n");
	return 0;
}

static const struct of_device_id topaz_bq_match[] = {
	{ .compatible = "xiaomi,topaz-bq2589x-monitor" },
	{ }
};
MODULE_DEVICE_TABLE(of, topaz_bq_match);

static struct i2c_driver topaz_bq_driver = {
	.probe = topaz_bq_probe,
	.driver = {
		.name = "topaz-bq2589x-monitor",
		.of_match_table = topaz_bq_match,
	},
};
module_i2c_driver(topaz_bq_driver);
MODULE_DESCRIPTION("Read-only Topaz USB charge monitor");
MODULE_LICENSE("GPL");
