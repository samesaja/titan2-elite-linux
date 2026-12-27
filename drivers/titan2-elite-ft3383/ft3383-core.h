/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef TITAN2_ELITE_FT3383_CORE_H
#define TITAN2_ELITE_FT3383_CORE_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#endif

#define FT3383_SPI_OP_READ		0xa0U
#define FT3383_SPI_OP_WRITE		0x00U
#define FT3383_SPI_HDR_LEN		4U
#define FT3383_REG_CHIP_ID_H		0xa3U
#define FT3383_REG_TOUCH_DATA		0x01U
#define FT3383_MAX_POINTS		10U

#define FT3383_PROTO_V0			0U
#define FT3383_PROTO_V2			2U

#define FT3383_POINT_STRIDE		6U
#define FT3383_TOUCH_HEADER_LEN		2U

#define FT3383_PV2_HEADER_LEN		4U
#define FT3383_PV2_POINT_STRIDE		8U

#define FT3383_TOUCH_BUF_LEN		(FT3383_PV2_HEADER_LEN + FT3383_MAX_POINTS * FT3383_PV2_POINT_STRIDE)

#define FT3383_MAX_X			1080U
#define FT3383_MAX_Y			1200U

#define FT3383_EVENT_DOWN		0U
#define FT3383_EVENT_UP			1U
#define FT3383_EVENT_CONTACT		2U
#define FT3383_EVENT_NONE		3U

struct ft3383_point {
	bool active;
	u8 id;
	u8 event;
	u16 x;
	u16 y;
	u8 pressure;
	u8 area;
};

struct ft3383_frame {
	u8 protocol;
	u8 count;
	struct ft3383_point points[FT3383_MAX_POINTS];
};

void ft3383_build_read_cmd(u8 reg, u16 len, u8 cmd[FT3383_SPI_HDR_LEN]);
int ft3383_decode_touch(const u8 *buf, u32 buf_len, bool swap_xy,
			bool invert_x, bool invert_y,
			u16 max_x, u16 max_y, struct ft3383_frame *out);

#endif /* TITAN2_ELITE_FT3383_CORE_H */
