// SPDX-License-Identifier: GPL-2.0-only
/*
 * Mainline glue for the XR829. Power and reset are handled by mmc-pwrseq from
 * the device tree, so the card is enumerated before this driver loads. All
 * that is left is the out-of-band "host-wake" interrupt of the SDIO function.
 */
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/of_irq.h>
#include <linux/spinlock.h>

#include "platform.h"
#include "sbus.h"

static irqreturn_t xradio_gpio_irq_handler(int irq, void *sbus_priv)
{
	struct sbus_priv *self = sbus_priv;
	unsigned long flags;

	spin_lock_irqsave(&self->lock, flags);
	if (self->irq_handler)
		self->irq_handler(self->irq_priv);
	spin_unlock_irqrestore(&self->lock, flags);
	return IRQ_HANDLED;
}

int xradio_request_gpio_irq(struct device *dev, void *sbus_priv)
{
	struct sbus_priv *self = sbus_priv;
	int irq, ret;

	irq = of_irq_get_byname(dev->of_node, "host-wake");
	if (irq <= 0) {
		dev_err(dev, "no host-wake interrupt in the device tree\n");
		return irq ?: -ENODEV;
	}

	/* the chip signals a new event with an edge */
	ret = request_irq(irq, xradio_gpio_irq_handler, IRQF_TRIGGER_RISING,
			  "xradio", sbus_priv);
	if (!ret)
		self->irq = irq;
	return ret;
}

void xradio_free_gpio_irq(struct device *dev, void *sbus_priv)
{
	struct sbus_priv *self = sbus_priv;

	if (self->irq > 0)
		free_irq(self->irq, sbus_priv);
	self->irq = 0;
}
