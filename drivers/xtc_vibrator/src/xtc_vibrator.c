// SPDX-License-Identifier: GPL-2.0
/*
 * XTC vibrator driver (clean-room implementation)
 *
 * The vibrator is a simple GPIO-controlled motor.  The original vendor
 * driver exposes it as an input force-feedback device named "xtc_vibrator"
 * with one FF_CONSTANT effect, a debugfs "enable" knob and a sysfs "play"
 * knob; playback duration is the effect replay length in milliseconds and
 * the GPIO is turned off by an hrtimer when the duration expires.
 *
 * This implementation keeps only that documented/observed ABI and makes all
 * hardware details (GPIO, polarity) device-tree properties so the same
 * driver works on other watches and on QEMU.
 *
 * Compatible strings:
 *   "xtc,vibrator"     - clean binding
 *   "xtc_vibrator"     - legacy XTC ND01 compatible string
 *
 * Device tree properties:
 *   vibrator-gpios = <&gpioctrl N GPIO_ACTIVE_HIGH>;  (preferred)
 *   gpios          = <&gpioctrl N GPIO_ACTIVE_HIGH>;  (generic fallback)
 *   pin            = <&gpioctrl N 0>;                 (legacy XTC property)
 *   active_low;                                        (legacy XTC property)
 *   xtc,shutdown-position-mode;                       (optional, force off)
 *
 * Module parameter:
 *   shutdown_position (bool): when true the motor is kept off and all
 *   enable requests are ignored (matches the original global flag).
 */

#include <linux/debugfs.h>
#include "xtc_compat.h"
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/hrtimer.h>
#include <linux/input.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/uaccess.h>

#define XTC_VIB_NAME		"xtc_vibrator"

static bool shutdown_position;
module_param(shutdown_position, bool, 0644);
MODULE_PARM_DESC(shutdown_position,
		 "Keep vibrator off (shutdown-position mode)");

struct xtc_vib {
	struct device *dev;
	struct gpio_desc *gpio;
	struct input_dev *input;
	struct hrtimer timer;
	struct ff_effect effect;
	spinlock_t lock;
	bool active_low;
	bool dt_shutdown;
	bool effect_valid;
	int last_ms;
	struct dentry *debugfs_dir;
};

static void xtc_vib_set_raw(struct xtc_vib *vib, bool on)
{
	int raw = vib->active_low ? !on : on;

	gpiod_set_raw_value(vib->gpio, raw);
}

static enum hrtimer_restart xtc_vib_timer_fn(struct hrtimer *timer)
{
	struct xtc_vib *vib = container_of(timer, struct xtc_vib, timer);
	unsigned long flags;

	spin_lock_irqsave(&vib->lock, flags);
	xtc_vib_set_raw(vib, false);
	spin_unlock_irqrestore(&vib->lock, flags);

	return HRTIMER_NORESTART;
}

static void xtc_vib_stop_locked(struct xtc_vib *vib)
{
	hrtimer_try_to_cancel(&vib->timer);
	xtc_vib_set_raw(vib, false);
}

static int xtc_vib_play(struct xtc_vib *vib, int ms)
{
	unsigned long flags;

	if (shutdown_position || vib->dt_shutdown) {
		dev_info(vib->dev,
			 "%s: xtc disable vibrator in shutdown position mode\n",
			 __func__);
		return 0;
	}

	if (ms < 0)
		ms = 0;

	spin_lock_irqsave(&vib->lock, flags);
	vib->last_ms = ms;
	if (!ms) {
		xtc_vib_stop_locked(vib);
	} else {
		xtc_vib_set_raw(vib, true);
		hrtimer_start(&vib->timer, ms_to_ktime(ms),
			      HRTIMER_MODE_REL);
	}
	spin_unlock_irqrestore(&vib->lock, flags);

	return 0;
}

/* ---- force feedback callbacks ---- */

static int xtc_vib_ff_upload(struct input_dev *input,
			     struct ff_effect *effect,
			     struct ff_effect *old)
{
	struct xtc_vib *vib = input_get_drvdata(input);

	vib->effect = *effect;
	vib->effect_valid = true;
	return 0;
}

static int xtc_vib_ff_erase(struct input_dev *input, int effect_id)
{
	struct xtc_vib *vib = input_get_drvdata(input);

	vib->effect_valid = false;
	return 0;
}

static int xtc_vib_ff_playback(struct input_dev *input, int effect_id,
			       int value)
{
	struct xtc_vib *vib = input_get_drvdata(input);
	unsigned long flags;

	if (value && vib->effect_valid && vib->effect.replay.length) {
		if (shutdown_position || vib->dt_shutdown) {
			dev_info(vib->dev,
				 "%s: xtc disable vibrator in shutdown position mode\n",
				 __func__);
			return 0;
		}
		spin_lock_irqsave(&vib->lock, flags);
		xtc_vib_set_raw(vib, true);
		hrtimer_start(&vib->timer,
			      ms_to_ktime(vib->effect.replay.length),
			      HRTIMER_MODE_REL);
		spin_unlock_irqrestore(&vib->lock, flags);
		return 0;
	}

	if (shutdown_position || vib->dt_shutdown) {
		dev_info(vib->dev,
			 "%s: xtc disable vibrator in shutdown position mode\n",
			 __func__);
		return 0;
	}

	spin_lock_irqsave(&vib->lock, flags);
	xtc_vib_stop_locked(vib);
	spin_unlock_irqrestore(&vib->lock, flags);

	return 0;
}

/* ---- sysfs "play" and debugfs "enable" ---- */

static ssize_t play_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	struct xtc_vib *vib = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", vib->last_ms);
}

static ssize_t play_store(struct device *dev, struct device_attribute *attr,
			  const char *buf, size_t count)
{
	struct xtc_vib *vib = dev_get_drvdata(dev);
	int ms;
	int ret;

	ret = kstrtoint(buf, 10, &ms);
	if (ret)
		return ret;

	xtc_vib_play(vib, ms);
	return count;
}
static DEVICE_ATTR_RW(play);

/* ND01 vendor interface name: /sys/.../xtc_vib (show returns 0). */
static ssize_t xtc_vib_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	return 0;
}

static ssize_t xtc_vib_store(struct device *dev, struct device_attribute *attr,
			     const char *buf, size_t count)
{
	return play_store(dev, attr, buf, count);
}
static DEVICE_ATTR_RW(xtc_vib);

static ssize_t xtc_vib_debugfs_write(struct file *file,
				     const char __user *ubuf,
				     size_t count, loff_t *ppos)
{
	struct xtc_vib *vib = file->private_data;
	char buf[16];
	int ms;
	int ret;

	if (!vib)
		return -ENODEV;

	if (count >= sizeof(buf))
		count = sizeof(buf) - 1;
	if (copy_from_user(buf, ubuf, count))
		return -EFAULT;
	buf[count] = '\0';

	ret = kstrtoint(strim(buf), 10, &ms);
	if (ret)
		return ret;

	xtc_vib_play(vib, ms);
	return count;
}

static int xtc_vib_debugfs_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static const struct file_operations xtc_vib_debugfs_fops = {
	.owner = THIS_MODULE,
	.open = xtc_vib_debugfs_open,
	.write = xtc_vib_debugfs_write,
	.llseek = no_llseek,
};

/* ---- probe / remove ---- */

static struct gpio_desc *xtc_vib_get_gpio(struct device *dev)
{
	struct device_node *np = dev->of_node;
	struct gpio_desc *desc;

	desc = devm_gpiod_get_optional(dev, "vibrator", GPIOD_ASIS);
	if (IS_ERR(desc))
		return desc;
	if (desc)
		return desc;

	desc = devm_gpiod_get_from_of_node(dev, np, "gpios", 0,
					   GPIOD_ASIS, "xtc-vibrator");
	if (!IS_ERR(desc))
		return desc;
	if (PTR_ERR(desc) != -ENOENT)
		return desc;

	desc = devm_gpiod_get_from_of_node(dev, np, "pin", 0,
					   GPIOD_ASIS, "xtc-vibrator");
	return desc;
}

static int xtc_vibrator_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct xtc_vib *vib;
	struct ff_device *ff;
	int ret;

	if (!np)
		return -EINVAL;

	vib = devm_kzalloc(dev, sizeof(*vib), GFP_KERNEL);
	if (!vib)
		return -ENOMEM;

	vib->dev = dev;
	spin_lock_init(&vib->lock);
	platform_set_drvdata(pdev, vib);

	vib->gpio = xtc_vib_get_gpio(dev);
	if (IS_ERR(vib->gpio)) {
		ret = PTR_ERR(vib->gpio);
		if (ret != -ENOENT)
			dev_err(dev, "cannot get vibrator gpio: %d\n", ret);
		return ret;
	}
	if (!vib->gpio) {
		dev_err(dev, "no vibrator gpio specified\n");
		return -ENODEV;
	}

	vib->active_low = of_property_read_bool(np, "active_low") ||
			  gpiod_is_active_low(vib->gpio);

	vib->dt_shutdown = of_property_read_bool(np, "xtc,shutdown-position-mode");
	if (shutdown_position || vib->dt_shutdown) {
		ret = gpiod_direction_output_raw(vib->gpio, 0);
		dev_info(dev, "%s: xtc disable vibrator in shutdown position mode\n",
			 __func__);
	} else {
		ret = gpiod_direction_output_raw(vib->gpio,
						 vib->active_low ? 1 : 0);
	}
	if (ret) {
		dev_err(dev, "cannot set gpio direction: %d\n", ret);
		return ret;
	}

	hrtimer_init(&vib->timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	vib->timer.function = xtc_vib_timer_fn;

	vib->input = devm_input_allocate_device(dev);
	if (!vib->input) {
		dev_err(dev, "cannot allocate input device\n");
		return -ENOMEM;
	}
	vib->input->name = XTC_VIB_NAME;
	vib->input->phys = "xtc_vibrator/input0";
	vib->input->id.bustype = BUS_HOST;
	input_set_drvdata(vib->input, vib);

	input_set_capability(vib->input, EV_FF, FF_CONSTANT);
	ret = input_ff_create(vib->input, 1);
	if (ret) {
		dev_err(dev, "create FF input device failed, rc=%d\n", ret);
		return ret;
	}
	ff = vib->input->ff;
	ff->upload = xtc_vib_ff_upload;
	ff->playback = xtc_vib_ff_playback;
	ff->erase = xtc_vib_ff_erase;
	ff->private = vib;

	ret = input_register_device(vib->input);
	if (ret) {
		dev_err(dev, "register input device failed, rc=%d\n", ret);
		return ret;
	}

	vib->debugfs_dir = debugfs_create_dir(XTC_VIB_NAME, NULL);
	if (!IS_ERR_OR_NULL(vib->debugfs_dir)) {
		if (IS_ERR_OR_NULL(debugfs_create_file("enable", 0200,
						       vib->debugfs_dir, vib,
						       &xtc_vib_debugfs_fops)))
			dev_warn(dev, "create debugfs file failed\n");
	}

	ret = sysfs_create_file(&dev->kobj, &dev_attr_play.attr);
	if (ret)
		dev_info(dev, "%s error creating sysfs play attr\n", __func__);
	ret = sysfs_create_file(&dev->kobj, &dev_attr_xtc_vib.attr);
	if (ret)
		dev_info(dev, "%s error creating sysfs xtc_vib attr\n", __func__);

	return 0;
}

static int xtc_vibrator_remove(struct platform_device *pdev)
{
	struct xtc_vib *vib = platform_get_drvdata(pdev);
	unsigned long flags;

	sysfs_remove_file(&pdev->dev.kobj, &dev_attr_xtc_vib.attr);
	sysfs_remove_file(&pdev->dev.kobj, &dev_attr_play.attr);
	debugfs_remove_recursive(vib->debugfs_dir);

	spin_lock_irqsave(&vib->lock, flags);
	hrtimer_try_to_cancel(&vib->timer);
	xtc_vib_set_raw(vib, false);
	spin_unlock_irqrestore(&vib->lock, flags);

	return 0;
}

static const struct of_device_id xtc_vibrator_of_match[] = {
	{ .compatible = "xtc,vibrator" },
	{ .compatible = "xtc_vibrator" },
	{ }
};
MODULE_DEVICE_TABLE(of, xtc_vibrator_of_match);

static struct platform_driver xtc_vibrator_driver = {
	.probe = xtc_vibrator_probe,
	.remove = xtc_vibrator_remove,
	.driver = {
		.name = "xtc_vibrator",
		.of_match_table = xtc_vibrator_of_match,
	},
};
module_platform_driver(xtc_vibrator_driver);

MODULE_DESCRIPTION("XTC GPIO vibrator driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:xtc-vibrator");
