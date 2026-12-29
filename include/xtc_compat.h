/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Small Linux 4.9/5.4 compatibility helpers shared by the clean XTC drivers.
 */
#ifndef XTC_COMPAT_H
#define XTC_COMPAT_H

#include <linux/version.h>
#include <linux/err.h>
#include <linux/gpio.h>
#include <linux/gpio/consumer.h>
#include <linux/clk.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/timer.h>
#include <linux/string.h>
#include <linux/regulator/consumer.h>
#include <linux/skbuff.h>
#include <linux/property.h>

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 16, 0)
/*
 * Linux 4.9 has no devm_gpiod_get_from_of_node(); build the descriptor from
 * the legacy of_get_named_gpio_flags() interface.
 */
static inline struct gpio_desc *
xtc_devm_gpiod_get_from_of_node(struct device *dev, struct device_node *node,
				const char *propname, int index,
				enum gpiod_flags dflags, const char *label)
{
	enum of_gpio_flags of_flags = 0;
	unsigned long flags = 0;
	int gpio, ret;

	gpio = of_get_named_gpio_flags(node, propname, index, &of_flags);
	if (gpio < 0)
		return ERR_PTR(gpio);
	if (of_flags & OF_GPIO_ACTIVE_LOW)
		flags |= GPIOF_ACTIVE_LOW;
	if (dflags == GPIOD_OUT_LOW)
		flags |= GPIOF_OUT_INIT_LOW;
	else if (dflags == GPIOD_OUT_HIGH)
		flags |= GPIOF_OUT_INIT_HIGH;
	else if (dflags == GPIOD_IN)
		flags |= GPIOF_IN;

	if (flags & GPIOF_DIR_OUT)
		ret = devm_gpio_request_one(dev, gpio, flags, label);
	else if (dflags == GPIOD_IN)
		ret = devm_gpio_request_one(dev, gpio, GPIOF_IN, label);
	else
		ret = devm_gpio_request(dev, gpio, label);
	if (ret)
		return ERR_PTR(ret);
	return gpio_to_desc(gpio);
}
#define devm_gpiod_get_from_of_node xtc_devm_gpiod_get_from_of_node
#endif

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 20, 0)
static inline struct clk *xtc_devm_clk_get_optional(struct device *dev,
						    const char *id)
{
	struct clk *clk = devm_clk_get(dev, id);

	if (IS_ERR(clk) && PTR_ERR(clk) == -ENOENT)
		return NULL;
	return clk;
}
#define devm_clk_get_optional xtc_devm_clk_get_optional
#endif

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 0, 0)
static inline void *xtc_memset32(void *s, u32 c, size_t count)
{
	u32 *p = s;

	while (count--)
		*p++ = c;
	return s;
}
#define memset32 xtc_memset32

static inline void
xtc_regulator_bulk_set_supply_names(struct regulator_bulk_data *consumers,
				    const char *const *names, int n)
{
	int i;

	for (i = 0; i < n; i++)
		consumers[i].supply = names[i];
}
#define regulator_bulk_set_supply_names xtc_regulator_bulk_set_supply_names
#endif

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 13, 0)
static inline u8 *xtc_skb_put_u8(struct sk_buff *skb, u8 data)
{
	u8 *p = skb_put(skb, 1);

	*p = data;
	return p;
}
#define skb_put_u8 xtc_skb_put_u8
#endif

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 15, 0)
static inline int device_property_count_u32(struct device *dev,
					    const char *propname)
{
	if (dev->of_node)
		return of_property_count_u32_elems(dev->of_node, propname);
	return -ENOSYS;
}
#endif

struct device;
int xtc_sysfslink_register_name(struct device *dev, const char *name);
void xtc_sysfslink_unregister(struct device *dev, const char *name);

#endif /* XTC_COMPAT_H */
