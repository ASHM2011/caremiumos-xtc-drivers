// SPDX-License-Identifier: GPL-2.0
/*
 * Broadcom BCM430132 Bluetooth LPM (BlueSleep) clean-room driver
 *
 * Derived from the vendor "brcm,bt_lpm_ctrl" implementation:
 *  - bt_wake output GPIO (asserted while host wants to wake the BT chip)
 *  - host_wake input GPIO + IRQ (BT chip wakes the host)
 *  - 500 ms wake timer; when host_wake is still asserted the timer re-arms
 *  - legacy proc ABI under /proc/bluetooth/sleep:
 *        lpm, proto : read "lpm driver is on/off", write '1' enable / '0' disable
 *        btwake, btwrite : write '1' assert BT_WAKE + arm 500ms timer
 *        hostwake   : read raw host_wake GPIO value
 *        asleep     : read 0/1 (1 when host_wake is not asserted)
 *  - optional trigger-gpios (legacy hard-coded GPIO41 was board specific)
 *
 * DT compatible strings:
 *   "brcm,bt_lpm_ctrl" (legacy XTC ND01 node)
 *   "xtc,bt-lpm"       (clean binding)
 * Legacy properties: bt_host_wake_gpio, bt_wake_gpio
 * Clean properties : host-wake-gpios, bt-wake-gpios (plus optional
 *                    trigger-gpios)
 *
 * The vendor driver's MSM hsuart clock helpers are intentionally not called;
 * this keeps the driver portable across SoCs and QEMU.
 */

#include <linux/fs.h>
#include "xtc_compat.h"
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeup.h>
#include <linux/proc_fs.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/timer.h>
#include <linux/uaccess.h>

#define XTC_BT_WAKE_TIMEOUT_MS	500

struct xtc_bt_lpm {
	struct device *dev;
	struct gpio_desc *host_wake;
	struct gpio_desc *bt_wake;
	struct gpio_desc *trigger;
	int irq;
	bool lpm_enabled;
	int wake_pending;
	spinlock_t lock;
	struct timer_list wake_timer;
	struct proc_dir_entry *bluetooth_dir;
	struct proc_dir_entry *sleep_dir;
};

static struct xtc_bt_lpm *xtc_lpm;
static DEFINE_MUTEX(xtc_lpm_lock);

static struct gpio_desc *xtc_lpm_get_gpio(struct device *dev,
					  const char *clean_name,
					  const char *legacy_prop,
					  enum gpiod_flags flags)
{
	struct device_node *np = dev->of_node;
	struct gpio_desc *desc;

	desc = devm_gpiod_get_optional(dev, clean_name, flags);
	if (IS_ERR(desc))
		return desc;
	if (desc)
		return desc;

	if (np && legacy_prop) {
		desc = devm_gpiod_get_from_of_node(dev, np, legacy_prop, 0,
						   flags, clean_name);
		if (IS_ERR(desc)) {
			if (PTR_ERR(desc) == -ENOENT)
				return NULL;
			return desc;
		}
	}
	return desc;
}

static void xtc_lpm_timer_work(struct xtc_bt_lpm *lpm)
{
	unsigned long flags;
	int level;

	spin_lock_irqsave(&lpm->lock, flags);
	level = gpiod_get_raw_value(lpm->host_wake) ? 1 : 0;
	if (level == 1) {
		mod_timer(&lpm->wake_timer,
			  jiffies + msecs_to_jiffies(XTC_BT_WAKE_TIMEOUT_MS));
		spin_unlock_irqrestore(&lpm->lock, flags);
		return;
	}

	gpiod_set_raw_value(lpm->bt_wake, 0);
	if (lpm->wake_pending) {
		lpm->wake_pending = 0;
		pm_relax(lpm->dev);
	}
	spin_unlock_irqrestore(&lpm->lock, flags);

	if (!lpm->lpm_enabled)
		gpiod_set_raw_value(lpm->bt_wake, 1);
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 15, 0)
static void xtc_lpm_timer_fn(struct timer_list *t)
{
	xtc_lpm_timer_work(container_of(t, struct xtc_bt_lpm, wake_timer));
}
#else
static void xtc_lpm_timer_fn_old(unsigned long data)
{
	xtc_lpm_timer_work((struct xtc_bt_lpm *)data);
}
#endif

static irqreturn_t xtc_lpm_hostwake_isr(int irq, void *data)
{
	struct xtc_bt_lpm *lpm = data;
	unsigned long flags;
	int level;

	spin_lock_irqsave(&lpm->lock, flags);
	level = gpiod_get_raw_value(lpm->host_wake) ? 1 : 0;
	if (level) {
		if (!lpm->wake_pending) {
			lpm->wake_pending = 1;
			pm_stay_awake(lpm->dev);
		}
		mod_timer(&lpm->wake_timer,
			  jiffies + msecs_to_jiffies(XTC_BT_WAKE_TIMEOUT_MS));
	}
	spin_unlock_irqrestore(&lpm->lock, flags);
	return IRQ_HANDLED;
}

static ssize_t xtc_lpm_read(struct file *file, char __user *ubuf,
			    size_t count, loff_t *ppos)
{
	struct xtc_bt_lpm *lpm = PDE_DATA(file_inode(file));
	const char *s;

	if (!lpm)
		return -ENODEV;
	s = lpm->lpm_enabled ? "lpm driver is on\n" :
			       "lpm driver is off\n";
	return simple_read_from_buffer(ubuf, count, ppos, s, strlen(s));
}

static ssize_t xtc_lpm_write(struct file *file, const char __user *ubuf,
			     size_t count, loff_t *ppos)
{
	struct xtc_bt_lpm *lpm = PDE_DATA(file_inode(file));
	char c;
	unsigned long flags;

	if (!lpm)
		return -ENODEV;
	if (!count)
		return -EINVAL;
	if (get_user(c, ubuf))
		return -EFAULT;

	if (c == '0') {
		spin_lock_irqsave(&lpm->lock, flags);
		del_timer(&lpm->wake_timer);
		gpiod_set_raw_value(lpm->bt_wake, 1);
		if (lpm->irq >= 0)
			disable_irq(lpm->irq);
		lpm->lpm_enabled = false;
		if (lpm->wake_pending) {
			lpm->wake_pending = 0;
			pm_relax(lpm->dev);
		}
		spin_unlock_irqrestore(&lpm->lock, flags);
		dev_info(lpm->dev, "bt lpm is disabled\n");
	} else if (c == '1' && !lpm->lpm_enabled) {
		spin_lock_irqsave(&lpm->lock, flags);
		if (lpm->irq >= 0)
			enable_irq(lpm->irq);
		lpm->lpm_enabled = true;
		spin_unlock_irqrestore(&lpm->lock, flags);
		dev_info(lpm->dev, "bt lpm is enabled\n");
	}
	return count;
}

static ssize_t xtc_btwake_write(struct file *file, const char __user *ubuf,
				size_t count, loff_t *ppos)
{
	struct xtc_bt_lpm *lpm = PDE_DATA(file_inode(file));
	char c;
	unsigned long flags;

	if (!lpm)
		return -ENODEV;
	if (!count)
		return -EINVAL;
	if (get_user(c, ubuf))
		return -EFAULT;

	if (c != '1') {
		dev_dbg(lpm->dev, "lpm BT_WAKE deassert, but no action\n");
		return count;
	}
	if (!lpm->lpm_enabled)
		return count;

	spin_lock_irqsave(&lpm->lock, flags);
	gpiod_set_raw_value(lpm->bt_wake, 1);
	if (!lpm->wake_pending) {
		lpm->wake_pending = 1;
		pm_stay_awake(lpm->dev);
	}
	mod_timer(&lpm->wake_timer,
		  jiffies + msecs_to_jiffies(XTC_BT_WAKE_TIMEOUT_MS));
	spin_unlock_irqrestore(&lpm->lock, flags);
	return count;
}

static ssize_t xtc_hostwake_read(struct file *file, char __user *ubuf,
				 size_t count, loff_t *ppos)
{
	struct xtc_bt_lpm *lpm = PDE_DATA(file_inode(file));
	char buf[8];
	int n;

	if (!lpm)
		return -ENODEV;
	n = scnprintf(buf, sizeof(buf), "%d\n",
		      gpiod_get_raw_value(lpm->host_wake) ? 1 : 0);
	return simple_read_from_buffer(ubuf, count, ppos, buf, n);
}

static ssize_t xtc_asleep_read(struct file *file, char __user *ubuf,
			       size_t count, loff_t *ppos)
{
	struct xtc_bt_lpm *lpm = PDE_DATA(file_inode(file));
	char buf[8];
	int asleep, n;

	if (!lpm)
		return -ENODEV;
	asleep = gpiod_get_raw_value(lpm->host_wake) ? 0 : 1;
	n = scnprintf(buf, sizeof(buf), "%d\n", asleep);
	return simple_read_from_buffer(ubuf, count, ppos, buf, n);
}

static ssize_t xtc_trigger_write(struct file *file, const char __user *ubuf,
				 size_t count, loff_t *ppos)
{
	struct xtc_bt_lpm *lpm = PDE_DATA(file_inode(file));
	char c;
	unsigned long flags;

	if (!lpm || !lpm->trigger)
		return -ENODEV;
	if (!count)
		return -EINVAL;
	if (get_user(c, ubuf))
		return -EFAULT;
	if (c != '0' && c != '1')
		return count;

	spin_lock_irqsave(&lpm->lock, flags);
	gpiod_set_raw_value(lpm->trigger, c == '1');
	spin_unlock_irqrestore(&lpm->lock, flags);
	return count;
}

static const struct file_operations xtc_lpm_fops = {
	.owner = THIS_MODULE,
	.read = xtc_lpm_read,
	.write = xtc_lpm_write,
	.llseek = no_llseek,
};

static const struct file_operations xtc_btwake_fops = {
	.owner = THIS_MODULE,
	.write = xtc_btwake_write,
	.llseek = no_llseek,
};

static const struct file_operations xtc_hostwake_fops = {
	.owner = THIS_MODULE,
	.read = xtc_hostwake_read,
	.llseek = no_llseek,
};

static const struct file_operations xtc_asleep_fops = {
	.owner = THIS_MODULE,
	.read = xtc_asleep_read,
	.llseek = no_llseek,
};

static const struct file_operations xtc_trigger_fops = {
	.owner = THIS_MODULE,
	.write = xtc_trigger_write,
	.llseek = no_llseek,
};

static int xtc_lpm_create_proc(struct xtc_bt_lpm *lpm)
{
	struct proc_dir_entry *entry;

	lpm->bluetooth_dir = proc_mkdir("bluetooth", NULL);
	if (!lpm->bluetooth_dir)
		return -ENOMEM;
	lpm->sleep_dir = proc_mkdir("sleep", lpm->bluetooth_dir);
	if (!lpm->sleep_dir)
		goto err_dir;

	entry = proc_create_data("lpm", 0660, lpm->sleep_dir,
				 &xtc_lpm_fops, lpm);
	if (!entry)
		goto err_files;
	entry = proc_create_data("proto", 0660, lpm->sleep_dir,
				 &xtc_lpm_fops, lpm);
	if (!entry)
		goto err_files;
	entry = proc_create_data("btwake", 0660, lpm->sleep_dir,
				 &xtc_btwake_fops, lpm);
	if (!entry)
		goto err_files;
	entry = proc_create_data("btwrite", 0220, lpm->sleep_dir,
				 &xtc_btwake_fops, lpm);
	if (!entry)
		goto err_files;
	entry = proc_create_data("hostwake", 0440, lpm->sleep_dir,
				 &xtc_hostwake_fops, lpm);
	if (!entry)
		goto err_files;
	entry = proc_create_data("asleep", 0440, lpm->sleep_dir,
				 &xtc_asleep_fops, lpm);
	if (!entry)
		goto err_files;
	if (lpm->trigger) {
		entry = proc_create_data("triggerio", 0660, lpm->sleep_dir,
					 &xtc_trigger_fops, lpm);
		if (!entry)
			goto err_files;
	}
	return 0;

err_files:
	remove_proc_entry("lpm", lpm->sleep_dir);
	remove_proc_entry("proto", lpm->sleep_dir);
	remove_proc_entry("btwake", lpm->sleep_dir);
	remove_proc_entry("btwrite", lpm->sleep_dir);
	remove_proc_entry("hostwake", lpm->sleep_dir);
	remove_proc_entry("asleep", lpm->sleep_dir);
	remove_proc_entry("triggerio", lpm->sleep_dir);
	remove_proc_entry("sleep", lpm->bluetooth_dir);
err_dir:
	remove_proc_entry("bluetooth", NULL);
	return -ENOMEM;
}

static void xtc_lpm_remove_proc(struct xtc_bt_lpm *lpm)
{
	remove_proc_entry("lpm", lpm->sleep_dir);
	remove_proc_entry("proto", lpm->sleep_dir);
	remove_proc_entry("btwake", lpm->sleep_dir);
	remove_proc_entry("btwrite", lpm->sleep_dir);
	remove_proc_entry("hostwake", lpm->sleep_dir);
	remove_proc_entry("asleep", lpm->sleep_dir);
	remove_proc_entry("triggerio", lpm->sleep_dir);
	remove_proc_entry("sleep", lpm->bluetooth_dir);
	remove_proc_entry("bluetooth", NULL);
}

static int xtc_bt_lpm_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct xtc_bt_lpm *lpm;
	int ret;

	lpm = devm_kzalloc(dev, sizeof(*lpm), GFP_KERNEL);
	if (!lpm)
		return -ENOMEM;
	lpm->dev = dev;
	spin_lock_init(&lpm->lock);

	lpm->host_wake = xtc_lpm_get_gpio(dev, "host-wake",
					  "bt_host_wake_gpio", GPIOD_IN);
	if (IS_ERR(lpm->host_wake))
		return PTR_ERR(lpm->host_wake);
	lpm->bt_wake = xtc_lpm_get_gpio(dev, "bt-wake",
					"bt_wake_gpio", GPIOD_OUT_HIGH);
	if (IS_ERR(lpm->bt_wake))
		return PTR_ERR(lpm->bt_wake);
	if (!lpm->host_wake || !lpm->bt_wake) {
		dev_err(dev, "missing bt_host_wake_gpio or bt_wake_gpio\n");
		return -EINVAL;
	}
	lpm->trigger = xtc_lpm_get_gpio(dev, "trigger", NULL, GPIOD_OUT_LOW);
	if (IS_ERR(lpm->trigger))
		lpm->trigger = NULL;

	gpiod_direction_input(lpm->host_wake);
	gpiod_direction_output_raw(lpm->bt_wake, 1);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 15, 0)
	timer_setup(&lpm->wake_timer, xtc_lpm_timer_fn, 0);
#else
	init_timer(&lpm->wake_timer);
	lpm->wake_timer.function = xtc_lpm_timer_fn_old;
	lpm->wake_timer.data = (unsigned long)lpm;
#endif

	lpm->irq = gpiod_to_irq(lpm->host_wake);
	if (lpm->irq >= 0) {
		ret = devm_request_threaded_irq(dev, lpm->irq, NULL,
						xtc_lpm_hostwake_isr,
						IRQF_TRIGGER_RISING |
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT,
						"bluetooth hostwake", lpm);
		if (ret) {
			dev_warn(dev, "cannot request hostwake irq %d: %d\n",
				 lpm->irq, ret);
			lpm->irq = -1;
		} else {
			disable_irq(lpm->irq);
		}
	}

	ret = xtc_lpm_create_proc(lpm);
	if (ret) {
		dev_err(dev, "failed to create proc entries: %d\n", ret);
		return ret;
	}

	platform_set_drvdata(pdev, lpm);
	mutex_lock(&xtc_lpm_lock);
	xtc_lpm = lpm;
	mutex_unlock(&xtc_lpm_lock);
	dev_info(dev, "BlueSleep LPM ready (irq=%d)\n", lpm->irq);
	return 0;
}

static int xtc_bt_lpm_remove(struct platform_device *pdev)
{
	struct xtc_bt_lpm *lpm = platform_get_drvdata(pdev);
	unsigned long flags;

	xtc_lpm_remove_proc(lpm);
	spin_lock_irqsave(&lpm->lock, flags);
	del_timer_sync(&lpm->wake_timer);
	if (lpm->wake_pending) {
		lpm->wake_pending = 0;
		pm_relax(lpm->dev);
	}
	spin_unlock_irqrestore(&lpm->lock, flags);
	mutex_lock(&xtc_lpm_lock);
	if (xtc_lpm == lpm)
		xtc_lpm = NULL;
	mutex_unlock(&xtc_lpm_lock);
	return 0;
}

static const struct of_device_id xtc_bt_lpm_of_match[] = {
	{ .compatible = "brcm,bt_lpm_ctrl" },
	{ .compatible = "xtc,bt-lpm" },
	{ }
};
MODULE_DEVICE_TABLE(of, xtc_bt_lpm_of_match);

static struct platform_driver xtc_bt_lpm_driver = {
	.probe = xtc_bt_lpm_probe,
	.remove = xtc_bt_lpm_remove,
	.driver = {
		.name = "brcm_lpm",
		.of_match_table = xtc_bt_lpm_of_match,
	},
};
module_platform_driver(xtc_bt_lpm_driver);

MODULE_DESCRIPTION("Broadcom BCM430132 Bluetooth LPM (BlueSleep) driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:xtc-bt-lpm");
