// SPDX-License-Identifier: GPL-2.0-only
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

/* The standard IRQ counter is sufficient for wiring diagnostics. */
static irqreturn_t topaz_fingerprint_interrupt(int irq, void *data)
{
	return IRQ_HANDLED;
}

static int topaz_fingerprint_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	int irq;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	/* Sensor power, reset and the trusted application remain unconfigured. */
	return devm_request_irq(dev, irq, topaz_fingerprint_interrupt, 0,
				"topaz-fingerprint", dev);
}

static const struct of_device_id topaz_fingerprint_irq_match[] = {
	{ .compatible = "xiaomi,topaz-fingerprint-irq" },
	{ }
};
MODULE_DEVICE_TABLE(of, topaz_fingerprint_irq_match);

static struct platform_driver topaz_fingerprint_irq_driver = {
	.probe = topaz_fingerprint_probe,
	.driver = {
		.name = "topaz-fingerprint-irq",
		.of_match_table = topaz_fingerprint_irq_match,
	},
};
module_platform_driver(topaz_fingerprint_irq_driver);

MODULE_DESCRIPTION("Topaz fingerprint interrupt diagnostics");
MODULE_LICENSE("GPL");
