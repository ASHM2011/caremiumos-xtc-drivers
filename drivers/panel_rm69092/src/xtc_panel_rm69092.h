/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Tianma RM69092 320x360 QVGA DSI command-mode panel data.
 * Provenance: verbatim bytes from runtime DT (dtb_idx=21 + dtbo_idx=11,
 * node qcom,mdss_dsi_tianma_rm69092_qvga_cmd; panel_id=28).
 * Packet layout (Qualcomm mdss_dsi): [dtype][last][vc][ack][wait_le16][dlen]
 * followed by dlen payload bytes.
 */
#ifndef XTC_PANEL_RM69092_H
#define XTC_PANEL_RM69092_H
#include <linux/types.h>

struct xtc_dsi_packet {
	u8 dtype;
	bool last;
	u8 vc;
	bool ack;
	u16 wait_ms;
	u16 len;
	const u8 *payload;
};

enum xtc_panel_cmd_id {
	XTC_PANEL_CMD_ON = 0,
	XTC_PANEL_CMD_OFF,
	XTC_PANEL_CMD_EYESHIELD_ON,
	XTC_PANEL_CMD_EYESHIELD_OFF,
	XTC_PANEL_CMD_SCANCODE_ON,
	XTC_PANEL_CMD_SCANCODE_OFF,
	XTC_PANEL_CMD_IDLE_ON,
	XTC_PANEL_CMD_IDLE_OFF,
	XTC_PANEL_CMD_DCNODE_ON,
	XTC_PANEL_CMD_DCNODE_OFF,
	XTC_PANEL_CMD_COUNT,
};

extern const u8 *xtc_panel_rm69092_blob(enum xtc_panel_cmd_id id, size_t *len);
int xtc_panel_rm69092_next(const u8 *blob, size_t blob_len, size_t *pos,
			   struct xtc_dsi_packet *pkt);
#endif

/* qcom,mdss-dsi-on-command: 90 bytes */
extern const u8 rm69092_on_command[];
extern const size_t rm69092_on_command_len;

/* qcom,mdss-dsi-off-command: 27 bytes */
extern const u8 rm69092_off_command[];
extern const size_t rm69092_off_command_len;

/* qcom,mdss-dsi-eyeshield-on-command: 36 bytes */
extern const u8 rm69092_eyeshield_on_command[];
extern const size_t rm69092_eyeshield_on_command_len;

/* qcom,mdss-dsi-eyeshield-off-command: 36 bytes */
extern const u8 rm69092_eyeshield_off_command[];
extern const size_t rm69092_eyeshield_off_command_len;

/* qcom,mdss-dsi-scancode-on-command: 27 bytes */
extern const u8 rm69092_scancode_on_command[];
extern const size_t rm69092_scancode_on_command_len;

/* qcom,mdss-dsi-scancode-off-command: 27 bytes */
extern const u8 rm69092_scancode_off_command[];
extern const size_t rm69092_scancode_off_command_len;

/* qcom,mdss-dsi-idle-on-command: 17 bytes */
extern const u8 rm69092_idle_on_command[];
extern const size_t rm69092_idle_on_command_len;

/* qcom,mdss-dsi-idle-off-command: 8 bytes */
extern const u8 rm69092_idle_off_command[];
extern const size_t rm69092_idle_off_command_len;

/* qcom,mdss-dsi-dcnode-on-command: 45 bytes */
extern const u8 rm69092_dcnode_on_command[];
extern const size_t rm69092_dcnode_on_command_len;

/* qcom,mdss-dsi-dcnode-off-command: 45 bytes */
extern const u8 rm69092_dcnode_off_command[];
extern const size_t rm69092_dcnode_off_command_len;
