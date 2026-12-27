// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "cst76xx-core.h"

static void put_le16(u8 *p, u16 v)
{
	p[0] = (u8)(v & 0xffu);
	p[1] = (u8)((v >> 8) & 0xffu);
}

/* Exact stock cst76xx_report wire layout */
static void encode_pt(u8 p[5], u8 id, u8 state, u16 x, u16 y, u8 z)
{
	p[0] = (u8)(x & 0xffu);
	p[1] = (u8)(y & 0xffu);
	p[2] = z;
	p[3] = (u8)((((y >> 8) & 0x0fu) << 4) | ((x >> 8) & 0x0fu));
	p[4] = (u8)(((state & 0x0fu) << 4) | (id & 0x0fu));
}

int main(void)
{
	u8 buf[CST76XX_MAX_BUF_LEN];
	struct cst76xx_frame f;
	u16 sum;

	/* 1. Zero-finger touch frame */
	memset(buf, 0, sizeof(buf));
	buf[2] = CST76XX_PKT_TYPE_TOUCH;
	buf[3] = 0x00;
	put_le16(buf, cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4, 0));
	assert(cst76xx_header_count(buf) == 0);
	assert(cst76xx_decode_frame(buf, 9, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == 0);
	assert(f.valid_touch && f.count == 0);

	/* 2. Single finger with 12-bit coordinates >255 */
	memset(buf, 0, sizeof(buf));
	buf[2] = CST76XX_PKT_TYPE_TOUCH;
	buf[3] = 0x01;
	encode_pt(buf + 4, 2, 0x06, 1023, 550, 42);
	sum = cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4, 5);
	put_le16(buf, sum);
	assert(cst76xx_header_count(buf) == 1);
	assert(cst76xx_decode_frame(buf, 9, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == 0);
	assert(f.valid_touch && f.count == 1 && f.points[0].active && f.points[0].id == 2);
	assert(f.points[0].x == 1023 && f.points[0].y == 550 && f.points[0].pressure == 42);

	/* 3. Two-finger frame with clamping + lift-off */
	memset(buf, 0, sizeof(buf));
	buf[2] = CST76XX_PKT_TYPE_TOUCH;
	buf[3] = 0x02;
	encode_pt(buf + 4, 0, 0x01, 2000, 900, 10);
	encode_pt(buf + 9, 1, 0x00, 100, 200, 0);
	put_le16(buf, cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4, 10));
	assert(cst76xx_header_count(buf) == 2);
	assert(cst76xx_decode_frame(buf, 14, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == 0);
	assert(f.valid_touch && f.count == 2);
	assert(f.points[0].active && f.points[0].x == 1079 && f.points[0].y == 599);
	assert(!f.points[1].active && f.points[1].id == 1 && f.points[1].pressure == 1);

	/* 4. key_num=1 + finger_num=1 skips 5-byte key record */
	memset(buf, 0, sizeof(buf));
	buf[2] = CST76XX_PKT_TYPE_TOUCH;
	buf[3] = 0x11;
	buf[4] = 0x12; /* key byte (ignored) */
	encode_pt(buf + 9, 0, 0x06, 400, 250, 33);
	put_le16(buf, cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4, 10));
	assert(cst76xx_header_count(buf) == 2);
	assert(cst76xx_decode_frame(buf, 14, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == 0);
	assert(f.valid_touch && f.count == 1 && f.points[0].active);
	assert(f.points[0].x == 400 && f.points[0].y == 250 && f.points[0].pressure == 33);

	/* 5. Non-touch gesture packet (0xf0) decoded cleanly with valid_touch=false */
	memset(buf, 0, sizeof(buf));
	buf[2] = CST76XX_PKT_TYPE_GESTURE;
	buf[3] = 0x00;
	put_le16(buf, cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4, 0));
	assert(cst76xx_decode_frame(buf, 9, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == 0);
	assert(!f.valid_touch && f.count == 0);

	/* 6. Bad checksum rejected */
	buf[0] ^= 0x01;
	assert(cst76xx_decode_frame(buf, 9, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == -EPROTO);

	/* 7. Short buffer rejected */
	memset(buf, 0, sizeof(buf));
	buf[2] = CST76XX_PKT_TYPE_TOUCH;
	buf[3] = 0x02;
	put_le16(buf, cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4, 10));
	assert(cst76xx_decode_frame(buf, 9, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == -EMSGSIZE);

	/* 8. Overflow total (>10) rejected */
	buf[3] = 0x99;
	assert(cst76xx_header_count(buf) == -EPROTO);
	assert(cst76xx_decode_frame(buf, 14, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == -EPROTO);

	/* 9. Invalid finger id (>=10) rejected */
	memset(buf, 0, sizeof(buf));
	buf[2] = CST76XX_PKT_TYPE_TOUCH;
	buf[3] = 0x01;
	encode_pt(buf + 4, 10, 0x06, 100, 100, 20);
	put_le16(buf, cst76xx_sum16(CST76XX_SUM16_SEED, buf + 4, 5));
	assert(cst76xx_decode_frame(buf, 9, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &f) == -EPROTO);

	puts("test_cst76xx: ALL 9 CASES PASSED");
	return 0;
}
