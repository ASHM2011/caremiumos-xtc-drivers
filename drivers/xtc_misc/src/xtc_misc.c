// SPDX-License-Identifier: GPL-2.0
/*
 * XTC misc helpers (clean-room implementation)
 *
 * The ND01 vendor kernel creates a "xtc" class and links input devices into
 * /sys/class/xtc/<name>:
 *   /sys/class/xtc/accel -> ../../devices/virtual/input/input2
 *   ...
 *   /sys/class/xtc/tp    -> .../input/input28
 *
 * User space (sensor HAL and touch calibration tools) opens these links
 * directly.  This module creates the class and exports the link helpers used
 * optionally by the clean BBD sensorhub and touch drivers.
 */

#include <linux/device.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/sysfs.h>
#include "xtc_compat.h"

/*
 * drivers/base/base.h defines struct subsys_private with "struct kset subsys"
 * as its first member on both Linux 4.9 and 5.4; struct class only exposes an
 * opaque pointer to it.  Mirror the leading layout to reach the class kobject
 * without depending on driver-core private headers.
 */
struct xtc_subsys_prefix {
	struct kset subsys;
};

static struct class *xtc_class;

static struct kobject *xtc_class_kobj(void)
{
	struct xtc_subsys_prefix *priv;

	if (!xtc_class || !xtc_class->p)
		return NULL;
	priv = (struct xtc_subsys_prefix *)xtc_class->p;
	return &priv->subsys.kobj;
}

int xtc_sysfslink_register_name(struct device *dev, const char *name)
{
	struct kobject *parent = xtc_class_kobj();

	if (!parent || !dev || !name || !name[0])
		return -EINVAL;
	return sysfs_create_link(parent, &dev->kobj, name);
}
EXPORT_SYMBOL_GPL(xtc_sysfslink_register_name);

void xtc_sysfslink_unregister(struct device *dev, const char *name)
{
	struct kobject *parent = xtc_class_kobj();

	if (!parent || !dev || !name || !name[0])
		return;
	sysfs_remove_link(parent, name);
}
EXPORT_SYMBOL_GPL(xtc_sysfslink_unregister);

static int __init xtc_misc_init(void)
{
	xtc_class = class_create(THIS_MODULE, "xtc");
	if (IS_ERR(xtc_class)) {
		pr_err("xtc_misc: class_create failed: %ld\n",
		       PTR_ERR(xtc_class));
		return PTR_ERR(xtc_class);
	}
	pr_info("xtc_misc: /sys/class/xtc ready\n");
	return 0;
}

static void __exit xtc_misc_exit(void)
{
	if (xtc_class) {
		class_destroy(xtc_class);
		xtc_class = NULL;
	}
}

module_init(xtc_misc_init);
module_exit(xtc_misc_exit);

MODULE_DESCRIPTION("XTC misc class and sysfs link helpers");
MODULE_LICENSE("GPL");
