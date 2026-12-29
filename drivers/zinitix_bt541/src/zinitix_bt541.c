// SPDX-License-Identifier: GPL-2.0-only
/*
 * Zinitix BT541 touchscreen driver
 *
 * Based on the mainline zinitix driver by Michael Srba
 * <Michael.Srba@seznam.cz>, backported to Linux 5.4 and extended with the
 * legacy XTC ND01 device-tree bindings:
 *   - compatible "zinitix,bt541_ts_device"
 *   - "zinitix,x_resolution" / "zinitix,y_resolution"
 *   - regulators named "vdd" + "vcc_i2c" (in addition to vdd/vddo and
 *     vcca/vdd used by other boards)
 *
 * The I2C register protocol and power-on sequence are identical to the
 * mainline driver and match the decompiled vendor driver on ND01.
 *
 * Device tree (standard binding):
 *   compatible = "zinitix,bt541";
 *   reg = <0x20>;
 *   interrupts = <...>;
 *   vdd-supply = <...>;
 *   vcc_i2c-supply = <...>;
 *   touchscreen-size-x = <319>;
 *   touchscreen-size-y = <359>;
 *   linux,keycodes = <...>;
 */

#include <linux/delay.h>
#include "xtc_compat.h"
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/gpio/consumer.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/property.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

/* Register map (from mainline zinitix driver, verified against ND01 logs) */
#define ZINITIX_SWRESET_CMD			0x0000
#define ZINITIX_WAKEUP_CMD			0x0001
#define ZINITIX_IDLE_CMD			0x0004
#define ZINITIX_SLEEP_CMD			0x0005
#define ZINITIX_CLEAR_INT_STATUS_CMD		0x0003
#define ZINITIX_CALIBRATE_CMD			0x0006
#define ZINITIX_SAVE_STATUS_CMD			0x0007
#define ZINITIX_SAVE_CALIBRATION_CMD		0x0008
#define ZINITIX_RECALL_FACTORY_CMD		0x000f

#define ZINITIX_THRESHOLD			0x0020
#define ZINITIX_LARGE_PALM_REJECT_AREA_TH	0x003f
#define ZINITIX_TOUCH_MODE			0x0010
#define ZINITIX_CHIP_REVISION			0x0011
#define ZINITIX_CHIP_BTX0X_MASK			0xf0f0
#define ZINITIX_CHIP_BT4X2			0x4020
#define ZINITIX_CHIP_BT4X3			0x4030
#define ZINITIX_CHIP_BT4X4			0x4040
#define ZINITIX_FIRMWARE_VERSION		0x0012
#define ZINITIX_DATA_VERSION_REG		0x0013
#define ZINITIX_HW_ID				0x0014
#define ZINITIX_SUPPORTED_FINGER_NUM		0x0015
#define ZINITIX_EEPROM_INFO			0x0018
#define ZINITIX_INITIAL_TOUCH_MODE		0x0019
#define ZINITIX_VENDOR_ID			0x001c
#define ZINITIX_TOTAL_NUMBER_OF_X		0x0060
#define ZINITIX_TOTAL_NUMBER_OF_Y		0x0061
#define ZINITIX_BUTTON_SUPPORTED_NUM		0x00b0
#define ZINITIX_X_RESOLUTION			0x00c0
#define ZINITIX_Y_RESOLUTION			0x00c1
#define ZINITIX_POINT_STATUS_REG		0x0080
#define ZINITIX_BT4X2_ICON_STATUS_REG		0x009a
#define ZINITIX_BT4X3_ICON_STATUS_REG		0x00a0
#define ZINITIX_BT4X4_ICON_STATUS_REG		0x00a0
#define ZINITIX_BT5XX_ICON_STATUS_REG		0x00aa
#define ZINITIX_POINT_COORD_REG			(ZINITIX_POINT_STATUS_REG + 2)
#define ZINITIX_INT_ENABLE_FLAG			0x00f0
#define ZINITIX_DELAY_RAW_FOR_HOST		0x007f

/* Interrupt & status register flags */
#define BIT_PT_CNT_CHANGE		BIT(0)
#define BIT_DOWN			BIT(1)
#define BIT_MOVE			BIT(2)
#define BIT_UP				BIT(3)
#define BIT_PALM			BIT(4)
#define BIT_PALM_REJECT			BIT(5)
#define BIT_RESERVED_0			BIT(6)
#define BIT_RESERVED_1			BIT(7)
#define BIT_WEIGHT_CHANGE		BIT(8)
#define BIT_PT_NO_CHANGE		BIT(9)
#define BIT_REJECT			BIT(10)
#define BIT_PT_EXIST			BIT(11)
#define BIT_RESERVED_2			BIT(12)
#define BIT_ERROR			BIT(13)
#define BIT_DEBUG			BIT(14)
#define BIT_ICON_EVENT			BIT(15)

#define SUB_BIT_EXIST			BIT(0)
#define SUB_BIT_DOWN			BIT(1)
#define SUB_BIT_MOVE			BIT(2)
#define SUB_BIT_UP			BIT(3)
#define SUB_BIT_UPDATE			BIT(4)
#define SUB_BIT_WAIT			BIT(5)

#define DEFAULT_TOUCH_POINT_MODE		2
#define MAX_SUPPORTED_FINGER_NUM		5
#define MAX_SUPPORTED_BUTTON_NUM		8
#define CHIP_ON_DELAY				15 /* ms */
#define FIRMWARE_ON_DELAY			40 /* ms */

struct point_coord {
	__le16	x;
	__le16	y;
	u8	width;
	u8	sub_status;
	u8	minor_width;
	u8	angle;
};

struct touch_event {
	__le16	status;
	u8	finger_mask;
	u8	time_stamp;
	struct point_coord point_coord[MAX_SUPPORTED_FINGER_NUM];
};

struct bt541_ts_data {
	struct i2c_client *client;
	struct input_dev *input_dev;
	struct touchscreen_properties prop;
	struct regulator_bulk_data supplies[2];
	struct gpio_desc *reset_gpio;
	u32 zinitix_mode;
	u32 keycodes[MAX_SUPPORTED_BUTTON_NUM];
	int num_keycodes;
	bool have_versioninfo;
	u16 chip_revision;
	u16 firmware_version;
	u16 regdata_version;
	u16 icon_status_reg;
	u16 saved_touch_mode;
	int bigobject_off;
	u8 water_state;
	u32 resume_count;
	u32 continue_count;
	int nfc_switch;
	bool xtc_link;
};

static int zinitix_read_data(struct i2c_client *client,
			     u16 reg, void *values, size_t length)
{
	__le16 reg_le = cpu_to_le16(reg);
	int ret;

	/* A single i2c_transfer() transaction does not work here. */
	ret = i2c_master_send(client, (u8 *)&reg_le, sizeof(reg_le));
	if (ret != sizeof(reg_le))
		return ret < 0 ? ret : -EIO;

	ret = i2c_master_recv(client, (u8 *)values, length);
	if (ret != length)
		return ret < 0 ? ret : -EIO;

	return 0;
}

static int zinitix_write_u16(struct i2c_client *client, u16 reg, u16 value)
{
	__le16 packet[2] = { cpu_to_le16(reg), cpu_to_le16(value) };
	int ret;

	ret = i2c_master_send(client, (u8 *)packet, sizeof(packet));
	if (ret != sizeof(packet))
		return ret < 0 ? ret : -EIO;

	return 0;
}

static int zinitix_write_cmd(struct i2c_client *client, u16 reg)
{
	__le16 reg_le = cpu_to_le16(reg);
	int ret;

	ret = i2c_master_send(client, (u8 *)&reg_le, sizeof(reg_le));
	if (ret != sizeof(reg_le))
		return ret < 0 ? ret : -EIO;

	return 0;
}

static u16 zinitix_get_u16_reg(struct bt541_ts_data *bt541, u16 vreg)
{
	struct i2c_client *client = bt541->client;
	int error;
	__le16 val;

	error = zinitix_read_data(client, vreg, (void *)&val, 2);
	if (error)
		return U8_MAX;

	return le16_to_cpu(val);
}

static int zinitix_init_touch(struct bt541_ts_data *bt541)
{
	struct i2c_client *client = bt541->client;
	int i;
	int error;
	u16 int_flags;

	error = zinitix_write_cmd(client, ZINITIX_SWRESET_CMD);
	if (error) {
		dev_err(&client->dev, "Failed to write reset command\n");
		return error;
	}

	if (!bt541->have_versioninfo) {
		bt541->chip_revision = zinitix_get_u16_reg(bt541,
						ZINITIX_CHIP_REVISION);
		bt541->firmware_version = zinitix_get_u16_reg(bt541,
						ZINITIX_FIRMWARE_VERSION);
		bt541->regdata_version = zinitix_get_u16_reg(bt541,
						ZINITIX_DATA_VERSION_REG);
		bt541->have_versioninfo = true;

		dev_info(&client->dev,
			 "chip revision %04x firmware version %04x regdata version %04x\n",
			 bt541->chip_revision, bt541->firmware_version,
			 bt541->regdata_version);

		switch (bt541->chip_revision & ZINITIX_CHIP_BTX0X_MASK) {
		case ZINITIX_CHIP_BT4X2:
			bt541->icon_status_reg = ZINITIX_BT4X2_ICON_STATUS_REG;
			break;
		case ZINITIX_CHIP_BT4X3:
			bt541->icon_status_reg = ZINITIX_BT4X3_ICON_STATUS_REG;
			break;
		case ZINITIX_CHIP_BT4X4:
			bt541->icon_status_reg = ZINITIX_BT4X4_ICON_STATUS_REG;
			break;
		default:
			bt541->icon_status_reg = ZINITIX_BT5XX_ICON_STATUS_REG;
			break;
		}
	}

	error = zinitix_write_u16(client, ZINITIX_INT_ENABLE_FLAG, 0x0);
	if (error)
		return error;

	error = zinitix_write_u16(client, ZINITIX_X_RESOLUTION,
				  bt541->prop.max_x);
	if (error)
		return error;

	error = zinitix_write_u16(client, ZINITIX_Y_RESOLUTION,
				  bt541->prop.max_y);
	if (error)
		return error;

	error = zinitix_write_u16(client, ZINITIX_SUPPORTED_FINGER_NUM,
				  MAX_SUPPORTED_FINGER_NUM);
	if (error)
		return error;

	error = zinitix_write_u16(client, ZINITIX_BUTTON_SUPPORTED_NUM,
				  bt541->num_keycodes);
	if (error)
		return error;

	error = zinitix_write_u16(client, ZINITIX_INITIAL_TOUCH_MODE,
				  bt541->zinitix_mode);
	if (error)
		return error;

	error = zinitix_write_u16(client, ZINITIX_TOUCH_MODE,
				  bt541->zinitix_mode);
	if (error)
		return error;

	int_flags = BIT_PT_CNT_CHANGE | BIT_DOWN | BIT_MOVE | BIT_UP;
	if (bt541->num_keycodes)
		int_flags |= BIT_ICON_EVENT;

	error = zinitix_write_u16(client, ZINITIX_INT_ENABLE_FLAG, int_flags);
	if (error)
		return error;

	for (i = 0; i < 10; i++) {
		zinitix_write_cmd(client, ZINITIX_CLEAR_INT_STATUS_CMD);
		udelay(10);
	}

	return 0;
}

static int zinitix_init_regulators(struct bt541_ts_data *bt541)
{
	struct device *dev = &bt541->client->dev;
	int error;

	if (of_find_property(dev->of_node, "vddo-supply", NULL)) {
		bt541->supplies[0].supply = "vdd";
		bt541->supplies[1].supply = "vddo";
	} else if (of_find_property(dev->of_node, "vcc_i2c-supply", NULL)) {
		/* XTC ND01 names */
		bt541->supplies[0].supply = "vdd";
		bt541->supplies[1].supply = "vcc_i2c";
	} else {
		bt541->supplies[0].supply = "vcca";
		bt541->supplies[1].supply = "vdd";
	}
	error = devm_regulator_bulk_get(dev,
					ARRAY_SIZE(bt541->supplies),
					bt541->supplies);
	if (error < 0) {
		dev_err(dev, "Failed to get regulators: %d\n", error);
		return error;
	}

	return 0;
}

static int zinitix_send_power_on_sequence(struct bt541_ts_data *bt541)
{
	int error;
	struct i2c_client *client = bt541->client;

	error = zinitix_write_u16(client, 0xc000, 0x0001);
	if (error)
		return error;
	udelay(10);

	error = zinitix_write_cmd(client, 0xc004);
	if (error)
		return error;
	udelay(10);

	error = zinitix_write_u16(client, 0xc002, 0x0001);
	if (error)
		return error;
	mdelay(2);

	error = zinitix_write_u16(client, 0xc001, 0x0001);
	if (error)
		return error;
	msleep(FIRMWARE_ON_DELAY);

	return 0;
}

static void zinitix_report_finger(struct bt541_ts_data *bt541, int slot,
				  const struct point_coord *p)
{
	u16 x, y;

	if (unlikely(!(p->sub_status &
		       (SUB_BIT_UP | SUB_BIT_DOWN | SUB_BIT_MOVE)))) {
		dev_dbg(&bt541->client->dev, "unknown finger event %#02x\n",
			p->sub_status);
		return;
	}

	x = le16_to_cpu(p->x);
	y = le16_to_cpu(p->y);

	input_mt_slot(bt541->input_dev, slot);
	input_mt_report_slot_state(bt541->input_dev, MT_TOOL_FINGER,
				   !(p->sub_status & SUB_BIT_UP));
	if (!(p->sub_status & SUB_BIT_UP)) {
		touchscreen_report_pos(bt541->input_dev, &bt541->prop, x, y, true);
		input_report_abs(bt541->input_dev, ABS_MT_TOUCH_MAJOR, p->width);
		dev_dbg(&bt541->client->dev, "finger %d %s (%u, %u)\n",
			slot, p->sub_status & SUB_BIT_DOWN ? "down" : "move",
			x, y);
	} else {
		dev_dbg(&bt541->client->dev, "finger %d up (%u, %u)\n",
			slot, x, y);
	}
}

static void zinitix_report_keys(struct bt541_ts_data *bt541, u16 icon_events)
{
	int i;

	for (i = 0; i < bt541->num_keycodes; i++)
		input_report_key(bt541->input_dev,
				 bt541->keycodes[i], icon_events & BIT(i));
}

static irqreturn_t zinitix_ts_irq_handler(int irq, void *bt541_handler)
{
	struct bt541_ts_data *bt541 = bt541_handler;
	struct i2c_client *client = bt541->client;
	struct touch_event touch_event;
	unsigned long finger_mask;
	__le16 icon_events;
	int error;
	int i;

	memset(&touch_event, 0, sizeof(touch_event));

	error = zinitix_read_data(bt541->client, ZINITIX_POINT_STATUS_REG,
				  &touch_event, sizeof(touch_event));
	if (error) {
		dev_err(&client->dev, "Failed to read in touchpoint struct\n");
		goto out;
	}

	if (le16_to_cpu(touch_event.status) & BIT_ICON_EVENT) {
		error = zinitix_read_data(bt541->client, bt541->icon_status_reg,
					  &icon_events, sizeof(icon_events));
		if (error)
			goto out;
		zinitix_report_keys(bt541, le16_to_cpu(icon_events));
	}

	finger_mask = touch_event.finger_mask;
	for_each_set_bit(i, &finger_mask, MAX_SUPPORTED_FINGER_NUM) {
		const struct point_coord *p = &touch_event.point_coord[i];

		if (p->sub_status & SUB_BIT_EXIST)
			zinitix_report_finger(bt541, i, p);
	}

	input_mt_sync_frame(bt541->input_dev);
	input_sync(bt541->input_dev);

out:
	zinitix_write_cmd(bt541->client, ZINITIX_CLEAR_INT_STATUS_CMD);
	return IRQ_HANDLED;
}


static void zinitix_set_touchmode(struct bt541_ts_data *bt541, u16 mode)
{
	if (bt541->saved_touch_mode)
		zinitix_write_u16(bt541->client, ZINITIX_DELAY_RAW_FOR_HOST,
				  100);
	zinitix_write_u16(bt541->client, ZINITIX_TOUCH_MODE, mode);
	bt541->saved_touch_mode = mode;
}

static ssize_t bt541_bigobject_off_show(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", bt541->bigobject_off);
}

static ssize_t bt541_bigobject_off_store(struct device *dev,
					 struct device_attribute *attr,
					 const char *buf, size_t count)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	bt541->bigobject_off = val ? 1 : 0;
	return count;
}

static ssize_t bt541_camera_waterdetect_store(struct device *dev,
					      struct device_attribute *attr,
					      const char *buf, size_t count)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);
	int val, ret;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	ret = zinitix_write_u16(bt541->client, 0x0116, val ? 1 : 0);
	if (ret)
		return ret;
	msleep(20);
	return count;
}

static ssize_t bt541_fw_ver_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "zinitix:0x%04X\n",
			 bt541->regdata_version);
}

static ssize_t bt541_multiorder_store(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);
	int val, ret;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	if (val == 0) {
		if (bt541->nfc_switch != 1)
			return count;
		ret = zinitix_write_cmd(bt541->client, 0x000e);
		if (ret)
			return ret;
		usleep_range(20000, 20010);
		bt541->nfc_switch = 0;
	} else {
		if (bt541->nfc_switch != 0)
			return count;
		ret = zinitix_write_cmd(bt541->client, 0x0002);
		if (ret)
			return ret;
		usleep_range(20000, 20010);
		bt541->nfc_switch = 1;
	}
	return count;
}

static ssize_t bt541_pdwaterstate_show(struct device *dev,
				       struct device_attribute *attr,
				       char *buf)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", bt541->water_state);
}

static ssize_t bt541_resumecount_bigdata_show(struct device *dev,
					      struct device_attribute *attr,
					      char *buf)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);
	u32 resume = bt541->resume_count;
	u32 cont = bt541->continue_count;

	bt541->resume_count = 0;
	bt541->continue_count = 0;
	return scnprintf(buf, PAGE_SIZE, "zinitix,%u,%u", resume, cont);
}

static int bt541_run_short_test(struct bt541_ts_data *bt541)
{
	struct i2c_client *client = bt541->client;
	u8 data[13];
	bool run = true;
	int i, error, result = 3;

	if (client->irq > 0)
		disable_irq(client->irq);
	mutex_lock(&bt541->input_dev->mutex);

	error = zinitix_write_cmd(client, 0x0ff8);
	msleep(10);
	zinitix_set_touchmode(bt541, 0x0e);
	for (i = 0; i < 10; i++) {
		zinitix_write_cmd(client, ZINITIX_CLEAR_INT_STATUS_CMD);
		msleep(1);
	}
	memset(data, 0, sizeof(data));
	error = zinitix_read_data(client, 0x0200, data, sizeof(data));
	if (!error)
		zinitix_write_cmd(client, ZINITIX_CLEAR_INT_STATUS_CMD);
	else
		run = false;
	zinitix_set_touchmode(bt541, 0);
	zinitix_write_cmd(client, 0x0ff8);
	msleep(10);

	if (run) {
		result = 2;
		for (i = 0; i < 6; i++) {
			u16 v = le16_to_cpu(*(__le16 *)(data + i * 2));

			if (v != 1000) {
				dev_info(&client->dev,
					 "bt541 short_test invalid value %u at %d\n",
					 v, i);
				result = 3;
				break;
			}
		}
	}

	mutex_unlock(&bt541->input_dev->mutex);
	if (client->irq > 0)
		enable_irq(client->irq);
	return result;
}

static ssize_t bt541_short_test_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d", bt541_run_short_test(bt541));
}

static ssize_t bt541_face_threshold_show(struct device *dev,
					 struct device_attribute *attr,
					 char *buf)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);
	__le16 val;
	int ret;

	ret = zinitix_read_data(bt541->client, 0x03da, &val, sizeof(val));
	if (ret)
		return ret;
	return scnprintf(buf, PAGE_SIZE, "water_face_threshold = %d\n",
			 le16_to_cpu(val));
}

static ssize_t bt541_face_threshold_store(struct device *dev,
					  struct device_attribute *attr,
					  const char *buf, size_t count)
{
	struct bt541_ts_data *bt541 = dev_get_drvdata(dev);
	int val, ret;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	if (val) {
		ret = zinitix_write_u16(bt541->client, 0x03da, val);
		if (ret)
			return ret;
		msleep(20);
	}
	return count;
}

static struct device_attribute bt541_attr_bigobject_off =
	__ATTR(bigobject_off, 0644, bt541_bigobject_off_show,
	       bt541_bigobject_off_store);
static struct device_attribute bt541_attr_camera_waterdetect =
	__ATTR(camera_waterdetect, 0220, NULL, bt541_camera_waterdetect_store);
static struct device_attribute bt541_attr_fw_ver =
	__ATTR(fw_ver, 0444, bt541_fw_ver_show, NULL);
static struct device_attribute bt541_attr_multiorder =
	__ATTR(multiorder, 0664, NULL, bt541_multiorder_store);
static struct device_attribute bt541_attr_pdwaterstate =
	__ATTR(pdwaterstate, 0444, bt541_pdwaterstate_show, NULL);
static struct device_attribute bt541_attr_resumecount_bigdata =
	__ATTR(resumecount_bigdata, 0444, bt541_resumecount_bigdata_show, NULL);
static struct device_attribute bt541_attr_short_test =
	__ATTR(short_test, 0444, bt541_short_test_show, NULL);
static struct device_attribute bt541_attr_face_threshold =
	__ATTR(underwater_detect_face_threshold, 0664,
	       bt541_face_threshold_show, bt541_face_threshold_store);

static struct attribute *bt541_sysfs_attrs[] = {
	&bt541_attr_bigobject_off.attr,
	&bt541_attr_camera_waterdetect.attr,
	&bt541_attr_fw_ver.attr,
	&bt541_attr_multiorder.attr,
	&bt541_attr_pdwaterstate.attr,
	&bt541_attr_resumecount_bigdata.attr,
	&bt541_attr_short_test.attr,
	&bt541_attr_face_threshold.attr,
	NULL,
};

static const struct attribute_group bt541_sysfs_group = {
	.attrs = bt541_sysfs_attrs,
};

static int xtc_link_add(struct device *dev, const char *name)
{
	int (*fn)(struct device *, const char *) =
		symbol_get(xtc_sysfslink_register_name);
	int ret;

	if (!fn)
		return -ENOENT;
	ret = fn(dev, name);
	symbol_put(xtc_sysfslink_register_name);
	return ret;
}

static void xtc_link_del(struct device *dev, const char *name)
{
	void (*fn)(struct device *, const char *) =
		symbol_get(xtc_sysfslink_unregister);

	if (!fn)
		return;
	fn(dev, name);
	symbol_put(xtc_sysfslink_unregister);
}

static int zinitix_start(struct bt541_ts_data *bt541)
{
	int error;

	error = regulator_bulk_enable(ARRAY_SIZE(bt541->supplies),
				      bt541->supplies);
	if (error)
		return error;

	/*
	 * ND01 vendor power sequence: enable supplies, pulse reset
	 * (high 20ms, low 100ms, high), wait 200ms, then send the I2C
	 * power-on sequence.
	 */
	if (bt541->reset_gpio) {
		gpiod_direction_output_raw(bt541->reset_gpio, 1);
		msleep(20);
		gpiod_set_raw_value_cansleep(bt541->reset_gpio, 0);
		msleep(100);
		gpiod_set_raw_value_cansleep(bt541->reset_gpio, 1);
		msleep(200);
	} else {
		msleep(CHIP_ON_DELAY);
	}

	error = zinitix_send_power_on_sequence(bt541);
	if (error) {
		dev_err(&bt541->client->dev,
			"Error while sending power-on sequence: %d\n", error);
		return error;
	}

	error = zinitix_init_touch(bt541);
	if (error) {
		dev_err(&bt541->client->dev,
			"Error while configuring touch IC\n");
		return error;
	}

	if (bt541->client->irq > 0)
		enable_irq(bt541->client->irq);

	return 0;
}

static int zinitix_stop(struct bt541_ts_data *bt541)
{
	int error;

	if (bt541->client->irq > 0)
		disable_irq(bt541->client->irq);

	error = regulator_bulk_disable(ARRAY_SIZE(bt541->supplies),
				       bt541->supplies);
	msleep(70);
	return error;
}

static int zinitix_input_open(struct input_dev *dev)
{
	struct bt541_ts_data *bt541 = input_get_drvdata(dev);

	return zinitix_start(bt541);
}

static void zinitix_input_close(struct input_dev *dev)
{
	struct bt541_ts_data *bt541 = input_get_drvdata(dev);

	zinitix_stop(bt541);
}

static int zinitix_init_input_dev(struct bt541_ts_data *bt541)
{
	struct input_dev *input_dev;
	int error;
	int i;

	input_dev = devm_input_allocate_device(&bt541->client->dev);
	if (!input_dev)
		return -ENOMEM;

	input_set_drvdata(input_dev, bt541);
	bt541->input_dev = input_dev;

	/* Match the ND01 vendor input device name (live /proc/bus/input/devices). */
	input_dev->name = "sec_touchscreen";
	input_dev->phys = "input/ts";
	input_dev->id.bustype = BUS_I2C;
	input_dev->open = zinitix_input_open;
	input_dev->close = zinitix_input_close;

	if (bt541->num_keycodes) {
		input_dev->keycode = bt541->keycodes;
		input_dev->keycodemax = bt541->num_keycodes;
		input_dev->keycodesize = sizeof(bt541->keycodes[0]);
		for (i = 0; i < bt541->num_keycodes; i++)
			input_set_capability(input_dev, EV_KEY,
					     bt541->keycodes[i]);
	}

	input_set_capability(input_dev, EV_ABS, ABS_MT_POSITION_X);
	input_set_capability(input_dev, EV_ABS, ABS_MT_POSITION_Y);
	input_set_abs_params(input_dev, ABS_MT_WIDTH_MAJOR, 0, 255, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);

	touchscreen_parse_properties(input_dev, true, &bt541->prop);
	if (!bt541->prop.max_x || !bt541->prop.max_y) {
		u32 v;
		struct device_node *np = bt541->client->dev.of_node;

		if (!bt541->prop.max_x &&
		    !of_property_read_u32(np, "zinitix,x_resolution", &v))
			bt541->prop.max_x = v;
		if (!bt541->prop.max_y &&
		    !of_property_read_u32(np, "zinitix,y_resolution", &v))
			bt541->prop.max_y = v;
	}
	if (!bt541->prop.max_x || !bt541->prop.max_y) {
		dev_err(&bt541->client->dev,
			"Touchscreen-size-x and/or touchscreen-size-y not set in dts\n");
		return -EINVAL;
	}

	error = input_mt_init_slots(input_dev, MAX_SUPPORTED_FINGER_NUM,
				    INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (error)
		return error;

	error = input_register_device(input_dev);
	if (error)
		return error;

	return 0;
}

static int zinitix_other_touch_match(struct device *dev, const void *data)
{
	struct input_dev *idev = to_input_dev(dev);

	return idev->name && !strcmp(idev->name, data);
}

static bool zinitix_other_touch_present(void)
{
	static const char * const names[] = {
		"cyttsp5",
	};
	int i;

	for (i = 0; i < ARRAY_SIZE(names); i++) {
		struct device *dev;

		dev = class_find_device(&input_class, NULL, names[i],
					zinitix_other_touch_match);
		if (dev) {
			put_device(dev);
			return true;
		}
	}
	return false;
}

static int zinitix_ts_probe(struct i2c_client *client,
			    const struct i2c_device_id *id)
{
	struct bt541_ts_data *bt541;
	struct device_node *np = client->dev.of_node;
	int error;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -ENXIO;

	if (zinitix_other_touch_present()) {
		dev_info(&client->dev,
			 "another touchscreen is already registered, skipping\n");
		return -ENODEV;
	}

	bt541 = devm_kzalloc(&client->dev, sizeof(*bt541), GFP_KERNEL);
	if (!bt541)
		return -ENOMEM;

	bt541->client = client;
	i2c_set_clientdata(client, bt541);

	error = zinitix_init_regulators(bt541);
	if (error)
		return error;

	/* Optional hardware reset GPIO (legacy zinitix,reset-gpio). */
	bt541->reset_gpio = devm_gpiod_get_optional(&client->dev, "reset",
						    GPIOD_ASIS);
	if (IS_ERR(bt541->reset_gpio))
		bt541->reset_gpio = NULL;
	if (!bt541->reset_gpio && np) {
		bt541->reset_gpio = devm_gpiod_get_from_of_node(&client->dev,
					np, "zinitix,reset-gpio", 0,
					GPIOD_ASIS, "zinitix-reset");
		if (IS_ERR(bt541->reset_gpio))
			bt541->reset_gpio = NULL;
	}

	error = devm_request_threaded_irq(&client->dev, client->irq,
					  NULL, zinitix_ts_irq_handler,
					  IRQF_ONESHOT,
					  client->name, bt541);
	if (error) {
		dev_err(&client->dev, "Failed to request IRQ: %d\n", error);
		return error;
	}
	if (client->irq > 0)
		disable_irq(client->irq);

	if (device_property_present(&client->dev, "linux,keycodes")) {
		bt541->num_keycodes = device_property_count_u32(&client->dev,
								"linux,keycodes");
		if (bt541->num_keycodes < 0)
			return bt541->num_keycodes;
		if (bt541->num_keycodes > ARRAY_SIZE(bt541->keycodes))
			return -EINVAL;
		error = device_property_read_u32_array(&client->dev,
						       "linux,keycodes",
						       bt541->keycodes,
						       bt541->num_keycodes);
		if (error)
			return error;
	}

	error = zinitix_init_input_dev(bt541);
	if (error)
		return error;

	error = sysfs_create_group(&bt541->input_dev->dev.kobj,
				   &bt541_sysfs_group);
	if (error) {
		dev_err(&client->dev, "Failed to create sysfs group: %d\n", error);
		return error;
	}

	error = device_property_read_u32(&client->dev, "zinitix,mode",
					 &bt541->zinitix_mode);
	if (error < 0)
		bt541->zinitix_mode = DEFAULT_TOUCH_POINT_MODE;
	if (bt541->zinitix_mode != 2) {
		dev_err(&client->dev, "malformed zinitix,mode (%d)\n",
			bt541->zinitix_mode);
		return -EINVAL;
	}

	if (!xtc_link_add(&bt541->input_dev->dev, "tp"))
		bt541->xtc_link = true;

	dev_info(&client->dev, "bt541 touchscreen probed\n");
	return 0;
}

static int zinitix_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct bt541_ts_data *bt541 = i2c_get_clientdata(client);

	mutex_lock(&bt541->input_dev->mutex);
	if (bt541->input_dev->users)
		zinitix_stop(bt541);
	mutex_unlock(&bt541->input_dev->mutex);
	return 0;
}

static int zinitix_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct bt541_ts_data *bt541 = i2c_get_clientdata(client);
	int error = 0;

	mutex_lock(&bt541->input_dev->mutex);
	if (bt541->input_dev->users) {
		error = zinitix_start(bt541);
		if (!error)
			bt541->resume_count++;
	}
	mutex_unlock(&bt541->input_dev->mutex);
	return error;
}

static const struct dev_pm_ops zinitix_pm_ops = {
	.suspend = zinitix_suspend,
	.resume = zinitix_resume,
};

static const struct i2c_device_id zinitix_ts_id[] = {
	{ "bt541", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, zinitix_ts_id);

static const struct of_device_id zinitix_of_match[] = {
	{ .compatible = "zinitix,bt541" },
	{ .compatible = "zinitix,bt541_ts_device" },
	{ .compatible = "zinitix,bt532" },
	{ }
};
MODULE_DEVICE_TABLE(of, zinitix_of_match);

static int zinitix_ts_remove(struct i2c_client *client)
{
	struct bt541_ts_data *bt541 = i2c_get_clientdata(client);

	if (bt541->xtc_link) {
		xtc_link_del(&bt541->input_dev->dev, "tp");
		bt541->xtc_link = false;
	}
	sysfs_remove_group(&bt541->input_dev->dev.kobj, &bt541_sysfs_group);
	return 0;
}

static struct i2c_driver zinitix_ts_driver = {
	.probe = zinitix_ts_probe,
	.remove = zinitix_ts_remove,
	.driver = {
		.name = "zinitix-bt541",
		.pm = &zinitix_pm_ops,
		.of_match_table = of_match_ptr(zinitix_of_match),
	},
	.id_table = zinitix_ts_id,
};
module_i2c_driver(zinitix_ts_driver);

MODULE_DESCRIPTION("Zinitix BT541 touchscreen driver (clean portable port)");
MODULE_LICENSE("GPL v2");
