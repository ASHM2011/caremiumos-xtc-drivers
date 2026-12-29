// SPDX-License-Identifier: GPL-2.0
/*
 * XTC hall sensor driver (clean-room implementation)
 *
 * The vendor driver listens for edges on one GPIO, debounces them in a
 * delayed work item, updates /proc/xtchall and emits two legacy input key
 * codes (press + release) plus a uevent attribute:
 *   raw level 0 -> key code 0xfc, uevent HALL_MSG=KEY_HIGH
 *   raw level 1 -> key code 0xfd, uevent HALL_MSG=KEY_LOW
 * (The names HIGH/LOW are the original ones and are kept verbatim for
 * userspace compatibility.)
 *
 * This implementation is device-tree based and portable: the GPIO, key
 * codes, debounce time and wakeup source are properties.  If the GPIO
 * controller cannot provide an IRQ (for example QEMU PL061 or a GPIO
 * expander), the driver falls back to polling so it still works.
 *
 * Device tree properties:
 *   hall-gpios = <&gpioctrl N GPIO_ACTIVE_HIGH>;  (preferred)
 *   gpios      = <&gpioctrl N GPIO_ACTIVE_HIGH>;  (fallback)
 *   debounce-ms = <20>;                          (optional, default 20)
 *   xtc,key-raw0-code = <0xfc>;                  (optional)
 *   xtc,key-raw1-code = <0xfd>;                  (optional)
 *   wakeup-source;                               (optional)
 */

#include <linux/delay.h>
#include "xtc_compat.h"
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeup.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#define XTC_HALL_DEV_NAME	"hall_sensor"
#define XTC_HALL_DEF_RAW0_CODE	0xfc
#define XTC_HALL_DEF_RAW1_CODE	0xfd
#define XTC_HALL_DEF_DEBOUNCE_MS 20
#define XTC_HALL_LEGACY_GPIO 127

struct xtc_hall {
	struct device *dev;
	struct input_dev *input;
	struct gpio_desc *gpio;
	int irq;
	int debounce_ms;
	int raw0_code;
	int raw1_code;
	int last_status;
	bool poll_mode;
	struct delayed_work work;
};

static struct xtc_hall *xtc_hall_global;
static struct platform_device *xtc_hall_legacy_pdev;
static DEFINE_MUTEX(xtc_hall_lock);

static void xtc_hall_report(struct xtc_hall *hall, int status)
{
	char *envp[2];
	int code;

	if (status == 0) {
		code = hall->raw0_code;
		envp[0] = "HALL_MSG=KEY_HIGH";
	} else {
		code = hall->raw1_code;
		envp[0] = "HALL_MSG=KEY_LOW";
	}
	envp[1] = NULL;

	pm_wakeup_event(&hall->input->dev, 300);

	input_event(hall->input, EV_KEY, code, 1);
	input_event(hall->input, EV_SYN, SYN_REPORT, 0);
	input_event(hall->input, EV_KEY, code, 0);
	input_event(hall->input, EV_SYN, SYN_REPORT, 0);
	kobject_uevent_env(&hall->input->dev.kobj, KOBJ_CHANGE, envp);

	dev_dbg(hall->dev,
		"hall_delay_work curr:%d, last:%d\n", status, hall->last_status);
}

static void xtc_hall_work(struct work_struct *work)
{
	struct xtc_hall *hall = container_of(work, struct xtc_hall,
					     work.work);
	int status;

	status = gpiod_get_raw_value(hall->gpio) ? 1 : 0;
	if (status != hall->last_status) {
		xtc_hall_report(hall, status);
		hall->last_status = status;
	} else {
		dev_dbg(hall->dev, "hall status is the same,filter\n");
	}

	if (hall->poll_mode)
		queue_delayed_work(system_wq, &hall->work,
				   msecs_to_jiffies(hall->debounce_ms));
}

static irqreturn_t xtc_hall_irq_thread(int irq, void *data)
{
	struct xtc_hall *hall = data;

	cancel_delayed_work_sync(&hall->work);
	queue_delayed_work(system_wq, &hall->work,
			   msecs_to_jiffies(hall->debounce_ms));

	return IRQ_HANDLED;
}

static int xtc_hall_proc_show(struct seq_file *m, void *v)
{
	struct xtc_hall *hall;

	mutex_lock(&xtc_hall_lock);
	hall = xtc_hall_global;
	if (hall)
		seq_printf(m, "%d\n", READ_ONCE(hall->last_status));
	mutex_unlock(&xtc_hall_lock);

	return 0;
}

static int xtc_hall_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, xtc_hall_proc_show, NULL);
}

static const struct file_operations xtc_hall_proc_fops = {
	.owner = THIS_MODULE,
	.open = xtc_hall_proc_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static int xtc_hall_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct xtc_hall *hall;
	struct gpio_desc *desc = NULL;
	int ret;

	hall = devm_kzalloc(dev, sizeof(*hall), GFP_KERNEL);
	if (!hall)
		return -ENOMEM;

	hall->dev = dev;
	hall->debounce_ms = XTC_HALL_DEF_DEBOUNCE_MS;
	hall->raw0_code = XTC_HALL_DEF_RAW0_CODE;
	hall->raw1_code = XTC_HALL_DEF_RAW1_CODE;

	if (np) {
		of_property_read_u32(np, "debounce-ms", &hall->debounce_ms);
		if (hall->debounce_ms <= 0)
			hall->debounce_ms = XTC_HALL_DEF_DEBOUNCE_MS;
		of_property_read_u32(np, "xtc,key-raw0-code", &hall->raw0_code);
		of_property_read_u32(np, "xtc,key-raw1-code", &hall->raw1_code);

		desc = devm_gpiod_get_optional(dev, "hall", GPIOD_IN);
		if (IS_ERR(desc))
			return PTR_ERR(desc);
		if (!desc) {
			desc = devm_gpiod_get_from_of_node(dev, np, "gpios", 0,
							   GPIOD_IN, "xtc-hall");
			if (IS_ERR(desc))
				return PTR_ERR(desc);
		}
	} else {
		/* ND01 has no DT node for the hall driver; it uses GPIO 127. */
		ret = devm_gpio_request(dev, XTC_HALL_LEGACY_GPIO,
					"hall_sensor");
		if (ret)
			return ret;
		gpio_direction_input(XTC_HALL_LEGACY_GPIO);
		desc = gpio_to_desc(XTC_HALL_LEGACY_GPIO);
	}
	hall->gpio = desc;

	hall->last_status = gpiod_get_raw_value(hall->gpio) ? 1 : 0;

	hall->input = devm_input_allocate_device(dev);
	if (!hall->input)
		return -ENOMEM;
	hall->input->name = XTC_HALL_DEV_NAME;
	hall->input->phys = "xtc_hall/input0";
	hall->input->id.bustype = BUS_HOST;
	input_set_drvdata(hall->input, hall);
	input_set_capability(hall->input, EV_KEY, hall->raw0_code);
	input_set_capability(hall->input, EV_KEY, hall->raw1_code);

	INIT_DELAYED_WORK(&hall->work, xtc_hall_work);

	ret = input_register_device(hall->input);
	if (ret) {
		dev_err(dev, "register input device hall_dev failed! error code: %d\n",
			ret);
		return ret;
	}

	platform_set_drvdata(pdev, hall);

	hall->irq = gpiod_to_irq(hall->gpio);
	if (hall->irq >= 0) {
		ret = devm_request_threaded_irq(dev, hall->irq, NULL,
						xtc_hall_irq_thread,
						IRQF_TRIGGER_RISING |
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT,
						"xtc-hall", hall);
		if (ret) {
			dev_warn(dev,
				 "cannot request irq %d (%d), using polling\n",
				 hall->irq, ret);
			hall->irq = -1;
		}
	}
	if (hall->irq < 0) {
		hall->poll_mode = true;
		queue_delayed_work(system_wq, &hall->work,
				   msecs_to_jiffies(hall->debounce_ms));
	}

	if ((!np || of_property_read_bool(np, "wakeup-source")) &&
	    hall->irq >= 0) {
		device_init_wakeup(dev, true);
		irq_set_irq_wake(hall->irq, 1);
	}

	mutex_lock(&xtc_hall_lock);
	xtc_hall_global = hall;
	mutex_unlock(&xtc_hall_lock);
	proc_create_data("xtchall", 0444, NULL, &xtc_hall_proc_fops, NULL);

	dev_info(dev, "hall_init successful (irq=%d, poll=%d, debounce=%dms)\n",
		 hall->irq, hall->poll_mode, hall->debounce_ms);

	return 0;
}

static int xtc_hall_remove(struct platform_device *pdev)
{
	struct xtc_hall *hall = platform_get_drvdata(pdev);

	remove_proc_entry("xtchall", NULL);
	mutex_lock(&xtc_hall_lock);
	if (xtc_hall_global == hall)
		xtc_hall_global = NULL;
	mutex_unlock(&xtc_hall_lock);

	cancel_delayed_work_sync(&hall->work);
	if (device_may_wakeup(&pdev->dev))
		device_init_wakeup(&pdev->dev, false);

	dev_info(&pdev->dev, "hall sensor exit!\n");
	return 0;
}

static const struct of_device_id xtc_hall_of_match[] = {
	{ .compatible = "xtc,hall-sensor" },
	{ .compatible = "xtc_hall" },
	{ }
};
MODULE_DEVICE_TABLE(of, xtc_hall_of_match);

static const struct platform_device_id xtc_hall_id_table[] = {
	{ "xtc-hall-legacy", 0 },
	{ }
};
MODULE_DEVICE_TABLE(platform, xtc_hall_id_table);

static struct platform_driver xtc_hall_driver = {
	.probe = xtc_hall_probe,
	.remove = xtc_hall_remove,
	.id_table = xtc_hall_id_table,
	.driver = {
		.name = "xtc-hall",
		.of_match_table = xtc_hall_of_match,
	},
};

static bool xtc_hall_has_dt_node(void)
{
	struct device_node *np;
	bool found = false;

	np = of_find_compatible_node(NULL, NULL, "xtc,hall-sensor");
	if (!np)
		np = of_find_compatible_node(NULL, NULL, "xtc_hall");
	if (np) {
		of_node_put(np);
		found = true;
	}
	return found;
}

static int __init xtc_hall_init(void)
{
	int ret;

	ret = platform_driver_register(&xtc_hall_driver);
	if (ret)
		return ret;

	if (!xtc_hall_has_dt_node()) {
		xtc_hall_legacy_pdev =
			platform_device_register_simple("xtc-hall-legacy", -1,
							NULL, 0);
		if (IS_ERR(xtc_hall_legacy_pdev)) {
			ret = PTR_ERR(xtc_hall_legacy_pdev);
			xtc_hall_legacy_pdev = NULL;
			platform_driver_unregister(&xtc_hall_driver);
			return ret;
		}
	}
	return 0;
}

static void __exit xtc_hall_exit(void)
{
	if (xtc_hall_legacy_pdev) {
		platform_device_unregister(xtc_hall_legacy_pdev);
		xtc_hall_legacy_pdev = NULL;
	}
	platform_driver_unregister(&xtc_hall_driver);
}

module_init(xtc_hall_init);
module_exit(xtc_hall_exit);

MODULE_DESCRIPTION("XTC hall sensor driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:xtc-hall");
