// SPDX-License-Identifier: GPL-2.0-only
/*
 * Portable FocalTech FT3383 SPI v2 command builder & Type-B MT parser
 * for Unihertz Titan 2 Elite (spi3@11013000, 1080x1200).
 *
 * Verified from stock FT3383.ko:
 *   - fts_read @ 0x9018:
 *       cmd[0] = reg_addr
 *       cmd[1] = 0xA0 (READ_DATA opcode)
 *       cmd[2] = (len >> 8) & 0xFF
 *       cmd[3] = len & 0xFF
 *   - fts_input_report_buffer @ 0x984:
 *       proto = buf[1] >> 4 (0 = legacy 6-byte @ buf+2, 2 = pv2 8-byte @ buf+4)
 *   - fts_input_report_b @ 0x2880:
 *       ignores focaltech,swap-xy; flips 180 deg: x = x_max - x, y = y_max - y
 */
#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/string.h>
#else
#include <errno.h>
#include <string.h>
#endif

#include "ft3383-core.h"

void ft3383_build_read_cmd(u8 reg, u16 len, u8 cmd[FT3383_SPI_HDR_LEN])
{
	cmd[0] = reg;
	cmd[1] = FT3383_SPI_OP_READ;
	cmd[2] = (u8)((len >> 8) & 0xffu);
	cmd[3] = (u8)(len & 0xffu);
}

static void ft3383_apply_coords(u16 raw_x, u16 raw_y, bool swap_xy,
				bool invert_x, bool invert_y,
				u16 max_x, u16 max_y, u16 *out_x, u16 *out_y)
{
	u16 x = swap_xy ? raw_y : raw_x;
	u16 y = swap_xy ? raw_x : raw_y;

	if (x >= max_x)
		x = (u16)(max_x - 1U);
	if (y >= max_y)
		y = (u16)(max_y - 1U);
	if (invert_x)
		x = (u16)((max_x - 1U) - x);
	if (invert_y)
		y = (u16)((max_y - 1U) - y);
	*out_x = x;
	*out_y = y;
}

int ft3383_decode_touch(const u8 *buf, u32 buf_len, bool swap_xy,
			bool invert_x, bool invert_y,
			u16 max_x, u16 max_y, struct ft3383_frame *out)
{
	u8 proto;
	u8 num_pts;
	u8 decoded = 0;
	u8 i;

	if (!buf || !out || !max_x || !max_y || buf_len < FT3383_TOUCH_HEADER_LEN)
		return -EINVAL;

	memset(out, 0, sizeof(*out));
	proto = (buf[1] >> 4) & 0x0fu;
	num_pts = buf[1] & 0x0fu;

	if (proto != FT3383_PROTO_V0 && proto != FT3383_PROTO_V2)
		return -EPROTO;
	if (num_pts > FT3383_MAX_POINTS)
		return -EPROTO;

	out->protocol = proto;

	if (proto == FT3383_PROTO_V0) {
		if (buf_len < FT3383_TOUCH_HEADER_LEN + (u32)num_pts * FT3383_POINT_STRIDE)
			return -EMSGSIZE;

		for (i = 0; i < num_pts; ++i) {
			const u8 *p = buf + FT3383_TOUCH_HEADER_LEN + (u32)i * FT3383_POINT_STRIDE;
			u8 event;
			u8 id;
			u16 raw_x, raw_y;

			if (p[2] > 0x9fu)
				break;

			event = (p[0] >> 6) & 0x03u;
			id = (p[2] >> 4) & 0x0fu;
			if (id >= FT3383_MAX_POINTS)
				return -EPROTO;

			raw_x = (u16)(((u16)(p[0] & 0x0fu) << 8) | p[1]);
			raw_y = (u16)(((u16)(p[2] & 0x0fu) << 8) | p[3]);

			out->points[decoded].active = (event == FT3383_EVENT_DOWN ||
						       event == FT3383_EVENT_CONTACT);
			out->points[decoded].id = id;
			out->points[decoded].event = event;
			ft3383_apply_coords(raw_x, raw_y, swap_xy, invert_x, invert_y,
					    max_x, max_y,
					    &out->points[decoded].x,
					    &out->points[decoded].y);
			out->points[decoded].pressure = p[4] ? p[4] : 0x3fu;
			out->points[decoded].area = p[5] ? p[5] : 9u;
			decoded++;
		}
	} else {
		if (buf_len < FT3383_PV2_HEADER_LEN + (u32)num_pts * FT3383_PV2_POINT_STRIDE)
			return -EMSGSIZE;

		for (i = 0; i < num_pts; ++i) {
			const u8 *p = buf + FT3383_PV2_HEADER_LEN + (u32)i * FT3383_PV2_POINT_STRIDE;
			u8 event = (p[0] >> 6) & 0x03u;
			u8 id = (p[2] >> 4) & 0x0fu;
			u16 raw_x = (u16)(((u16)(p[0] & 0x0fu) << 8) | p[1]);
			u16 raw_y = (u16)(((u16)(p[2] & 0x0fu) << 8) | p[3]);

			if (id >= FT3383_MAX_POINTS)
				return -EPROTO;

			out->points[decoded].active = (event == FT3383_EVENT_DOWN ||
						       event == FT3383_EVENT_CONTACT);
			out->points[decoded].id = id;
			out->points[decoded].event = event;
			ft3383_apply_coords(raw_x, raw_y, swap_xy, invert_x, invert_y,
					    max_x, max_y,
					    &out->points[decoded].x,
					    &out->points[decoded].y);
			out->points[decoded].pressure = 0x3fu;
			out->points[decoded].area = p[5] ? p[5] : 9u;
			decoded++;
		}
	}

	out->count = decoded;
	return 0;
}
