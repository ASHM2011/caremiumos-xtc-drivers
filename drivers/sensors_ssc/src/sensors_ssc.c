// SPDX-License-Identifier: GPL-2.0-only
/*
 * Qualcomm sensors SSC clean port for XTC/CaremiumOS.
 *
 * Based on the GPL-2.0 Qualcomm CAF driver drivers/sensors/sensors_ssc.c
 * (Copyright (c) 2012-2017, The Linux Foundation).  The vendor-only
 * subsystem_get_with_fwname()/subsystem_restart_dev() calls are replaced by
 * the mainline remoteproc API.  Device-tree bindings:
 *
 *   compatible = "qcom,msm-ssc-sensors";
 *   qcom,rproc = <&slpi_rproc>;         optional remoteproc phandle
 *   qcom,firmware-name = "slpi";        optional firmware override
 *
 * User-space ABI preserved from the original driver:
 *   /dev/sensors                        DSPS slow timer read ioctl
 *   /sys/kernel/boot_slpi/boot          1 = boot SLPI, 0 = shutdown SLPI
 *   /sys/kernel/boot_slpi/ssr           1 = restart SLPI
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/ioctl.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/workqueue.h>
#include <linux/remoteproc.h>
#include <linux/err.h>
#include <linux/delay.h>
#include <linux/version.h>

#if defined(CONFIG_ARM) || defined(CONFIG_ARM64)
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 0, 0)
#include <asm/arch_timer.h>
#else
#include <clocksource/arm_arch_timer.h>
#endif
#endif

#define XTC_SSC_CLASS_NAME	"ssc"
#define XTC_SSC_DRV_NAME	"sensors"
#define XTC_SSC_DRV_VERSION	"2.00-clean"

/* DSPS_IOCTL_READ_SLOW_TIMER: _IOR(0x64, 3, u32) == 0x80046403 */
#define XTC_SSC_IOCTL_READ_SLOW_TIMER	_IOR(0x64, 3, u32)

#define XTC_SSC_QTICK_DIV_FACTOR	0x249F
#define XTC_SSC_IMAGE_LOAD_CMD		1
#define XTC_SSC_IMAGE_UNLOAD_CMD	0
#define XTC_SSC_SSR_RESET_CMD		1

struct xtc_ssc_control {
	struct class *dev_class;
	dev_t dev_num;
	struct device *dev;
	struct cdev *cdev;
};

struct xtc_slpi_priv {
	struct device *dev;
	struct rproc *rproc;
	char *firmware_name;
	struct kobject *boot_slpi_obj;
	struct attribute_group *attr_group;
	struct work_struct boot_work;
	struct work_struct shutdown_work;
	struct work_struct restart_work;
	bool booted;
};

static struct xtc_ssc_control ssc_ctl;
static struct xtc_slpi_priv *slpi_priv_global;

static struct kobj_attribute xtc_slpi_boot_attr;
static struct kobj_attribute xtc_slpi_ssr_attr;

static struct attribute *xtc_slpi_attrs[] = {
	&xtc_slpi_boot_attr.attr,
	&xtc_slpi_ssr_attr.attr,
	NULL,
};

static u32 xtc_sns_read_qtimer(void)
{
	u64 val;

#if defined(CONFIG_ARM) || defined(CONFIG_ARM64)
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 0, 0)
	val = arch_counter_get_cntvct();
#else
	val = arch_timer_read_counter();
#endif
#else
	val = ktime_get_ns();
#endif
	val <<= 4;
	do_div(val, XTC_SSC_QTICK_DIV_FACTOR);
	return (u32)val;
}

static void xtc_slpi_boot_work(struct work_struct *work)
{
	struct xtc_slpi_priv *priv = container_of(work,
			struct xtc_slpi_priv, boot_work);
	int ret;

	if (priv->booted)
		return;
	if (!priv->rproc) {
		dev_err(priv->dev, "no SLPI remoteproc associated\n");
		return;
	}
	if (priv->firmware_name)
		priv->rproc->firmware = priv->firmware_name;

	ret = rproc_boot(priv->rproc);
	if (ret) {
		dev_err(priv->dev, "rproc_boot(%s) failed: %d\n",
			priv->rproc->name, ret);
		return;
	}
	priv->booted = true;
	dev_dbg(priv->dev, "SLPI remoteproc booted\n");
}

static void xtc_slpi_shutdown_work(struct work_struct *work)
{
	struct xtc_slpi_priv *priv = container_of(work,
			struct xtc_slpi_priv, shutdown_work);

	if (!priv->booted || !priv->rproc)
		return;
	rproc_shutdown(priv->rproc);
	priv->booted = false;
	dev_dbg(priv->dev, "SLPI remoteproc shut down\n");
}

static void xtc_slpi_restart_work(struct work_struct *work)
{
	struct xtc_slpi_priv *priv = container_of(work,
			struct xtc_slpi_priv, restart_work);
	int ret;

	if (!priv->rproc) {
		dev_err(priv->dev, "no SLPI remoteproc associated\n");
		return;
	}
	if (priv->booted) {
		rproc_shutdown(priv->rproc);
		priv->booted = false;
	}
	if (priv->firmware_name)
		priv->rproc->firmware = priv->firmware_name;
	ret = rproc_boot(priv->rproc);
	if (ret) {
		dev_err(priv->dev, "SLPI restart failed: %d\n", ret);
		return;
	}
	priv->booted = true;
	dev_info(priv->dev, "SLPI remoteproc restarted\n");
}

static ssize_t xtc_slpi_boot_store(struct kobject *kobj,
		struct kobj_attribute *attr, const char *buf, size_t count)
{
	struct xtc_slpi_priv *priv = slpi_priv_global;
	int boot;

	if (!priv)
		return -ENODEV;
	if (kstrtoint(buf, 10, &boot) < 0)
		return -EINVAL;

	if (boot == XTC_SSC_IMAGE_LOAD_CMD)
		schedule_work(&priv->boot_work);
	else if (boot == XTC_SSC_IMAGE_UNLOAD_CMD)
		schedule_work(&priv->shutdown_work);
	else
		return -EINVAL;
	return count;
}

static ssize_t xtc_slpi_ssr_store(struct kobject *kobj,
		struct kobj_attribute *attr, const char *buf, size_t count)
{
	struct xtc_slpi_priv *priv = slpi_priv_global;
	int cmd;

	if (!priv)
		return -ENODEV;
	if (kstrtoint(buf, 10, &cmd) < 0)
		return -EINVAL;
	if (cmd != XTC_SSC_SSR_RESET_CMD)
		return -EINVAL;

	dev_err(priv->dev, "SLPI restart requested\n");
	schedule_work(&priv->restart_work);
	return count;
}

static struct kobj_attribute xtc_slpi_boot_attr =
	__ATTR(boot, 0220, NULL, xtc_slpi_boot_store);
static struct kobj_attribute xtc_slpi_ssr_attr =
	__ATTR(ssr, 0220, NULL, xtc_slpi_ssr_store);

static int xtc_slpi_init_sysfs(struct platform_device *pdev,
			       struct xtc_slpi_priv *priv)
{
	int ret;

	priv->attr_group = devm_kzalloc(&pdev->dev,
			sizeof(*priv->attr_group), GFP_KERNEL);
	if (!priv->attr_group)
		return -ENOMEM;
	priv->attr_group->attrs = xtc_slpi_attrs;

	priv->boot_slpi_obj = kobject_create_and_add("boot_slpi",
						     kernel_kobj);
	if (!priv->boot_slpi_obj)
		return -ENOMEM;

	ret = sysfs_create_group(priv->boot_slpi_obj, priv->attr_group);
	if (ret) {
		kobject_del(priv->boot_slpi_obj);
		priv->boot_slpi_obj = NULL;
		return ret;
	}
	return 0;
}

static void xtc_slpi_teardown_sysfs(struct xtc_slpi_priv *priv)
{
	if (priv->boot_slpi_obj) {
		sysfs_remove_group(priv->boot_slpi_obj, priv->attr_group);
		kobject_del(priv->boot_slpi_obj);
		priv->boot_slpi_obj = NULL;
	}
}

static int xtc_ssc_open(struct inode *ip, struct file *fp)
{
	return 0;
}

static int xtc_ssc_release(struct inode *inode, struct file *file)
{
	return 0;
}

static long xtc_ssc_ioctl(struct file *file, unsigned int cmd,
			  unsigned long arg)
{
	u32 val;

	switch (cmd) {
	case XTC_SSC_IOCTL_READ_SLOW_TIMER:
		val = xtc_sns_read_qtimer();
		return put_user(val, (u32 __user *)arg);
	default:
		return -EINVAL;
	}
}

static const struct file_operations xtc_sensors_ssc_fops = {
	.owner = THIS_MODULE,
	.open = xtc_ssc_open,
	.release = xtc_ssc_release,
	.unlocked_ioctl = xtc_ssc_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = xtc_ssc_ioctl,
#endif
};

static int xtc_sensors_ssc_probe(struct platform_device *pdev)
{
	struct xtc_slpi_priv *priv;
	struct device_node *np = pdev->dev.of_node;
	const char *fw_name = NULL;
	u32 rproc_phandle;
	int ret;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	priv->dev = &pdev->dev;
	platform_set_drvdata(pdev, priv);

	if (np) {
		if (of_property_read_string(np, "qcom,firmware-name",
					    &fw_name) == 0) {
			priv->firmware_name = devm_kstrdup(&pdev->dev,
					fw_name, GFP_KERNEL);
			if (!priv->firmware_name)
				return -ENOMEM;
		}
		if (of_property_read_u32(np, "qcom,rproc",
					 &rproc_phandle) == 0) {
			priv->rproc = rproc_get_by_phandle(rproc_phandle);
			if (!priv->rproc) {
				dev_warn(&pdev->dev,
					 "remoteproc phandle not found\n");
				ret = -EPROBE_DEFER;
				goto err_put_rproc;
			}
		} else {
			dev_info(&pdev->dev,
				 "no qcom,rproc phandle; SLPI boot disabled\n");
		}
	}

	INIT_WORK(&priv->boot_work, xtc_slpi_boot_work);
	INIT_WORK(&priv->shutdown_work, xtc_slpi_shutdown_work);
	INIT_WORK(&priv->restart_work, xtc_slpi_restart_work);

	ret = xtc_slpi_init_sysfs(pdev, priv);
	if (ret) {
		dev_err(&pdev->dev, "failed to init boot_slpi sysfs: %d\n",
			ret);
		goto err_put_rproc;
	}
	slpi_priv_global = priv;

	ssc_ctl.dev_class = class_create(THIS_MODULE, XTC_SSC_CLASS_NAME);
	if (IS_ERR(ssc_ctl.dev_class)) {
		ret = PTR_ERR(ssc_ctl.dev_class);
		goto err_put_rproc;
	}
	ret = alloc_chrdev_region(&ssc_ctl.dev_num, 0, 1,
				  XTC_SSC_DRV_NAME);
	if (ret)
		goto err_class;
	ssc_ctl.dev = device_create(ssc_ctl.dev_class, NULL,
				    ssc_ctl.dev_num, &ssc_ctl,
				    XTC_SSC_DRV_NAME);
	if (IS_ERR(ssc_ctl.dev)) {
		ret = PTR_ERR(ssc_ctl.dev);
		goto err_region;
	}
	ssc_ctl.cdev = cdev_alloc();
	if (!ssc_ctl.cdev) {
		ret = -ENOMEM;
		goto err_device;
	}
	cdev_init(ssc_ctl.cdev, &xtc_sensors_ssc_fops);
	ssc_ctl.cdev->owner = THIS_MODULE;
	ret = cdev_add(ssc_ctl.cdev, ssc_ctl.dev_num, 1);
	if (ret)
		goto err_cdev;

	dev_info(&pdev->dev, "sensors SSC clean driver %s ready\n",
		 XTC_SSC_DRV_VERSION);
	return 0;

err_cdev:
	kfree(ssc_ctl.cdev);
	ssc_ctl.cdev = NULL;
err_device:
	device_destroy(ssc_ctl.dev_class, ssc_ctl.dev_num);
err_region:
	unregister_chrdev_region(ssc_ctl.dev_num, 1);
err_class:
	class_destroy(ssc_ctl.dev_class);
err_put_rproc:
	if (priv->rproc)
		rproc_put(priv->rproc);
	return ret;
}

static int xtc_sensors_ssc_remove(struct platform_device *pdev)
{
	struct xtc_slpi_priv *priv = platform_get_drvdata(pdev);

	cancel_work_sync(&priv->boot_work);
	cancel_work_sync(&priv->shutdown_work);
	cancel_work_sync(&priv->restart_work);
	if (priv->booted && priv->rproc) {
		rproc_shutdown(priv->rproc);
		priv->booted = false;
	}
	xtc_slpi_teardown_sysfs(priv);
	if (priv->rproc) {
		rproc_put(priv->rproc);
		priv->rproc = NULL;
	}
	slpi_priv_global = NULL;

	if (ssc_ctl.cdev) {
		cdev_del(ssc_ctl.cdev);
		kfree(ssc_ctl.cdev);
		ssc_ctl.cdev = NULL;
	}
	device_destroy(ssc_ctl.dev_class, ssc_ctl.dev_num);
	unregister_chrdev_region(ssc_ctl.dev_num, 1);
	class_destroy(ssc_ctl.dev_class);
	return 0;
}

static const struct of_device_id xtc_sensors_ssc_of_match[] = {
	{ .compatible = "qcom,msm-ssc-sensors" },
	{ },
};
MODULE_DEVICE_TABLE(of, xtc_sensors_ssc_of_match);

static struct platform_driver xtc_sensors_ssc_driver = {
	.probe = xtc_sensors_ssc_probe,
	.remove = xtc_sensors_ssc_remove,
	.driver = {
		.name = "sensors-ssc",
		.of_match_table = xtc_sensors_ssc_of_match,
	},
};

static int __init xtc_sensors_ssc_init(void)
{
	return platform_driver_register(&xtc_sensors_ssc_driver);
}

static void __exit xtc_sensors_ssc_exit(void)
{
	platform_driver_unregister(&xtc_sensors_ssc_driver);
}

module_init(xtc_sensors_ssc_init);
module_exit(xtc_sensors_ssc_exit);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Qualcomm sensors SSC clean port (SLPI loader + timer ioctl)");
