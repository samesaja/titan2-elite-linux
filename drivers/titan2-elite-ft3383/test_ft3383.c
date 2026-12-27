// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "ft3383-core.h"

static void put_pt_v0(u8 *p, u8 event, u8 id, u16 x, u16 y, u8 z, u8 area)
{
	p[0] = (u8)((event << 6) | ((x >> 8) & 0x0fu));
	p[1] = (u8)(x & 0xffu);
	p[2] = (u8)((id << 4) | ((y >> 8) & 0x0fu));
	p[3] = (u8)(y & 0xffu);
	p[4] = z;
	p[5] = area;
}

static void put_pt_pv2(u8 *p, u8 event, u8 id, u16 x, u16 y, u8 area)
{
	p[0] = (u8)((event << 6) | ((x >> 8) & 0x0fu));
	p[1] = (u8)(x & 0xffu);
	p[2] = (u8)((id << 4) | ((y >> 8) & 0x0fu));
	p[3] = (u8)(y & 0xffu);
	p[4] = 0;
	p[5] = area;
	p[6] = area;
	p[7] = 0;
}

int main(void)
{
	u8 cmd[FT3383_SPI_HDR_LEN];
	u8 buf[FT3383_TOUCH_BUF_LEN];
	struct ft3383_frame f;
	unsigned int i;

	/* 1. SPI v2 read header for 84-byte pv2 frame */
	assert(FT3383_TOUCH_BUF_LEN == 84U);
	ft3383_build_read_cmd(FT3383_REG_TOUCH_DATA, FT3383_TOUCH_BUF_LEN, cmd);
	assert(cmd[0] == 0x01 && cmd[1] == 0xa0 && cmd[2] == 0x00 && cmd[3] == 0x54);

	/* 2. Proto v0 zero-touch frame */
	memset(buf, 0, sizeof(buf));
	assert(ft3383_decode_touch(buf, sizeof(buf), false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == 0);
	assert(f.protocol == FT3383_PROTO_V0 && f.count == 0);

	/* 3. Proto v0 single finger with swap_xy */
	memset(buf, 0, sizeof(buf));
	buf[1] = 0x01;
	put_pt_v0(buf + 2, FT3383_EVENT_DOWN, 2, 700, 400, 80, 5);
	assert(ft3383_decode_touch(buf, 8, true, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == 0);
	assert(f.protocol == FT3383_PROTO_V0 && f.count == 1);
	assert(f.points[0].active && f.points[0].id == 2);
	assert(f.points[0].x == 400 && f.points[0].y == 700 &&
	       f.points[0].pressure == 80 && f.points[0].area == 5);

	/* 4. Proto v0 lift-off + clamping + defaults */
	memset(buf, 0, sizeof(buf));
	buf[1] = 0x02;
	put_pt_v0(buf + 2, FT3383_EVENT_UP, 0, 100, 200, 0, 0);
	put_pt_v0(buf + 8, FT3383_EVENT_CONTACT, 1, 2000, 2500, 10, 12);
	assert(ft3383_decode_touch(buf, 14, false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == 0);
	assert(!f.points[0].active && f.points[0].pressure == 0x3f && f.points[0].area == 9);
	assert(f.points[1].active && f.points[1].x == 1079 && f.points[1].y == 1199);

	/* 5. Proto v0 sentinel (p[2] > 0x9f) stops decoding cleanly */
	memset(buf, 0, sizeof(buf));
	buf[1] = 0x02;
	put_pt_v0(buf + 2, FT3383_EVENT_DOWN, 0, 100, 200, 20, 4);
	buf[8 + 2] = 0xff;
	assert(ft3383_decode_touch(buf, 14, false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == 0);
	assert(f.count == 1 && f.points[0].id == 0);

	/* 6. Proto v2 (pv2) single finger + 180-deg invert */
	memset(buf, 0, sizeof(buf));
	buf[1] = 0x21;
	put_pt_pv2(buf + 4, FT3383_EVENT_DOWN, 3, 200, 300, 18);
	assert(ft3383_decode_touch(buf, 12, false, true, true,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == 0);
	assert(f.protocol == FT3383_PROTO_V2 && f.count == 1);
	assert(f.points[0].active && f.points[0].id == 3);
	assert(f.points[0].x == (1079 - 200) && f.points[0].y == (1199 - 300));
	assert(f.points[0].pressure == 0x3f && f.points[0].area == 18);

	/* 7. Proto v2 multi-finger + UP event */
	memset(buf, 0, sizeof(buf));
	buf[1] = 0x22;
	put_pt_pv2(buf + 4, FT3383_EVENT_CONTACT, 0, 500, 600, 0);
	put_pt_pv2(buf + 12, FT3383_EVENT_UP, 1, 900, 1100, 7);
	assert(ft3383_decode_touch(buf, 20, false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == 0);
	assert(f.count == 2);
	assert(f.points[0].active && f.points[0].id == 0 && f.points[0].x == 500 &&
	       f.points[0].y == 600 && f.points[0].area == 9);
	assert(!f.points[1].active && f.points[1].id == 1 && f.points[1].x == 900 &&
	       f.points[1].y == 1100 && f.points[1].area == 7);

	/* 8. Proto v2 max 10 fingers (full 84-byte packet) */
	memset(buf, 0, sizeof(buf));
	buf[1] = 0x2a;
	for (i = 0; i < 10; ++i)
		put_pt_pv2(buf + 4 + i * 8, FT3383_EVENT_CONTACT, (u8)i,
			   (u16)(i * 100), (u16)(i * 110), (u8)(i + 1));
	assert(ft3383_decode_touch(buf, sizeof(buf), false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == 0);
	assert(f.count == 10);
	assert(f.points[9].id == 9 && f.points[9].x == 900 && f.points[9].y == 990);

	/* 9. Invalid proto (0xff idle read), short buffer, bad count, bad id */
	buf[1] = 0xff;
	assert(ft3383_decode_touch(buf, sizeof(buf), false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == -EPROTO);
	buf[1] = 0x22;
	assert(ft3383_decode_touch(buf, 19, false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == -EMSGSIZE);
	buf[1] = 0x2b;
	assert(ft3383_decode_touch(buf, sizeof(buf), false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == -EPROTO);
	buf[1] = 0x21;
	put_pt_pv2(buf + 4, FT3383_EVENT_DOWN, 10, 100, 100, 5);
	assert(ft3383_decode_touch(buf, sizeof(buf), false, false, false,
				   FT3383_MAX_X, FT3383_MAX_Y, &f) == -EPROTO);

	puts("test_ft3383: ALL 9 CASES PASSED");
	return 0;
}
