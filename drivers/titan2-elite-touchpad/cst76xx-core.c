// SPDX-License-Identifier: GPL-2.0-only
/*
 * Portable Hynitron CST76xx (kb_touch@5b) packet decoder for Unihertz Titan 2 Elite.
 * Wire format verified from stock vendor_dlkm_a kb_touchpad.ko (cst76xx_report @ 0x14138):
 *   1. Write 4-byte BE reg 0xD0070000, read 9-byte header.
 *   2. buf[2] = packet type (0xFF touch/key, 0xE0 prox, 0xF0 gesture).
 *   3. finger_num = buf[3] & 0x0f, key_num = buf[3] >> 4, total <= 10.
 *   4. If total >= 2, read (total * 5 - 5) extra bytes into buf + 9.
 *   5. Verify le16(buf[0..1]) == sum16(seed=0x55, buf + 4, total * 5).
 *   6. Finger record at p = buf + 4 + (key_num + i) * 5:
 *        x      = p[0] | ((p[3] & 0x0f) << 8)
 *        y      = p[1] | ((p[3] >> 4) << 8)
 *        z      = p[2]
 *        id     = p[4] & 0x0f
 *        active = (p[4] >> 4) != 0
 *   7. ACK by writing 4-byte BE reg 0xD00002AB.
 */
#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/string.h>
#else
#include <errno.h>
#include <string.h>
#endif

#include "cst76xx-core.h"

static u16 le16_read(const u8 *p)
{
	return (u16)p[0] | ((u16)p[1] << 8);
}

u16 cst76xx_sum16(u16 seed, const u8 *buf, u32 len)
{
	u16 sum = seed;
	u32 i;

	if (!buf)
		return sum;
	for (i = 0; i < len; ++i)
		sum = (u16)(sum + buf[i]);
	return sum;
}

int cst76xx_header_count(const u8 header[CST76XX_HEADER_LEN])
{
	u8 b;
	int cnt;

	if (!header)
		return -EINVAL;
	b = header[3];
	cnt = (int)((b & 0x0fu) + (b >> 4));
	if (cnt > (int)CST76XX_MAX_POINTS)
		return -EPROTO;
	return cnt;
}

int cst76xx_decode_frame(const u8 *buf, u32 buf_len, u16 max_x, u16 max_y,
			 struct cst76xx_frame *out)
{
	u8 finger_num, key_num, total;
	u32 payload_len;
	u32 i;
	u16 expected, actual;

	if (!buf || !out || buf_len < CST76XX_HEADER_LEN || !max_x || !max_y)
		return -EINVAL;

	memset(out, 0, sizeof(*out));
	finger_num = buf[3] & 0x0fu;
	key_num = (buf[3] >> 4) & 0x0fu;
	total = (u8)(finger_num + key_num);
	if (total > CST76XX_MAX_POINTS)
		return -EPROTO;

	payload_len = (u32)total * CST76XX_POINT_SIZE;
	if (4U + payload_len > buf_len)
		return -EMSGSIZE;

	expected = le16_read(buf);
	actual = cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4U, payload_len);
	if (expected != actual)
		return -EPROTO;

	if (buf[2] != CST76XX_PKT_TYPE_TOUCH) {
		out->valid_touch = false;
		out->count = 0;
		return 0;
	}

	out->valid_touch = true;
	for (i = 0; i < (u32)finger_num; ++i) {
		const u8 *p = buf + 4U + (u32)(key_num + i) * CST76XX_POINT_SIZE;
		u16 x = (u16)p[0] | (u16)(((u16)(p[3] & 0x0fu)) << 8);
		u16 y = (u16)p[1] | (u16)(((u16)((p[3] >> 4) & 0x0fu)) << 8);
		u8 z = p[2];
		u8 id = p[4] & 0x0fu;
		bool active = ((p[4] >> 4) & 0x0fu) != 0;

		if (id >= CST76XX_MAX_POINTS)
			return -EPROTO;
		if (x >= max_x)
			x = (u16)(max_x - 1U);
		if (y >= max_y)
			y = (u16)(max_y - 1U);

		out->points[i].active = active;
		out->points[i].id = id;
		out->points[i].x = x;
		out->points[i].y = y;
		out->points[i].pressure = z ? z : 1U;
	}
	out->count = finger_num;
	return 0;
}
