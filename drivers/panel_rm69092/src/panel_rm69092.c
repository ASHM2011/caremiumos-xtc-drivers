// SPDX-License-Identifier: GPL-2.0
/*
 * Tianma RM69092 panel command table module.
 * All byte sequences are extracted verbatim from the ND01 device tree;
 * see xtc_panel_rm69092.h for provenance and packet format.
 */
#include <linux/module.h>
#include "xtc_compat.h"
#include <linux/string.h>
#include "xtc_panel_rm69092.h"

const u8 rm69092_on_command[] = {
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x00, 0x29, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x02, 0x35, 0x00, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 
	0x02, 0x53, 0x20, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x05, 0x2a, 0x00, 
	0x00, 0x01, 0x3f, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x05, 0x2b, 0x00, 
	0x00, 0x01, 0x67, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x05, 0x30, 0x00, 
	0x01, 0x01, 0x66, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x12, 0x00, 
	0x29, 0x01, 0x00, 0x00, 0x78, 0x00, 0x02, 0x11, 0x00, 0x29, 0x01, 0x00, 
	0x00, 0x05, 0x00, 0x02, 0x29, 0x00
};
const size_t rm69092_on_command_len = 90;
EXPORT_SYMBOL_GPL(rm69092_on_command);
EXPORT_SYMBOL_GPL(rm69092_on_command_len);

const u8 rm69092_off_command[] = {
	0x05, 0x01, 0x00, 0x00, 0x05, 0x00, 0x02, 0x51, 0x00, 0x05, 0x01, 0x00, 
	0x00, 0x14, 0x00, 0x02, 0x28, 0x00, 0x05, 0x01, 0x00, 0x00, 0x78, 0x00, 
	0x02, 0x10, 0x00
};
const size_t rm69092_off_command_len = 27;
EXPORT_SYMBOL_GPL(rm69092_off_command);
EXPORT_SYMBOL_GPL(rm69092_off_command_len);

const u8 rm69092_eyeshield_on_command[] = {
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x04, 0x29, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x02, 0x66, 0x06, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 
	0x02, 0xfe, 0x00, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x66, 0x02
};
const size_t rm69092_eyeshield_on_command_len = 36;
EXPORT_SYMBOL_GPL(rm69092_eyeshield_on_command);
EXPORT_SYMBOL_GPL(rm69092_eyeshield_on_command_len);

const u8 rm69092_eyeshield_off_command[] = {
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x04, 0x29, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x02, 0x66, 0x1d, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 
	0x02, 0xfe, 0x00, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x66, 0x00
};
const size_t rm69092_eyeshield_off_command_len = 36;
EXPORT_SYMBOL_GPL(rm69092_eyeshield_off_command);
EXPORT_SYMBOL_GPL(rm69092_eyeshield_off_command_len);

const u8 rm69092_scancode_on_command[] = {
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x04, 0x29, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x02, 0x66, 0x06, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 
	0x02, 0xfe, 0x00
};
const size_t rm69092_scancode_on_command_len = 27;
EXPORT_SYMBOL_GPL(rm69092_scancode_on_command);
EXPORT_SYMBOL_GPL(rm69092_scancode_on_command_len);

const u8 rm69092_scancode_off_command[] = {
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x04, 0x29, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x02, 0x66, 0x3a, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 
	0x02, 0xfe, 0x00
};
const size_t rm69092_scancode_off_command_len = 27;
EXPORT_SYMBOL_GPL(rm69092_scancode_off_command);
EXPORT_SYMBOL_GPL(rm69092_scancode_off_command_len);

const u8 rm69092_idle_on_command[] = {
	0x15, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x00, 0x05, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x01, 0x39
};
const size_t rm69092_idle_on_command_len = 17;
EXPORT_SYMBOL_GPL(rm69092_idle_on_command);
EXPORT_SYMBOL_GPL(rm69092_idle_on_command_len);

const u8 rm69092_idle_off_command[] = {
	0x05, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x38
};
const size_t rm69092_idle_off_command_len = 8;
EXPORT_SYMBOL_GPL(rm69092_idle_off_command);
EXPORT_SYMBOL_GPL(rm69092_idle_off_command_len);

const u8 rm69092_dcnode_on_command[] = {
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x04, 0x29, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x02, 0x53, 0x8a, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 
	0x02, 0x65, 0x78, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x66, 0x06, 
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x67, 0x10
};
const size_t rm69092_dcnode_on_command_len = 45;
EXPORT_SYMBOL_GPL(rm69092_dcnode_on_command);
EXPORT_SYMBOL_GPL(rm69092_dcnode_on_command_len);

const u8 rm69092_dcnode_off_command[] = {
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xfe, 0x04, 0x29, 0x01, 0x00, 
	0x00, 0x00, 0x00, 0x02, 0x53, 0xca, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 
	0x02, 0x65, 0xbc, 0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x66, 0x3a, 
	0x29, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x67, 0x00
};
const size_t rm69092_dcnode_off_command_len = 45;
EXPORT_SYMBOL_GPL(rm69092_dcnode_off_command);
EXPORT_SYMBOL_GPL(rm69092_dcnode_off_command_len);

static const u8 *blobs[XTC_PANEL_CMD_COUNT] = {
	[ XTC_PANEL_CMD_ON ] = rm69092_on_command,
	[ XTC_PANEL_CMD_OFF ] = rm69092_off_command,
	[ XTC_PANEL_CMD_EYESHIELD_ON ] = rm69092_eyeshield_on_command,
	[ XTC_PANEL_CMD_EYESHIELD_OFF ] = rm69092_eyeshield_off_command,
	[ XTC_PANEL_CMD_SCANCODE_ON ] = rm69092_scancode_on_command,
	[ XTC_PANEL_CMD_SCANCODE_OFF ] = rm69092_scancode_off_command,
	[ XTC_PANEL_CMD_IDLE_ON ] = rm69092_idle_on_command,
	[ XTC_PANEL_CMD_IDLE_OFF ] = rm69092_idle_off_command,
	[ XTC_PANEL_CMD_DCNODE_ON ] = rm69092_dcnode_on_command,
	[ XTC_PANEL_CMD_DCNODE_OFF ] = rm69092_dcnode_off_command,
};
static const size_t blob_lens[XTC_PANEL_CMD_COUNT] = {
	[ XTC_PANEL_CMD_ON ] = sizeof(rm69092_on_command),
	[ XTC_PANEL_CMD_OFF ] = sizeof(rm69092_off_command),
	[ XTC_PANEL_CMD_EYESHIELD_ON ] = sizeof(rm69092_eyeshield_on_command),
	[ XTC_PANEL_CMD_EYESHIELD_OFF ] = sizeof(rm69092_eyeshield_off_command),
	[ XTC_PANEL_CMD_SCANCODE_ON ] = sizeof(rm69092_scancode_on_command),
	[ XTC_PANEL_CMD_SCANCODE_OFF ] = sizeof(rm69092_scancode_off_command),
	[ XTC_PANEL_CMD_IDLE_ON ] = sizeof(rm69092_idle_on_command),
	[ XTC_PANEL_CMD_IDLE_OFF ] = sizeof(rm69092_idle_off_command),
	[ XTC_PANEL_CMD_DCNODE_ON ] = sizeof(rm69092_dcnode_on_command),
	[ XTC_PANEL_CMD_DCNODE_OFF ] = sizeof(rm69092_dcnode_off_command),
};

const u8 *xtc_panel_rm69092_blob(enum xtc_panel_cmd_id id, size_t *len)
{
	if (id >= XTC_PANEL_CMD_COUNT)
		return NULL;
	if (len)
		*len = blob_lens[id];
	return blobs[id];
}
EXPORT_SYMBOL_GPL(xtc_panel_rm69092_blob);

int xtc_panel_rm69092_next(const u8 *blob, size_t blob_len, size_t *pos,
			   struct xtc_dsi_packet *pkt)
{
	size_t p, dlen;

	if (!blob || !pos || !pkt || *pos >= blob_len)
		return -1;
	p = *pos;
	if (blob_len - p < 7)
		return -1;
	pkt->dtype = blob[p];
	pkt->last = (blob[p + 1] & 1) != 0;
	pkt->vc = blob[p + 2];
	pkt->ack = (blob[p + 3] & 1) != 0;
	pkt->wait_ms = (u16)blob[p + 4] | ((u16)blob[p + 5] << 8);
	dlen = blob[p + 6];
	if (blob_len - p < 7 + dlen)
		return -1;
	pkt->len = dlen;
	pkt->payload = &blob[p + 7];
	*pos = p + 7 + dlen;
	return 0;
}
EXPORT_SYMBOL_GPL(xtc_panel_rm69092_next);

#if IS_ENABLED(CONFIG_DRM_MIPI_DSI)
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

/*
 * Clean MIPI-DSI panel driver for the Tianma RM69092 320x360 panel.
 * The command sequences come from the DT-derived table above; timing values
 * (320x360, 60Hz, hfp=20/hbp=75/hpw=108, vfp=20/vbp=12/vpw=4) also come from
 * the ND01 DT node.  Pixel clock is computed from those timings:
 *   (320+20+75+108) * (360+20+12+4) * 60 / 1000 = 12426 kHz
 */
struct rm69092_panel {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct regulator *vdd;
	struct regulator *vddio;
	struct gpio_desc *reset;
};

static inline struct rm69092_panel *panel_to_rm69092(struct drm_panel *p)
{
	return container_of(p, struct rm69092_panel, panel);
}

static const struct drm_display_mode rm69092_mode = {
	.clock = 12426,
	.hdisplay = 320,
	.hsync_start = 320 + 20,
	.hsync_end = 320 + 20 + 108,
	.htotal = 320 + 20 + 108 + 75,
	.vdisplay = 360,
	.vsync_start = 360 + 20,
	.vsync_end = 360 + 20 + 4,
	.vtotal = 360 + 20 + 4 + 12,
	.vrefresh = 60,
	.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
};

static int rm69092_send_blob(struct rm69092_panel *p, const u8 *blob,
			     size_t blob_len)
{
	struct xtc_dsi_packet pkt;
	size_t pos = 0;
	int ret;

	while (xtc_panel_rm69092_next(blob, blob_len, &pos, &pkt) == 0) {
		if (!pkt.len)
			continue;
		switch (pkt.dtype) {
		case 0x05: /* DCS short write, 0 params */
			ret = mipi_dsi_dcs_write(p->dsi, pkt.payload[0],
						 NULL, 0);
			break;
		case 0x15: /* DCS short write, 1 param */
			if (pkt.len < 2)
				return -EINVAL;
			ret = mipi_dsi_dcs_write(p->dsi, pkt.payload[0],
						 &pkt.payload[1], 1);
			break;
		case 0x29: /* DCS long write */
		case 0x39: /* DCS long write with 0x39 payload */
			if (pkt.len < 1)
				return -EINVAL;
			ret = mipi_dsi_dcs_write(p->dsi, pkt.payload[0],
						 pkt.len > 1 ?
						 &pkt.payload[1] : NULL,
						 pkt.len - 1);
			break;
		default:
			ret = mipi_dsi_generic_write(p->dsi, pkt.payload,
						     pkt.len);
			break;
		}
		if (ret < 0)
			return ret;
		if (pkt.wait_ms)
			msleep(pkt.wait_ms);
	}
	return 0;
}

static void rm69092_reset_gpio(struct rm69092_panel *p)
{
	struct device *dev = &p->dsi->dev;
	u32 seq[16];
	int count;

	if (!p->reset)
		return;

	gpiod_direction_output_raw(p->reset, 0);
	count = of_property_count_u32_elems(dev->of_node, "reset-sequence");
	if (count > 0 && count <= (int)ARRAY_SIZE(seq) && !(count & 1)) {
		if (!of_property_read_u32_array(dev->of_node,
						"reset-sequence", seq, count)) {
			int i;

			for (i = 0; i < count; i += 2) {
				gpiod_set_raw_value_cansleep(p->reset,
							     seq[i]);
				if (seq[i + 1])
					msleep(seq[i + 1]);
			}
			return;
		}
	}
	/* Legacy board default: release reset and wait for power rail. */
	gpiod_set_raw_value_cansleep(p->reset, 1);
	msleep(10);
}

static int rm69092_panel_prepare(struct drm_panel *panel)
{
	struct rm69092_panel *p = panel_to_rm69092(panel);
	size_t len;
	const u8 *blob;
	int ret;

	if (p->vdd) {
		ret = regulator_enable(p->vdd);
		if (ret)
			return ret;
	}
	if (p->vddio) {
		ret = regulator_enable(p->vddio);
		if (ret) {
			if (p->vdd)
				regulator_disable(p->vdd);
			return ret;
		}
	}
	usleep_range(10000, 11000);

	rm69092_reset_gpio(p);

	blob = xtc_panel_rm69092_blob(XTC_PANEL_CMD_ON, &len);
	if (blob) {
		ret = rm69092_send_blob(p, blob, len);
		if (ret)
			goto err_disable;
	}
	return 0;

err_disable:
	if (p->vddio)
		regulator_disable(p->vddio);
	if (p->vdd)
		regulator_disable(p->vdd);
	return ret;
}

static int rm69092_panel_enable(struct drm_panel *panel)
{
	return 0;
}

static int rm69092_panel_disable(struct drm_panel *panel)
{
	struct rm69092_panel *p = panel_to_rm69092(panel);
	size_t len;
	const u8 *blob;

	blob = xtc_panel_rm69092_blob(XTC_PANEL_CMD_OFF, &len);
	if (blob)
		rm69092_send_blob(p, blob, len);
	return 0;
}

static int rm69092_panel_unprepare(struct drm_panel *panel)
{
	struct rm69092_panel *p = panel_to_rm69092(panel);

	if (p->reset)
		gpiod_set_raw_value_cansleep(p->reset, 0);
	if (p->vddio)
		regulator_disable(p->vddio);
	if (p->vdd)
		regulator_disable(p->vdd);
	return 0;
}

static int rm69092_panel_get_modes(struct drm_panel *panel)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(panel->drm, &rm69092_mode);
	if (!mode)
		return -ENOMEM;

	drm_mode_set_name(mode);
	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	drm_mode_probed_add(panel->connector, mode);
	return 1;
}

static const struct drm_panel_funcs rm69092_panel_funcs = {
	.prepare = rm69092_panel_prepare,
	.enable = rm69092_panel_enable,
	.disable = rm69092_panel_disable,
	.unprepare = rm69092_panel_unprepare,
	.get_modes = rm69092_panel_get_modes,
};

static struct regulator *rm69092_get_reg(struct device *dev, const char *name)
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

static int rm69092_dsi_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct rm69092_panel *p;
	int ret;

	p = devm_kzalloc(dev, sizeof(*p), GFP_KERNEL);
	if (!p)
		return -ENOMEM;

	p->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, p);

	drm_panel_init(&p->panel);
	p->panel.dev = dev;
	p->panel.funcs = &rm69092_panel_funcs;

	p->vdd = rm69092_get_reg(dev, "vdd");
	if (IS_ERR(p->vdd))
		return PTR_ERR(p->vdd);
	p->vddio = rm69092_get_reg(dev, "vddio");
	if (IS_ERR(p->vddio))
		return PTR_ERR(p->vddio);

	p->reset = devm_gpiod_get_optional(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(p->reset))
		return PTR_ERR(p->reset);

	dsi->lanes = 1;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = 0;

	ret = drm_panel_add(&p->panel);
	if (ret)
		return ret;

	ret = mipi_dsi_attach(dsi);
	if (ret) {
		drm_panel_remove(&p->panel);
		return ret;
	}

	dev_info(dev, "Tianma RM69092 320x360 DSI panel probed\n");
	return 0;
}

static int rm69092_dsi_remove(struct mipi_dsi_device *dsi)
{
	struct rm69092_panel *p = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&p->panel);
	return 0;
}

static const struct of_device_id rm69092_of_match[] = {
	{ .compatible = "xtc,panel-rm69092" },
	{ .compatible = "qcom,mdss_dsi_tianma_rm69092_qvga_cmd" },
	{ }
};
MODULE_DEVICE_TABLE(of, rm69092_of_match);

static struct mipi_dsi_driver rm69092_dsi_driver = {
	.probe = rm69092_dsi_probe,
	.remove = rm69092_dsi_remove,
	.driver = {
		.name = "panel-rm69092",
		.of_match_table = rm69092_of_match,
	},
};
module_mipi_dsi_driver(rm69092_dsi_driver);
#endif /* CONFIG_DRM_MIPI_DSI */

MODULE_DESCRIPTION("Tianma RM69092 panel command table and DSI panel driver");
MODULE_LICENSE("GPL");
