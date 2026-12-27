/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef TITAN2_ELITE_CST76XX_CORE_H
#define TITAN2_ELITE_CST76XX_CORE_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#endif

#define CST76XX_REG_READ_REPORT		0xd0070000U
#define CST76XX_REG_ACK_REPORT		0xd00002abU
#define CST76XX_SUM16_SEED		0x55U
#define CST76XX_HEADER_LEN		9U
#define CST76XX_POINT_SIZE		5U
#define CST76XX_MAX_POINTS		10U
#define CST76XX_MAX_BUF_LEN		(4U + CST76XX_MAX_POINTS * CST76XX_POINT_SIZE)

#define CST76XX_PKT_TYPE_PROX		0xe0U
#define CST76XX_PKT_TYPE_GESTURE	0xf0U
#define CST76XX_PKT_TYPE_TOUCH		0xffU

#define CST76XX_TP_MAX_X		1080U
#define CST76XX_TP_MAX_Y		600U
#define CST76XX_TP_RES_X		15U
#define CST76XX_TP_RES_Y		15U

struct cst76xx_point {
	bool active;
	u8 id;
	u16 x;
	u16 y;
	u8 pressure;
};

struct cst76xx_frame {
	bool valid_touch;
	u8 count;
	struct cst76xx_point points[CST76XX_MAX_POINTS];
};

u16 cst76xx_sum16(u16 seed, const u8 *buf, u32 len);
int cst76xx_header_count(const u8 header[CST76XX_HEADER_LEN]);
int cst76xx_decode_frame(const u8 *buf, u32 buf_len, u16 max_x, u16 max_y,
			 struct cst76xx_frame *out);

#endif /* TITAN2_ELITE_CST76XX_CORE_H */
