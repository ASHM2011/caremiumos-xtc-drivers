// SPDX-License-Identifier: GPL-2.0
/*
 * XTC / Qualcomm BCM430132 Bluetooth power driver (clean-room)
 *
 * Clean implementation of the vendor "qca,bcm430132" power sequencer:
 *  - optional regulators vddio, vddxtal, vddcore, vddpa, vddldo, chippwd
 *  - optional clock
 *  - reset GPIO: assert low 50 ms, deassert high 50 ms for power-on;
 *    drive low and wait 100 ms for power-off (matches the vendor sequence)
 *  - misc char device /dev/btpower with the legacy ioctl numbers:
 *      0xbfad (BT_CMD_PWR_CTRL)   arg: 0/1 power state
 *      0xbfae (BT_CMD_CHIP_VERS)  arg: SoC version store
 *      0xbfac (BT_CMD_SLIM_INIT)  unsupported without vendor BT-SLIM
 *  - rfkill switch (when CONFIG_RFKILL is enabled)
 *
 * DT compatible:
 *   "qca,bcm430132"   - legacy XTC ND01 node (uses qca,bt-reset-gpio)
 *
 * Preferred clean properties:
 *   reset-gpios = <&gpioctrl N GPIO_ACTIVE_HIGH>;
 *   vddio-supply, vddxtal-supply, vddcore-supply, vddpa-supply,
 *   vddldo-supply, chippwd-supply;
 *   clocks / clock-names (optional).
 * Legacy fallback property: qca,bt-reset-gpio = <&gpioctrl N 0>.
 */

#include <linux/clk.h>
#include "xtc_compat.h"
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/rfkill.h>
#include <linux/slab.h>

#define XTC_BT_CMD_SLIM_INIT	0xbfac
#define XTC_BT_CMD_PWR_CTRL	0xbfad
#define XTC_BT_CMD_CHIP_VERS	0xbfae

struct xtc_bt_power {
	struct device *dev;
	struct gpio_desc *reset;
	struct clk *clk;
	struct regulator *vddio;
	struct regulator *vddxtal;
	struct regulator *vddcore;
	struct regulator *vddpa;
	struct regulator *vddldo;
	struct regulator *chippwd;
	int pwr_state;
	int soc_id;
	struct rfkill *rfkill;
};

static DEFINE_MUTEX(xtc_bt_lock);
static struct xtc_bt_power *xtc_bt;

static struct regulator *xtc_bt_get_reg(struct device *dev, const char *name)
{
	struct regulator *r;

	r = devm_regulator_get_optional(dev, name);
	if (IS_ERR(r)) {
		if (PTR_ERR(r) == -ENODEV)
			return NULL;
		return r;
	}
	return r;
}

static int xtc_bt_enable_reg(struct device *dev, const char *name,
			     struct regulator *r)
{
	int ret;

	if (!r)
		return 0;
	ret = regulator_enable(r);
	if (ret)
		dev_err(dev, "%s enable failed: %d\n", name, ret);
	return ret;
}

static void xtc_bt_disable_reg(struct regulator *r)
{
	if (r)
		regulator_disable(r);
}

static int xtc_bt_power_on(struct xtc_bt_power *b)
{
	struct device *dev = b->dev;
	int ret;

	if (b->pwr_state == 1)
		return 0;

	ret = xtc_bt_enable_reg(dev, "vddio", b->vddio);
	if (ret)
		goto err_vddio;
	ret = xtc_bt_enable_reg(dev, "vddxtal", b->vddxtal);
	if (ret)
		goto err_xtal;
	ret = xtc_bt_enable_reg(dev, "vddcore", b->vddcore);
	if (ret)
		goto err_core;
	ret = xtc_bt_enable_reg(dev, "vddpa", b->vddpa);
	if (ret)
		goto err_pa;
	ret = xtc_bt_enable_reg(dev, "vddldo", b->vddldo);
	if (ret)
		goto err_ldo;
	ret = xtc_bt_enable_reg(dev, "chippwd", b->chippwd);
	if (ret)
		goto err_pwd;

	if (b->clk) {
		ret = clk_prepare_enable(b->clk);
		if (ret) {
			dev_err(dev, "clk enable failed: %d\n", ret);
			goto err_pwd;
		}
	}

	if (b->reset) {
		gpiod_direction_output_raw(b->reset, 0);
		msleep(50);
		gpiod_direction_output_raw(b->reset, 1);
		msleep(50);
	}

	b->pwr_state = 1;
	dev_info(dev, "BT_CMD_PWR_CTRL pwr_cntrl:1\n");
	return 0;

err_pwd:
	xtc_bt_disable_reg(b->chippwd);
err_ldo:
	xtc_bt_disable_reg(b->vddldo);
err_pa:
	xtc_bt_disable_reg(b->vddpa);
err_core:
	xtc_bt_disable_reg(b->vddcore);
err_xtal:
	xtc_bt_disable_reg(b->vddxtal);
err_vddio:
	xtc_bt_disable_reg(b->vddio);
	return ret;
}

static int xtc_bt_power_off(struct xtc_bt_power *b)
{
	struct device *dev = b->dev;

	if (b->pwr_state == 0)
		return 0;

	if (b->reset) {
		gpiod_direction_output_raw(b->reset, 0);
		msleep(100);
	}
	if (b->clk)
		clk_disable_unprepare(b->clk);

	xtc_bt_disable_reg(b->chippwd);
	xtc_bt_disable_reg(b->vddldo);
	xtc_bt_disable_reg(b->vddpa);
	xtc_bt_disable_reg(b->vddcore);
	xtc_bt_disable_reg(b->vddxtal);
	xtc_bt_disable_reg(b->vddio);

	b->pwr_state = 0;
	dev_info(dev, "BT_CMD_PWR_CTRL pwr_cntrl:0\n");
	return 0;
}

static int xtc_bt_set_power(struct xtc_bt_power *b, int state)
{
	int ret;

	mutex_lock(&xtc_bt_lock);
	if (state)
		ret = xtc_bt_power_on(b);
	else
		ret = xtc_bt_power_off(b);
	mutex_unlock(&xtc_bt_lock);
	return ret;
}

#if IS_ENABLED(CONFIG_RFKILL)
static int xtc_bt_rfkill_set_block(void *data, bool blocked)
{
	struct xtc_bt_power *b = data;

	return xtc_bt_set_power(b, blocked ? 0 : 1);
}

static const struct rfkill_ops xtc_bt_rfkill_ops = {
	.set_block = xtc_bt_rfkill_set_block,
};
#endif

static int xtc_bt_open(struct inode *inode, struct file *file)
{
	file->private_data = xtc_bt;
	return 0;
}

static long xtc_bt_ioctl(struct file *file, unsigned int cmd,
			 unsigned long arg)
{
	struct xtc_bt_power *b = file->private_data;

	if (!b)
		return -ENODEV;

	switch (cmd) {
	case XTC_BT_CMD_PWR_CTRL:
		dev_info(b->dev, "BT_CMD_PWR_CTRL pwr_cntrl:%lu\n", arg);
		if (b->pwr_state == (int)arg)
			return 0;
		return xtc_bt_set_power(b, (int)arg);
	case XTC_BT_CMD_CHIP_VERS:
		b->soc_id = (int)arg;
		dev_info(b->dev, "BT_CMD_CHIP_VERS soc_version:%lx\n", arg);
		return 0;
	case XTC_BT_CMD_SLIM_INIT:
		dev_info(b->dev, "BT_CMD_SLIM_INIT not supported\n");
		return -EINVAL;
	default:
		return -EINVAL;
	}
}

static const struct file_operations xtc_bt_fops = {
	.owner = THIS_MODULE,
	.open = xtc_bt_open,
	.unlocked_ioctl = xtc_bt_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = xtc_bt_ioctl,
#endif
	.llseek = no_llseek,
};

static struct miscdevice xtc_bt_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "btpower",
	.fops = &xtc_bt_fops,
};

static int xtc_bt_power_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct xtc_bt_power *b;

	b = devm_kzalloc(dev, sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;
	b->dev = dev;

	b->reset = devm_gpiod_get_optional(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(b->reset))
		return PTR_ERR(b->reset);
	if (!b->reset && np) {
		b->reset = devm_gpiod_get_from_of_node(dev, np,
						       "qca,bt-reset-gpio", 0,
						       GPIOD_ASIS,
						       "bt_sys_rst_n");
		if (IS_ERR(b->reset)) {
			if (PTR_ERR(b->reset) == -ENOENT)
				b->reset = NULL;
			else
				return PTR_ERR(b->reset);
		}
	}

	b->clk = devm_clk_get_optional(dev, NULL);
	if (IS_ERR(b->clk))
		return PTR_ERR(b->clk);

	b->vddio = xtc_bt_get_reg(dev, "vddio");
	if (IS_ERR(b->vddio))
		return PTR_ERR(b->vddio);
	b->vddxtal = xtc_bt_get_reg(dev, "vddxtal");
	if (IS_ERR(b->vddxtal))
		return PTR_ERR(b->vddxtal);
	b->vddcore = xtc_bt_get_reg(dev, "vddcore");
	if (IS_ERR(b->vddcore))
		return PTR_ERR(b->vddcore);
	b->vddpa = xtc_bt_get_reg(dev, "vddpa");
	if (IS_ERR(b->vddpa))
		return PTR_ERR(b->vddpa);
	b->vddldo = xtc_bt_get_reg(dev, "vddldo");
	if (IS_ERR(b->vddldo))
		return PTR_ERR(b->vddldo);
	b->chippwd = xtc_bt_get_reg(dev, "chippwd");
	if (IS_ERR(b->chippwd))
		return PTR_ERR(b->chippwd);

	b->pwr_state = 0;
	if (b->reset)
		gpiod_direction_output_raw(b->reset, 0);

#if IS_ENABLED(CONFIG_RFKILL)
	{
		int ret;

		b->rfkill = rfkill_alloc("xtc-bluetooth", dev,
					 RFKILL_TYPE_BLUETOOTH,
					 &xtc_bt_rfkill_ops, b);
		if (!b->rfkill) {
			dev_err(dev, "failed to allocate rfkill\n");
			return -ENOMEM;
		}
		rfkill_init_sw_state(b->rfkill, true);
		ret = rfkill_register(b->rfkill);
		if (ret) {
			dev_err(dev, "failed to register rfkill: %d\n", ret);
			rfkill_destroy(b->rfkill);
			b->rfkill = NULL;
			return ret;
		}
	}
#endif

	platform_set_drvdata(pdev, b);
	xtc_bt = b;
	dev_info(dev, "xtc bt power ready (reset=%s clk=%s)\n",
		 b->reset ? "yes" : "no", b->clk ? "yes" : "no");
	return 0;
}

static int xtc_bt_power_remove(struct platform_device *pdev)
{
	struct xtc_bt_power *b = platform_get_drvdata(pdev);

	xtc_bt_set_power(b, 0);
#if IS_ENABLED(CONFIG_RFKILL)
	if (b->rfkill) {
		rfkill_unregister(b->rfkill);
		rfkill_destroy(b->rfkill);
	}
#endif
	xtc_bt = NULL;
	return 0;
}

static const struct of_device_id xtc_bt_power_of_match[] = {
	{ .compatible = "qca,bcm430132" },
	{ .compatible = "xtc,bt-power" },
	{ }
};
MODULE_DEVICE_TABLE(of, xtc_bt_power_of_match);

static struct platform_driver xtc_bt_power_driver = {
	.probe = xtc_bt_power_probe,
	.remove = xtc_bt_power_remove,
	.driver = {
		.name = "bt_power",
		.of_match_table = xtc_bt_power_of_match,
	},
};

static int __init xtc_bt_power_init(void)
{
	int ret;

	ret = misc_register(&xtc_bt_misc);
	if (ret)
		return ret;
	ret = platform_driver_register(&xtc_bt_power_driver);
	if (ret)
		misc_deregister(&xtc_bt_misc);
	return ret;
}

static void __exit xtc_bt_power_exit(void)
{
	platform_driver_unregister(&xtc_bt_power_driver);
	misc_deregister(&xtc_bt_misc);
}

module_init(xtc_bt_power_init);
module_exit(xtc_bt_power_exit);

MODULE_DESCRIPTION("XTC BCM430132 Bluetooth power and rfkill driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:xtc-bt-power");
