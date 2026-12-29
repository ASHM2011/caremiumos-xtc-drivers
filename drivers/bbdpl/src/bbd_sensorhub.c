// SPDX-License-Identifier: GPL-2.0
/*
 * XTC ND01 BBD sensorhub / MODULE packet multiplexer port.
 *
 * Protocol and ABI reconstructed from the ND01 4.9 kernel BBD driver
 * (drivers/misc/sensorhub/bbd) and validated against the live device:
 *   - /dev/bbd_send              raw length-prefixed BBD TX frames
 *   - /dev/MODULE_{GPS,SEN,SPH,SMT,TES,UTI,FPD}
 *                                  chunked 0xAA-framed TX / packet RX
 *   - 26 EV_MSC input devices     sensor reports (Bbd *_ Sensor)
 *   - per-sensor sysfs            enable / polling_rate
 *   - ASIC HSI transport parser   stream framing, CRC, 0x21 channel
 *
 * The code is a clean-room rewrite from the decompiled vendor driver and
 * the public Broadcom BBD core; no vendor source was copied.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/input.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/sysfs.h>
#include <linux/string.h>
#include <linux/debugfs.h>
#include <linux/timekeeping.h>

#include "bbd.h"
#include "bbd_crc_table.h"

extern int xtc_sysfslink_register_name(struct device *dev,
					      const char *name);
extern void xtc_sysfslink_unregister(struct device *dev,
					     const char *name);

#define XTC_BBD_SENSOR_COUNT	26
#define XTC_BBD_MODULE_BUF_SIZE	0x10001
#define XTC_BBD_MODULE_CHUNK	0x2fb
#define XTC_BBD_HDR_LEN		8
#define XTC_BBD_FRAME_OVERHEAD	12
#define XTC_BBD_FRAME_TRAILER	0xEEEE

struct xtc_bbd_sensor_desc {
	const char *name;
	const char *input_name;
	bool has_polling_rate;
};

static const struct xtc_bbd_sensor_desc xtc_sensor_desc[XTC_BBD_SENSOR_COUNT] = {
	{ "accel", "Bbd Accelerometer Sensor", true },
	{ "gyro", "Bbd Gyroscope Sensor", true },
	{ "heart_rate", "Bbd Heart_rate Sensor", false },
	{ "temp_other", "Bbd Temp_other Sensor", false },
	{ "spo2", "Bbd Spo2 Sensor", false },
	{ "wear_status", "Bbd Wear_status Sensor", false },
	{ "ppg", "Bbd Ppg Sensor", false },
	{ "step_counter", "Bbd Step_counter Sensor", false },
	{ "motion_state", "Bbd Motion_state Sensor", false },
	{ "hand_wakeup", "Bbd Hand_wakeup Sensor", false },
	{ "start_stop", "Bbd Start_stop Sensor", true },
	{ "calorie", "Bbd Calorie Sensor", false },
	{ "exercise_duration", "Bbd Exercise_duration Sensor", false },
	{ "motion_notify", "Bbd Motion_notify Sensor", false },
	{ "high_cbt_notify", "Bbd High_cbt_notify Sensor", false },
	{ "rest_hr_notify", "Bbd Rest_hr_notify Sensor", false },
	{ "rri", "Bbd Rri Sensor", false },
	{ "modem_motion_detect", "Bbd Modem_motion_detect Sensor", false },
	{ "magn", "Bbd Magn Sensor", true },
	{ "emotion", "Bbd Emotion Sensor", false },
	{ "bad_wear_notify", "Bbd Bad_wear_notify Sensor", false },
	{ "pressure", "Bbd Pressure Sensor", false },
	{ "orientation", "Bbd Orientation Sensor", false },
	{ "rotation_vector", "Bbd Rotation Vector Sensor", false },
	{ "body_ambient_temp", "Bbd Body Ambient Temp Sensor", false },
	{ "pressure_temp", "Bbd Pressure Temp Sensor", false },
};

struct xtc_bbd_sensor {
	const struct xtc_bbd_sensor_desc *desc;
	u8 id;
	bool enabled;
	u32 interval;
	u32 polling_rate;
	struct input_dev *idev;
	struct attribute_group group;
	bool xtc_link;
};

struct xtc_bbd_module {
	struct mutex lock;
	wait_queue_head_t poll_wait;
	u8 *buf;
	size_t write_pos;
	size_t read_pos;
	bool busy;
	bool ready;
};

static struct xtc_bbd_sensor xtc_sensors[XTC_BBD_SENSOR_COUNT];
static struct xtc_bbd_module xtc_modules[XTC_BBD_MODULE_NUM];
static DEFINE_MUTEX(xtc_bbd_write_lock);
static DEFINE_MUTEX(xtc_bbd_sensor_lock);

/* Per-sensor configuration, mirroring the vendor reboot_scontrol table. */
static u32 xtc_sensor_cfg[XTC_BBD_SENSOR_COUNT][3];
static u8 xtc_wakeup_inf[0x53];
static bool xtc_mcu_ready;
static int xtc_boot_count;
static int xtc_mcu_crash_index;
static bool xtc_mcu_eis_log;
static int xtc_ppg_error_count;

/* Fragment reassembly for multi-frame 0xAA BBD packets. */
static u8 *xtc_frag_buf;
static size_t xtc_frag_len;
static size_t xtc_frag_cap;

/* ASIC HSI stream parser state (ND01 transport layer). */
static u8 xtc_rx_msg[0x810];
static u8 xtc_raw_buf[0x1020];
static u16 xtc_rx_len;
static u16 xtc_raw_len;
static int xtc_parser_state;

static inline u16 xtc_rd_le16(const u8 *p)
{
	return (u16)p[0] | ((u16)p[1] << 8);
}

static inline u32 xtc_rd_le32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) |
	       ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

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

static struct xtc_bbd_sensor *xtc_sensor_from_dev(struct device *dev)
{
	if (!dev)
		return NULL;
	return dev_get_drvdata(dev);
}

static int xtc_bbd_send_packet_to_mcu(const u8 *data, size_t len,
				      u8 cmd, u8 subcmd)
{
	u8 frame[512];
	u16 total;
	u16 inner;

	if (len > 255 || len + 21 > sizeof(frame))
		return -EINVAL;

	total = (u16)(len + 0x13);
	inner = (u16)(len + 4);

	frame[0] = total & 0xff;
	frame[1] = total >> 8;
	frame[2] = 0xaa;
	frame[3] = 0x01;
	frame[4] = 0x01;
	frame[5] = 0xfe;
	frame[6] = 0x10;
	frame[7] = subcmd;
	frame[8] = 0x01;
	frame[9] = 0x00;
	frame[10] = 0x00;
	frame[11] = inner & 0xff;
	frame[12] = inner >> 8;
	frame[13] = cmd;
	frame[14] = (u8)len;
	frame[15] = 0x01;
	frame[16] = 0x00;
	memcpy(frame + 17, data, len);
	frame[17 + len] = 0x00;
	frame[18 + len] = 0x00;
	frame[19 + len] = 0xee;
	frame[20 + len] = 0xee;

	return bbd_on_read(BBD_MINOR_SENSOR, frame, len + 21);
}

ssize_t bbd_send_packet(unsigned char *buf, size_t size)
{
	u8 *frame;

	if (size > 4096)
		return -EINVAL;
	frame = kmalloc(size + 2, GFP_KERNEL);
	if (!frame)
		return -ENOMEM;
	frame[0] = size & 0xff;
	frame[1] = (size >> 8) & 0xff;
	memcpy(frame + 2, buf, size);
	bbd_on_read(BBD_MINOR_SENSOR, frame, size + 2);
	kfree(frame);
	return size;
}

ssize_t bbd_send_write(struct file *filp, const char __user *user_buf,
		       size_t size, loff_t *ppos)
{
	u8 *buf;
	ssize_t ret;

	if (size > 1022)
		return -EINVAL;
	buf = kmalloc(size ? size : 1, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;
	if (copy_from_user(buf, user_buf, size)) {
		kfree(buf);
		return -EFAULT;
	}
	ret = bbd_send_packet(buf, size);
	kfree(buf);
	return ret < 0 ? ret : (ssize_t)size;
}

static void xtc_sensor_send_cfg(struct xtc_bbd_sensor *sensor, u8 cmd)
{
	u8 cfg[12];
	u32 id = sensor->id;
	u32 enabled = sensor->enabled ? 1 : 0;
	u32 rate = sensor->polling_rate;

	memcpy(cfg + 0, &id, 4);
	memcpy(cfg + 4, &enabled, 4);
	memcpy(cfg + 8, &rate, 4);
	xtc_sensor_cfg[sensor->id][0] = id;
	xtc_sensor_cfg[sensor->id][1] = enabled;
	xtc_sensor_cfg[sensor->id][2] = rate;
	xtc_bbd_send_packet_to_mcu(cfg, sizeof(cfg), cmd, 2);
}

static ssize_t xtc_sensor_enable_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct xtc_bbd_sensor *sensor = xtc_sensor_from_dev(dev);

	if (!sensor)
		return -ENODEV;
	return scnprintf(buf, PAGE_SIZE, "%d\n", sensor->enabled ? 1 : 0);
}

static ssize_t xtc_sensor_enable_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct xtc_bbd_sensor *sensor = xtc_sensor_from_dev(dev);
	unsigned long val;

	if (!sensor)
		return -ENODEV;
	if (kstrtoul(buf, 10, &val))
		return -EINVAL;
	val = val ? 1 : 0;

	mutex_lock(&xtc_bbd_sensor_lock);
	if ((bool)val != sensor->enabled) {
		sensor->enabled = (bool)val;
		xtc_sensor_send_cfg(sensor, 1);
	}
	mutex_unlock(&xtc_bbd_sensor_lock);
	return count;
}

static ssize_t xtc_sensor_polling_rate_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct xtc_bbd_sensor *sensor = xtc_sensor_from_dev(dev);

	if (!sensor)
		return -ENODEV;
	return scnprintf(buf, PAGE_SIZE, "%u\n", sensor->polling_rate);
}

static ssize_t xtc_sensor_polling_rate_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct xtc_bbd_sensor *sensor = xtc_sensor_from_dev(dev);
	unsigned int rate;

	if (!sensor)
		return -ENODEV;
	if (kstrtouint(buf, 10, &rate))
		return -EINVAL;

	mutex_lock(&xtc_bbd_sensor_lock);
	sensor->polling_rate = rate;
	sensor->interval = rate ? (1000 / rate) : 0;
	xtc_sensor_send_cfg(sensor, 2);
	mutex_unlock(&xtc_bbd_sensor_lock);
	return count;
}

static struct device_attribute xtc_dev_attr_enable =
	__ATTR(enable, 0664, xtc_sensor_enable_show, xtc_sensor_enable_store);
static struct device_attribute xtc_dev_attr_polling_rate =
	__ATTR(polling_rate, 0664, xtc_sensor_polling_rate_show,
	       xtc_sensor_polling_rate_store);

static struct attribute *xtc_sensor_attrs_enable[] = {
	&xtc_dev_attr_enable.attr,
	NULL,
};

static struct attribute *xtc_sensor_attrs_enable_rate[] = {
	&xtc_dev_attr_enable.attr,
	&xtc_dev_attr_polling_rate.attr,
	NULL,
};

static void xtc_process_sensor_data(const u8 *data, size_t len, u8 sensor_id)
{
	struct xtc_bbd_sensor *sensor;
	struct input_dev *idev;
	u8 tmp[0xad];
	u32 count;
	u32 i;

	if (sensor_id >= XTC_BBD_SENSOR_COUNT)
		return;
	sensor = &xtc_sensors[sensor_id];
	idev = sensor->idev;
	if (!idev)
		return;

	memset(tmp, 0, sizeof(tmp));
	memcpy(tmp, data, min_t(size_t, len, sizeof(tmp)));

	count = xtc_rd_le32(tmp + 0x44);
	if (count > 16)
		count = 16;

	if (sensor_id == 1 && xtc_mcu_eis_log)
		pr_debug("BBD: EIS log gyro count=%u t=%u x=%d\n",
			 count, xtc_rd_le32(tmp + 0x64),
			 (s32)xtc_rd_le32(tmp + 0x60));

	input_event(idev, EV_MSC, 1, count);
	for (i = 0; i < count; i++)
		input_event(idev, EV_MSC, 0, xtc_rd_le32(tmp + 4 + i * 4));
	input_event(idev, EV_MSC, 3, tmp[0x68]);
	input_event(idev, EV_MSC, 4, xtc_rd_le32(tmp + 0x64));
	input_event(idev, EV_MSC, 7, xtc_rd_le32(tmp + 0x60));
	input_event(idev, EV_SYN, SYN_REPORT, 0);
}

static void xtc_process_sensor_data_package(const u8 *data, size_t len)
{
	size_t pos = 0;

	while (pos + 4 <= len) {
		u8 sensor_id = data[pos];
		u8 mult = data[pos + 1];
		u32 size = xtc_rd_le16(data + pos + 2);

		if (mult)
			size *= mult;
		pos += 4;
		if (size > len - pos)
			break;
		xtc_process_sensor_data(data + pos, size, sensor_id);
		pos += size;
	}
}

static void xtc_process_boot_data(const u8 *data, size_t len)
{
	int i;

	if (len < 1 || data[0] != 1)
		return;
	xtc_boot_count++;
	if (xtc_boot_count < 2) {
		pr_info("BBD: sensor MCU first boot\n");
		return;
	}

	xtc_mcu_crash_index++;
	pr_warn("BBD: sensor MCU reboot #%d, restoring sensor config\n",
		xtc_boot_count - 1);
	for (i = 0; i < XTC_BBD_SENSOR_COUNT; i++) {
		u32 cfg[3];

		if (xtc_sensor_cfg[i][1] != 1)
			continue;
		memcpy(cfg, xtc_sensor_cfg[i], sizeof(cfg));
		xtc_bbd_send_packet_to_mcu((const u8 *)cfg, sizeof(cfg), 2, 2);
		xtc_bbd_send_packet_to_mcu((const u8 *)cfg, sizeof(cfg), 1, 2);
	}
}

static void xtc_process_mcu_wakeup_data(const u8 *data, size_t len)
{
	if (len != sizeof(xtc_wakeup_inf))
		return;
	memcpy(xtc_wakeup_inf, data, len);
}

static void xtc_process_ppg_error_data(const u8 *data, size_t len)
{
	if (len >= 1 && data[0] == 1)
		xtc_ppg_error_count++;
}

static int xtc_bbd_module_queue(u8 dev_index, const u8 *data, size_t len)
{
	struct xtc_bbd_module *mod;
	int idx = dev_index - 1;

	if (dev_index < 1 || dev_index > XTC_BBD_MODULE_NUM)
		return -EINVAL;
	mod = &xtc_modules[idx];

	mutex_lock(&mod->lock);
	if (!mod->buf) {
		mod->buf = kzalloc(XTC_BBD_MODULE_BUF_SIZE, GFP_KERNEL);
		if (!mod->buf) {
			mutex_unlock(&mod->lock);
			return -ENOMEM;
		}
		mod->read_pos = 0;
		mod->write_pos = 0;
	}
	if (mod->write_pos + len > XTC_BBD_MODULE_BUF_SIZE) {
		pr_warn("BBD: MODULE%d RX buffer full, drop %zu bytes\n",
			dev_index, len);
	} else {
		memcpy(mod->buf + mod->write_pos, data, len);
		mod->write_pos += len;
		mod->ready = true;
		wake_up_interruptible(&mod->poll_wait);
	}
	mutex_unlock(&mod->lock);
	return 0;
}

static int xtc_dispatch_package(const u8 *data, size_t len)
{
	u16 payload_len;
	u16 trailer;

	if (len < XTC_BBD_FRAME_OVERHEAD || data[0] != 0xfe)
		return -EINVAL;
	payload_len = xtc_rd_le16(data + 6);
	if ((size_t)payload_len + XTC_BBD_FRAME_OVERHEAD > len)
		return -EINVAL;
	trailer = xtc_rd_le16(data + payload_len + 10);
	if (trailer != XTC_BBD_FRAME_TRAILER)
		return -EINVAL;

	if (data[1] != 0x11) {
		/* Raw packet routed to /dev/MODULE_<data[2]-1> */
		if (data[2] < 1 || data[2] > XTC_BBD_MODULE_NUM)
			return -EINVAL;
		return xtc_bbd_module_queue(data[2], data,
					    payload_len + XTC_BBD_FRAME_OVERHEAD);
	}

	switch (data[2]) {
	case 2:
		xtc_process_sensor_data_package(data + 8, payload_len);
		break;
	case 5:
		/* GNNSS work-time bigdata records: accepted, not logged here. */
		break;
	case 6: {
		size_t pos = 0;

		while (pos + 4 <= payload_len) {
			u8 subtype = data[8 + pos];
			u8 mult = data[9 + pos];
			u32 size = xtc_rd_le16(data + 10 + pos);
			const u8 *body;

			if (mult)
				size *= mult;
			if (size > payload_len - pos - 4)
				break;
			body = data + 12 + pos;
			switch (subtype) {
			case 0x01:
				/* pressure measurement data */
				break;
			case 0x10:
				/* MCU log lines */
				break;
			case 0x12:
				xtc_process_mcu_wakeup_data(body, size);
				break;
			case 0x15:
				xtc_mcu_ready = true;
				xtc_process_boot_data(body, size);
				break;
			case 0x18:
				xtc_process_ppg_error_data(body, size);
				break;
			case 0x20:
				/* MCU bigdata block */
				break;
			default:
				break;
			}
			pos += size + 4;
		}
		break;
	}
	case 7:
		/* MCU requests current power level; no sensor action needed. */
		break;
	default:
		pr_debug("BBD: unknown sensorhub package type %u\n", data[2]);
		break;
	}
	return 0;
}

ssize_t bbd_sensor_write(const char *buf, size_t size)
{
	const u8 *p = (const u8 *)buf;
	u8 total_frames;
	u8 frame_idx;

	if (size < 3 || p[0] != 0xaa) {
		pr_debug("BBD: frame check magic error\n");
		return -EINVAL;
	}
	total_frames = p[1];
	frame_idx = p[2];
	if (total_frames == 0 || frame_idx == 0 || frame_idx > total_frames)
		return -EINVAL;
	if (total_frames == 1) {
		xtc_dispatch_package(p + 3, size - 3);
		return size;
	}

	if (frame_idx == 1)
		xtc_frag_len = 0;
	if (xtc_frag_len + size - 3 > xtc_frag_cap) {
		size_t new_cap = max_t(size_t, 4096, xtc_frag_len + size - 3);
		u8 *new_buf = kzalloc(new_cap, GFP_ATOMIC);

		if (!new_buf) {
			xtc_frag_len = 0;
			return -ENOMEM;
		}
		if (xtc_frag_buf && xtc_frag_len)
			memcpy(new_buf, xtc_frag_buf, xtc_frag_len);
		kfree(xtc_frag_buf);
		xtc_frag_buf = new_buf;
		xtc_frag_cap = new_cap;
	}
	memcpy(xtc_frag_buf + xtc_frag_len, p + 3, size - 3);
	xtc_frag_len += size - 3;
	if (frame_idx == total_frames) {
		xtc_dispatch_package(xtc_frag_buf, xtc_frag_len);
		xtc_frag_len = 0;
	}
	return size;
}

static int xtc_bbd_module_open(struct inode *inode, struct file *filp)
{
	unsigned int minor = iminor(inode);
	struct xtc_bbd_module *mod;

	if (minor >= XTC_BBD_MODULE_NUM)
		return -ENODEV;
	mod = &xtc_modules[minor];
	mutex_lock(&mod->lock);
	if (mod->busy) {
		mutex_unlock(&mod->lock);
		return -EBUSY;
	}
	mod->busy = true;
	mutex_unlock(&mod->lock);
	return 0;
}

static int xtc_bbd_module_release(struct inode *inode, struct file *filp)
{
	unsigned int minor = iminor(inode);
	struct xtc_bbd_module *mod;

	if (minor >= XTC_BBD_MODULE_NUM)
		return 0;
	mod = &xtc_modules[minor];
	mod->busy = false;
	return 0;
}

static ssize_t xtc_bbd_module_read(struct file *filp, char __user *buf,
				   size_t size, loff_t *ppos)
{
	unsigned int minor = iminor(filp->f_path.dentry->d_inode);
	struct xtc_bbd_module *mod;
	size_t pkt_len;
	int ret = 0;

	if (minor >= XTC_BBD_MODULE_NUM)
		return -ENODEV;
	mod = &xtc_modules[minor];

	mutex_lock(&mod->lock);
	if (!mod->ready || !mod->buf ||
	    mod->read_pos + XTC_BBD_FRAME_OVERHEAD > mod->write_pos) {
		ret = 0;
		goto out;
	}
	pkt_len = (size_t)xtc_rd_le16(mod->buf + mod->read_pos + 6) +
		  XTC_BBD_FRAME_OVERHEAD;
	if (pkt_len > mod->write_pos - mod->read_pos) {
		ret = 0;
		goto out;
	}
	if (size < pkt_len) {
		ret = -EINVAL;
		goto out;
	}
	if (copy_to_user(buf, mod->buf + mod->read_pos, pkt_len)) {
		ret = -EFAULT;
		goto out;
	}
	mod->read_pos += pkt_len;
	ret = (int)pkt_len;
	if (mod->read_pos >= mod->write_pos) {
		mod->ready = false;
		mod->read_pos = 0;
		mod->write_pos = 0;
	}
out:
	mutex_unlock(&mod->lock);
	return ret;
}

static ssize_t xtc_bbd_module_write(struct file *filp,
				    const char __user *user_buf,
				    size_t size, loff_t *ppos)
{
	unsigned int minor = iminor(filp->f_path.dentry->d_inode);
	u8 frame[5 + XTC_BBD_MODULE_CHUNK];
	size_t offset = 0;
	unsigned int total_frames;
	unsigned int frame_idx = 1;
	size_t remaining = size;

	if (minor >= XTC_BBD_MODULE_NUM)
		return -ENODEV;
	if (size == 0)
		return 0;
	total_frames = (size + XTC_BBD_MODULE_CHUNK - 1) /
		       XTC_BBD_MODULE_CHUNK;
	if (total_frames > 255)
		return -EINVAL;

	mutex_lock(&xtc_bbd_write_lock);
	while (remaining) {
		size_t chunk = min_t(size_t, remaining, XTC_BBD_MODULE_CHUNK);
		u16 hdr_len = (u16)(chunk + 3);

		frame[0] = hdr_len & 0xff;
		frame[1] = hdr_len >> 8;
		frame[2] = 0xaa;
		frame[3] = (u8)total_frames;
		frame[4] = (u8)frame_idx;
		if (copy_from_user(frame + 5, user_buf + offset, chunk)) {
			mutex_unlock(&xtc_bbd_write_lock);
			return -EFAULT;
		}
		bbd_on_read(BBD_MINOR_SENSOR, frame, chunk + 5);
		offset += chunk;
		remaining -= chunk;
		frame_idx++;
	}
	mutex_unlock(&xtc_bbd_write_lock);
	return size;
}

static unsigned int xtc_bbd_module_poll(struct file *filp,
					poll_table *wait)
{
	unsigned int minor = iminor(filp->f_path.dentry->d_inode);
	struct xtc_bbd_module *mod;

	if (minor >= XTC_BBD_MODULE_NUM)
		return POLLNVAL;
	mod = &xtc_modules[minor];
	poll_wait(filp, &mod->poll_wait, wait);
	if (READ_ONCE(mod->ready))
		return POLLIN | POLLRDNORM;
	return 0;
}

const struct file_operations bbd_module_fops = {
	.owner = THIS_MODULE,
	.open = xtc_bbd_module_open,
	.release = xtc_bbd_module_release,
	.read = xtc_bbd_module_read,
	.write = xtc_bbd_module_write,
	.poll = xtc_bbd_module_poll,
};

static int xtc_bbd_parse_frame(void *priv)
{
	u8 crc = 0;
	u16 lenfield;
	u16 ext;
	u16 pos;
	u16 remaining;
	const u8 *payload;
	u16 payload_len;
	u16 rpos = 0;
	int sensor_records = 0;
	int i;

	if (xtc_rx_len <= 3)
		return -EINVAL;
	for (i = 1; i <= xtc_rx_len - 2; i++)
		crc = xtc_bbd_crc_table[crc ^ xtc_rx_msg[i]];
	crc = (u8)((crc >> 4) | (crc << 4));
	if (crc != xtc_rx_msg[xtc_rx_len - 1])
		return -EBADMSG;

	lenfield = xtc_rx_msg[1];
	ext = xtc_rx_msg[2];
	pos = 3;
	remaining = xtc_rx_len - 4;

	if (ext) {
		u16 mask = ext;
		unsigned int bit = 0;

		while (mask && bit < 16) {
			u16 flag = (u16)(1u << bit);

			if (!(mask & flag)) {
				bit++;
				continue;
			}
			if (!remaining)
				return -EINVAL;
			{
				u8 val = xtc_rx_msg[pos++];

				remaining--;
				if (flag == 0x40)
					lenfield |= (u16)val << 8;
				else if (flag == 0x80)
					mask |= (u16)val << 8;
			}
			bit++;
		}
	}
	if (lenfield != remaining)
		return -EINVAL;
	payload = xtc_rx_msg + pos;
	payload_len = remaining;

	while (rpos < payload_len) {
		u16 channel;
		u16 rec_len;
		u8 b0, b1;

		b0 = payload[rpos++];
		if (b0 & 0x80) {
			if (rpos >= payload_len)
				break;
			channel = ((u16)(b0 & 0x7f) << 8) | payload[rpos++];
		} else {
			channel = b0;
		}
		if (rpos >= payload_len)
			break;
		b1 = payload[rpos++];
		if (b1 & 0x80) {
			if (rpos >= payload_len)
				break;
			rec_len = ((u16)(b1 & 0x7f) << 8) | payload[rpos++];
		} else {
			rec_len = b1;
		}
		if (rec_len > payload_len - rpos)
			break;
		if (channel == 0x21 && rec_len >= 2) {
			u16 sub_len = xtc_rd_le16(payload + rpos);

			if (sub_len <= rec_len - 2)
				bbd_sensor_write((const char *)(payload + rpos + 2),
						 sub_len);
			sensor_records++;
		}
		rpos += rec_len;
	}

	if (!sensor_records)
		bcm_on_packet_received(priv, xtc_raw_buf, xtc_raw_len);
	return 0;
}

void xtc_bbd_parse_asic_data(unsigned char *data, unsigned short len,
			     void *priv)
{
	unsigned int i;

	for (i = 0; i < len; i++) {
		u8 b = data[i];

		if (xtc_raw_len < sizeof(xtc_raw_buf))
			xtc_raw_buf[xtc_raw_len++] = b;

		if ((b & 0xfd) == 0x11)
			continue;

		switch (xtc_parser_state) {
		case 0:
			if (b == 0xb0)
				xtc_parser_state = 1;
			break;
		case 1:
			if (b == 0x00) {
				xtc_parser_state = 2;
				xtc_rx_len = 0;
			} else if (b != 0xb0) {
				xtc_parser_state = 0;
			}
			break;
		case 2:
			if (b == 0xb0) {
				xtc_parser_state = 3;
			} else if (xtc_rx_len < 0x80d) {
				xtc_rx_msg[xtc_rx_len++] = b;
			} else {
				xtc_parser_state = 0;
			}
			break;
		case 3:
			if (b == 0x01) {
				xtc_bbd_parse_frame(priv);
				xtc_parser_state = 0;
				xtc_rx_len = 0;
				xtc_raw_len = 0;
			} else if (b == 0x03) {
				if (xtc_rx_len < 0x80d) {
					xtc_rx_msg[xtc_rx_len++] = 0xb0;
					xtc_parser_state = 2;
				} else {
					xtc_parser_state = 0;
				}
			} else if (b == 0x04) {
				if (xtc_rx_len < 0x80d) {
					xtc_rx_msg[xtc_rx_len++] = 0x11;
					xtc_parser_state = 2;
				} else {
					xtc_parser_state = 0;
				}
			} else if (b == 0x05) {
				if (xtc_rx_len < 0x80d) {
					xtc_rx_msg[xtc_rx_len++] = 0x13;
					xtc_parser_state = 2;
				} else {
					xtc_parser_state = 0;
				}
			} else if (b == 0x00) {
				xtc_parser_state = 2;
				xtc_rx_len = 0;
				xtc_raw_len = 0;
			} else if (b == 0xb0) {
				xtc_parser_state = 1;
			} else {
				xtc_parser_state = 0;
			}
			break;
		default:
			xtc_parser_state = 0;
			break;
		}
	}
}

static int xtc_bbd_attr_mode_ctrl;
static int xtc_bbd_attr_last_mode_ctrl;
static int xtc_bbd_attr_gps_test_flag;
static int xtc_bbd_attr_eis_control = 0x1e;
static int xtc_bbd_attr_ois_control = 0x32;
static int xtc_bbd_attr_ois_gain_x = 0x32;
static int xtc_bbd_attr_ois_gain_y = 0x32;
static int xtc_bbd_attr_wifi_scan;
static int xtc_bbd_attr_wifi_fw;
static int xtc_bbd_attr_log_switch;
static int xtc_bbd_attr_pressure_flag;
static char xtc_bbd_attr_xy_ois_gain[128];
static struct kobject *xtc_bbd_kobj;

static ssize_t xtc_bbd_attr_bbd_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	char tmp[256];
	size_t n = min_t(size_t, count, sizeof(tmp) - 1);

	memcpy(tmp, buf, n);
	tmp[n] = '\0';
	bbd_control(tmp, strlen(tmp) + 1);
	return count;
}

static ssize_t xtc_bbd_attr_pl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t xtc_bbd_attr_camera_mode_ctrl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_mode_ctrl);
}

static ssize_t xtc_bbd_attr_camera_mode_ctrl_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int mode, old = xtc_bbd_attr_last_mode_ctrl;
	u32 val;

	if (kstrtoint(buf, 10, &mode))
		return -EINVAL;
	xtc_bbd_attr_mode_ctrl = mode;
	if (mode == 0) {
		if (old == 1) {
			xtc_bbd_attr_eis_control = 0;
			val = 0;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 6, 2);
		} else if (old == 2) {
			xtc_bbd_attr_ois_control = 0;
			val = 0;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 5, 2);
		}
	} else if (mode == 1) {
		if (old == 0) {
			xtc_bbd_attr_eis_control = 1;
			val = 1;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 6, 2);
		} else if (old == 2) {
			xtc_bbd_attr_ois_control = 0;
			val = 0;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 5, 2);
			xtc_bbd_attr_eis_control = 1;
			val = 1;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 6, 2);
		}
	} else if (mode == 2) {
		if (old == 0) {
			xtc_bbd_attr_ois_control = 1;
			val = 1;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 5, 2);
		} else if (old == 1) {
			xtc_bbd_attr_eis_control = 0;
			val = 0;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 6, 2);
			xtc_bbd_attr_ois_control = 1;
			val = 1;
			xtc_bbd_send_packet_to_mcu((u8 *)&val, 4, 5, 2);
		}
	}
	xtc_bbd_attr_last_mode_ctrl = mode;
	return count;
}

static ssize_t xtc_bbd_attr_gps_test_config_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_gps_test_flag);
}

static ssize_t xtc_bbd_attr_gps_test_config_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u8 cmd;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	xtc_bbd_attr_gps_test_flag = val;
	cmd = (u8)val;
	xtc_bbd_send_packet_to_mcu(&cmd, 1, 0x17, 7);
	return count;
}

static ssize_t xtc_bbd_attr_eis_ctrl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	/* Vendor read resets EIS control to its default value. */
	xtc_bbd_attr_eis_control = 0x1e;
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_eis_control);
}

static ssize_t xtc_bbd_attr_eis_ctrl_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u32 v;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	xtc_bbd_attr_eis_control = val;
	if (val == 8)
		xtc_mcu_eis_log = true;
	else {
		v = val;
		xtc_bbd_send_packet_to_mcu((u8 *)&v, 4, 6, 2);
	}
	return count;
}

static ssize_t xtc_bbd_attr_ois_ctrl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	/* Vendor read resets OIS control to its default value. */
	xtc_bbd_attr_ois_control = 0x32;
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_ois_control);
}

static ssize_t xtc_bbd_attr_ois_ctrl_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u32 v;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	xtc_bbd_attr_ois_control = val;
	v = val;
	xtc_bbd_send_packet_to_mcu((u8 *)&v, 4, 5, 2);
	return count;
}

static ssize_t xtc_bbd_attr_ois_gain_x_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	xtc_bbd_attr_ois_gain_x = 0x32;
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_ois_gain_x);
}

static ssize_t xtc_bbd_attr_ois_gain_x_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u32 v;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	xtc_bbd_attr_ois_gain_x = val;
	if (val >= 0x14 && val < 0xc9) {
		v = val;
		xtc_bbd_send_packet_to_mcu((u8 *)&v, 4, 4, 2);
	}
	return count;
}

static ssize_t xtc_bbd_attr_ois_gain_y_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	xtc_bbd_attr_ois_gain_y = 0x32;
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_ois_gain_y);
}

static ssize_t xtc_bbd_attr_ois_gain_y_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u32 v;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	xtc_bbd_attr_ois_gain_y = val;
	if (val >= 0x14 && val < 0xc9) {
		v = val;
		xtc_bbd_send_packet_to_mcu((u8 *)&v, 4, 8, 2);
	}
	return count;
}

static ssize_t xtc_bbd_attr_mcu_xy_ois_gain_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%s\n", xtc_bbd_attr_xy_ois_gain);
}

static ssize_t xtc_bbd_attr_mcu_xy_ois_gain_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	size_t n = min_t(size_t, count, sizeof(xtc_bbd_attr_xy_ois_gain) - 1);

	memcpy(xtc_bbd_attr_xy_ois_gain, buf, n);
	xtc_bbd_attr_xy_ois_gain[n] = '\0';
	xtc_bbd_send_packet_to_mcu((const u8 *)buf, n & 0xff, 7, 2);
	return count;
}

static ssize_t xtc_bbd_attr_mcu_log_switch_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_log_switch);
}

static ssize_t xtc_bbd_attr_mcu_log_switch_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	xtc_bbd_attr_log_switch = val ? 1 : 0;
	return count;
}

static ssize_t xtc_bbd_attr_mcu_wakeup_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	memcpy(buf, xtc_wakeup_inf, sizeof(xtc_wakeup_inf));
	return sizeof(xtc_wakeup_inf);
}

static ssize_t xtc_bbd_attr_mcu_wakeup_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	return count;
}

static ssize_t xtc_bbd_attr_mcu_sync_time_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "not-use\n");
}

static ssize_t xtc_bbd_attr_mcu_sync_time_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u64 ts[2];

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	if (val) {
		ts[0] = ktime_to_ns(ktime_get_boottime());
		ts[1] = ktime_to_ns(ktime_get_real());
		xtc_bbd_send_packet_to_mcu((const u8 *)ts, sizeof(ts), 3, 2);
	}
	return count;
}

static ssize_t xtc_bbd_attr_mcu_uploadlog_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "not-use\n");
}

static ssize_t xtc_bbd_attr_mcu_uploadlog_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u8 cmd;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	cmd = (u8)val;
	xtc_bbd_send_packet_to_mcu(&cmd, 1, 0x17, 6);
	return count;
}

static ssize_t xtc_bbd_attr_pressure_flag_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	int val = xtc_bbd_attr_pressure_flag;

	xtc_bbd_attr_pressure_flag = 0;
	return scnprintf(buf, PAGE_SIZE, "%d\n", val);
}

static ssize_t xtc_bbd_attr_pressure_flag_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;
	u8 cmd;

	if (kstrtoint(buf, 4, &val))
		return -EINVAL;
	xtc_bbd_attr_pressure_flag = val;
	cmd = (u8)val;
	xtc_bbd_send_packet_to_mcu(&cmd, 1, 1, 6);
	return count;
}

static ssize_t xtc_bbd_attr_sensor_listen_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	pr_debug("BBD: sensor_listen bigdata flushed (count=%zu)\n", count);
	return count;
}

static ssize_t xtc_bbd_attr_wifi_fw_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", xtc_bbd_attr_wifi_fw);
}

static ssize_t xtc_bbd_attr_wifi_fw_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	xtc_bbd_attr_wifi_fw = val;
	return count;
}

static ssize_t xtc_bbd_attr_wifi_scan_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%x\n", xtc_bbd_attr_wifi_scan);
}

static ssize_t xtc_bbd_attr_wifi_scan_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 16, &val))
		return -EINVAL;
	xtc_bbd_attr_wifi_scan = val;
	return count;
}

static ssize_t xtc_bbd_attr_crash_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	int index = xtc_mcu_crash_index;
	u8 cmd = 1;

	xtc_mcu_crash_index = 0;
	xtc_bbd_send_packet_to_mcu(&cmd, 1, 9, 2);
	return scnprintf(buf, PAGE_SIZE, "%d\n", index);
}

static ssize_t xtc_bbd_attr_pm_inf_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t xtc_bbd_attr_pm_inf_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	return count;
}

static struct device_attribute xtc_attr_bbd =
	__ATTR(bbd, 0220, NULL, xtc_bbd_attr_bbd_store);
static struct device_attribute xtc_attr_pl =
	__ATTR(pl, 0444, xtc_bbd_attr_pl_show, NULL);
static struct device_attribute xtc_attr_camera_mode_ctrl =
	__ATTR(camera_mode_ctrl, 0664, xtc_bbd_attr_camera_mode_ctrl_show,
	       xtc_bbd_attr_camera_mode_ctrl_store);
static struct device_attribute xtc_attr_gps_test_config =
	__ATTR(gps_test_config, 0664, xtc_bbd_attr_gps_test_config_show,
	       xtc_bbd_attr_gps_test_config_store);
static struct device_attribute xtc_attr_eis_ctrl =
	__ATTR(mcu_eis_ctrl, 0664, xtc_bbd_attr_eis_ctrl_show,
	       xtc_bbd_attr_eis_ctrl_store);
static struct device_attribute xtc_attr_ois_ctrl =
	__ATTR(mcu_ois_ctrl, 0664, xtc_bbd_attr_ois_ctrl_show,
	       xtc_bbd_attr_ois_ctrl_store);
static struct device_attribute xtc_attr_ois_gain_x =
	__ATTR(mcu_ois_gain_x, 0664, xtc_bbd_attr_ois_gain_x_show,
	       xtc_bbd_attr_ois_gain_x_store);
static struct device_attribute xtc_attr_ois_gain_y =
	__ATTR(mcu_ois_gain_y, 0664, xtc_bbd_attr_ois_gain_y_show,
	       xtc_bbd_attr_ois_gain_y_store);
static struct device_attribute xtc_attr_xy_ois_gain =
	__ATTR(mcu_xy_ois_gain, 0664, xtc_bbd_attr_mcu_xy_ois_gain_show,
	       xtc_bbd_attr_mcu_xy_ois_gain_store);
static struct device_attribute xtc_attr_log_switch =
	__ATTR(mcu_log_switch, 0664, xtc_bbd_attr_mcu_log_switch_show,
	       xtc_bbd_attr_mcu_log_switch_store);
static struct device_attribute xtc_attr_mcu_wakeup =
	__ATTR(mcu_wakeup, 0664, xtc_bbd_attr_mcu_wakeup_show,
	       xtc_bbd_attr_mcu_wakeup_store);
static struct device_attribute xtc_attr_mcu_sync_time =
	__ATTR(mcu_sync_time, 0664, xtc_bbd_attr_mcu_sync_time_show,
	       xtc_bbd_attr_mcu_sync_time_store);
static struct device_attribute xtc_attr_mcu_uploadlog =
	__ATTR(mcu_uploadlog, 0664, xtc_bbd_attr_mcu_uploadlog_show,
	       xtc_bbd_attr_mcu_uploadlog_store);
static struct device_attribute xtc_attr_pressure_flag =
	__ATTR(pressure_measurement_flag, 0664, xtc_bbd_attr_pressure_flag_show,
	       xtc_bbd_attr_pressure_flag_store);
static struct device_attribute xtc_attr_sensor_listen =
	__ATTR(sensor_listen_bigdata, 0664, NULL,
	       xtc_bbd_attr_sensor_listen_store);
static struct device_attribute xtc_attr_wifi_fw =
	__ATTR(wifi_fw_choose, 0664, xtc_bbd_attr_wifi_fw_show,
	       xtc_bbd_attr_wifi_fw_store);
static struct device_attribute xtc_attr_wifi_scan =
	__ATTR(wifi_custom_scan, 0664, xtc_bbd_attr_wifi_scan_show,
	       xtc_bbd_attr_wifi_scan_store);
static struct device_attribute xtc_attr_crash =
	__ATTR(mcuCrashBigData, 0664, xtc_bbd_attr_crash_show, NULL);
static struct device_attribute xtc_attr_pm_inf =
	__ATTR(pm_inf, 0664, xtc_bbd_attr_pm_inf_show,
	       xtc_bbd_attr_pm_inf_store);

static struct attribute *xtc_bbd_sysfs_attrs[] = {
	&xtc_attr_bbd.attr,
	&xtc_attr_pl.attr,
	&xtc_attr_camera_mode_ctrl.attr,
	&xtc_attr_gps_test_config.attr,
	&xtc_attr_eis_ctrl.attr,
	&xtc_attr_ois_ctrl.attr,
	&xtc_attr_ois_gain_x.attr,
	&xtc_attr_ois_gain_y.attr,
	&xtc_attr_xy_ois_gain.attr,
	&xtc_attr_log_switch.attr,
	&xtc_attr_mcu_wakeup.attr,
	&xtc_attr_mcu_sync_time.attr,
	&xtc_attr_mcu_uploadlog.attr,
	&xtc_attr_pressure_flag.attr,
	&xtc_attr_sensor_listen.attr,
	&xtc_attr_wifi_fw.attr,
	&xtc_attr_wifi_scan.attr,
	&xtc_attr_crash.attr,
	&xtc_attr_pm_inf.attr,
	NULL,
};

static const struct attribute_group xtc_bbd_sysfs_group = {
	.attrs = xtc_bbd_sysfs_attrs,
};

#ifdef CONFIG_DEBUG_FS
static struct dentry *xtc_bbd_debugfs_dir;

static ssize_t xtc_bbd_rx_inject_write(struct file *filp,
		const char __user *user_buf, size_t len, loff_t *ppos)
{
	u8 buf[512];

	if (len > sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, user_buf, len))
		return -EFAULT;
	xtc_bbd_parse_asic_data(buf, len, NULL);
	return len;
}

static const struct file_operations xtc_bbd_rx_inject_fops = {
	.owner = THIS_MODULE,
	.write = xtc_bbd_rx_inject_write,
};
#endif

int xtc_bbd_sensorhub_init(void)
{
	int i, ret;

	memset(xtc_sensors, 0, sizeof(xtc_sensors));
	memset(xtc_modules, 0, sizeof(xtc_modules));
	memset(xtc_sensor_cfg, 0, sizeof(xtc_sensor_cfg));
	memset(xtc_wakeup_inf, 0, sizeof(xtc_wakeup_inf));
	xtc_mcu_ready = false;
	xtc_boot_count = 0;
	xtc_mcu_crash_index = 0;
	xtc_mcu_eis_log = false;
	xtc_ppg_error_count = 0;

	for (i = 0; i < XTC_BBD_MODULE_NUM; i++) {
		mutex_init(&xtc_modules[i].lock);
		init_waitqueue_head(&xtc_modules[i].poll_wait);
	}

	for (i = 0; i < XTC_BBD_SENSOR_COUNT; i++) {
		struct xtc_bbd_sensor *sensor = &xtc_sensors[i];
		struct input_dev *idev;

		sensor->desc = &xtc_sensor_desc[i];
		sensor->id = (u8)i;
		sensor->enabled = false;
		sensor->polling_rate = i < 2 ? 1000 : 0;
		sensor->interval = i < 2 ? 1 : 0;

		idev = input_allocate_device();
		if (!idev) {
			ret = -ENOMEM;
			goto err_inputs;
		}
		sensor->idev = idev;
		idev->name = sensor->desc->input_name;
		__set_bit(EV_SYN, idev->evbit);
		__set_bit(EV_MSC, idev->evbit);
		__set_bit(MSC_SERIAL, idev->mscbit);
		__set_bit(MSC_PULSELED, idev->mscbit);
		__set_bit(MSC_RAW, idev->mscbit);
		__set_bit(MSC_SCAN, idev->mscbit);
		__set_bit(7, idev->mscbit);
		dev_set_drvdata(&idev->dev, sensor);

		ret = input_register_device(idev);
		if (ret) {
			input_free_device(idev);
			sensor->idev = NULL;
			goto err_inputs;
		}
		sensor->group.name = sensor->desc->name;
		sensor->group.attrs = sensor->desc->has_polling_rate ?
			xtc_sensor_attrs_enable_rate :
			xtc_sensor_attrs_enable;
		ret = sysfs_create_group(&idev->dev.kobj, &sensor->group);
		if (ret) {
			input_unregister_device(idev);
			sensor->idev = NULL;
			goto err_inputs;
		}
		if (!xtc_link_add(&idev->dev, sensor->desc->name))
			sensor->xtc_link = true;
	}
	xtc_bbd_kobj = kobject_create_and_add("bbd", NULL);
	if (!xtc_bbd_kobj) {
		ret = -ENOMEM;
		goto err_inputs;
	}
	ret = sysfs_create_group(xtc_bbd_kobj, &xtc_bbd_sysfs_group);
	if (ret) {
		kobject_put(xtc_bbd_kobj);
		xtc_bbd_kobj = NULL;
		goto err_inputs;
	}
	pr_info("BBD: sensorhub init ok, %d input sensors\n",
		XTC_BBD_SENSOR_COUNT);
#ifdef CONFIG_DEBUG_FS
	xtc_bbd_debugfs_dir = debugfs_create_dir("xtc_bbd", NULL);
	if (!IS_ERR_OR_NULL(xtc_bbd_debugfs_dir))
		debugfs_create_file("rx_inject", 0200, xtc_bbd_debugfs_dir,
				    NULL, &xtc_bbd_rx_inject_fops);
#endif
	return 0;

err_inputs:
	while (i-- > 0) {
		struct xtc_bbd_sensor *sensor = &xtc_sensors[i];

		if (sensor->idev) {
			if (sensor->xtc_link) {
				xtc_link_del(&sensor->idev->dev,
					     sensor->desc->name);
				sensor->xtc_link = false;
			}
			sysfs_remove_group(&sensor->idev->dev.kobj,
					   &sensor->group);
			input_unregister_device(sensor->idev);
			sensor->idev = NULL;
		}
	}
	return ret;
}

void xtc_bbd_sensorhub_exit(void)
{
	int i;

	for (i = 0; i < XTC_BBD_SENSOR_COUNT; i++) {
		struct xtc_bbd_sensor *sensor = &xtc_sensors[i];

		if (sensor->idev) {
			if (sensor->xtc_link) {
				xtc_link_del(&sensor->idev->dev,
					     sensor->desc->name);
				sensor->xtc_link = false;
			}
			sysfs_remove_group(&sensor->idev->dev.kobj,
					   &sensor->group);
			input_unregister_device(sensor->idev);
			sensor->idev = NULL;
		}
	}
	for (i = 0; i < XTC_BBD_MODULE_NUM; i++) {
		kfree(xtc_modules[i].buf);
		xtc_modules[i].buf = NULL;
		xtc_modules[i].busy = false;
		xtc_modules[i].ready = false;
	}
	kfree(xtc_frag_buf);
	xtc_frag_buf = NULL;
	xtc_frag_len = 0;
	xtc_frag_cap = 0;
#ifdef CONFIG_DEBUG_FS
	if (!IS_ERR_OR_NULL(xtc_bbd_debugfs_dir)) {
		debugfs_remove_recursive(xtc_bbd_debugfs_dir);
		xtc_bbd_debugfs_dir = NULL;
	}
#endif
	if (xtc_bbd_kobj) {
		sysfs_remove_group(xtc_bbd_kobj, &xtc_bbd_sysfs_group);
		kobject_put(xtc_bbd_kobj);
		xtc_bbd_kobj = NULL;
	}
}
