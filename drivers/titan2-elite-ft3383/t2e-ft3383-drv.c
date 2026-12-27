// SPDX-License-Identifier: GPL-2.0-only
/*
 * Unihertz Titan 2 Elite front touchscreen driver (FocalTech FT3383 on SPI3).
 *
 * DT node: /soc/spi3@11013000/focaltech@0 (compatible = "focaltech,fts")
 * Pins: irq=GPIO7, reset=GPIO6, iovcc=GPIO119, vdd=mt6369_vtp, max 6 MHz
 * Stock FT3383.ko ignores focaltech,swap-xy and flips X/Y by 180 deg.
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/regulator/consumer.h>
#include <linux/spi/spi.h>

#include "ft3383-core.h"

#define FT3383_DRV_NAME "titan2-elite-ft3383"
#define FT3383_SPI_DUMMY_LEN 3U
#define FT3383_SPI_CRC_LEN 2U
#define FT3383_REG_CHIP_ID_L 0x9f

static bool swap_xy;
module_param(swap_xy, bool, 0644);
MODULE_PARM_DESC(swap_xy, "Swap X and Y coordinates (default: false, matches stock FT3383.ko)");

static bool invert_x = true;
module_param(invert_x, bool, 0644);
MODULE_PARM_DESC(invert_x, "Invert X axis (default: true, matches stock 180-deg flip)");

static bool invert_y = true;
module_param(invert_y, bool, 0644);
MODULE_PARM_DESC(invert_y, "Invert Y axis (default: true, matches stock 180-deg flip)");

static bool debug_raw;
module_param(debug_raw, bool, 0644);
MODULE_PARM_DESC(debug_raw, "Log ratelimited raw SPI touch frames");

struct titan2_ft3383 {
	struct spi_device *spi;
	struct input_dev *input;
	struct gpio_desc *reset;
	struct gpio_desc *iovcc;
	struct gpio_desc *irq_gpio;
	struct regulator *vdd;
	struct mutex lock;
	int irq;
	u8 tx[FT3383_SPI_HDR_LEN + FT3383_SPI_DUMMY_LEN + FT3383_TOUCH_BUF_LEN + FT3383_SPI_CRC_LEN];
	u8 rx[FT3383_SPI_HDR_LEN + FT3383_SPI_DUMMY_LEN + FT3383_TOUCH_BUF_LEN + FT3383_SPI_CRC_LEN];
};

static int ft3383_spi_read(struct titan2_ft3383 *ts, u8 reg, u8 *out, u16 len)
{
	struct spi_transfer xfer;
	struct spi_message msg;
	u32 total = FT3383_SPI_HDR_LEN + FT3383_SPI_DUMMY_LEN + len + FT3383_SPI_CRC_LEN;
	int ret;

	if (total > sizeof(ts->tx))
		return -EMSGSIZE;

	memset(ts->tx, 0, total);
	memset(ts->rx, 0, total);
	ft3383_build_read_cmd(reg, len, ts->tx);

	memset(&xfer, 0, sizeof(xfer));
	xfer.tx_buf = ts->tx;
	xfer.rx_buf = ts->rx;
	xfer.len = total;

	spi_message_init(&msg);
	spi_message_add_tail(&xfer, &msg);
	ret = spi_sync(ts->spi, &msg);
	if (ret)
		return ret;

	memcpy(out, ts->rx + FT3383_SPI_HDR_LEN + FT3383_SPI_DUMMY_LEN, len);
	return 0;
}

static irqreturn_t ft3383_irq_thread(int irq, void *ctx)
{
	struct titan2_ft3383 *ts = ctx;
	u8 buf[FT3383_TOUCH_BUF_LEN];
	struct ft3383_frame frame;
	bool seen[FT3383_MAX_POINTS] = { false };
	unsigned int i;
	int ret;

	mutex_lock(&ts->lock);
	ret = ft3383_spi_read(ts, FT3383_REG_TOUCH_DATA, buf, sizeof(buf));
	if (ret) {
		dev_dbg(&ts->spi->dev, "spi read err %d\n", ret);
		goto out;
	}

	ret = ft3383_decode_touch(buf, sizeof(buf), swap_xy, invert_x, invert_y,
				  FT3383_MAX_X, FT3383_MAX_Y, &frame);
	if (debug_raw)
		dev_info_ratelimited(&ts->spi->dev,
				     "raw[16]=%*ph ret=%d proto=%u cnt=%u\n",
				     16, buf, ret, frame.protocol, frame.count);
	if (!ret) {
		for (i = 0; i < frame.count; ++i) {
			const struct ft3383_point *pt = &frame.points[i];

			if (!pt->active)
				continue;
			seen[pt->id] = true;
			input_mt_slot(ts->input, pt->id);
			input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, true);
			input_report_abs(ts->input, ABS_MT_POSITION_X, pt->x);
			input_report_abs(ts->input, ABS_MT_POSITION_Y, pt->y);
			input_report_abs(ts->input, ABS_MT_TOUCH_MAJOR, pt->area);
			input_report_abs(ts->input, ABS_MT_PRESSURE, pt->pressure);
		}
		for (i = 0; i < FT3383_MAX_POINTS; ++i) {
			if (!seen[i]) {
				input_mt_slot(ts->input, i);
				input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, false);
			}
		}
		input_mt_sync_frame(ts->input);
		input_sync(ts->input);
	}
out:
	mutex_unlock(&ts->lock);
	return IRQ_HANDLED;
}

static int ft3383_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct titan2_ft3383 *ts;
	struct input_dev *input;
	struct pinctrl *pctl;
	struct pinctrl_state *cs_state;
	u8 id_h = 0, id_l = 0, status = 0;
	int attempt, ret;

	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;
	ts->spi = spi;
	mutex_init(&ts->lock);

	spi->mode = SPI_MODE_0;
	spi->bits_per_word = 8;
	spi->max_speed_hz = 2000000;
	ret = spi_setup(spi);
	if (ret)
		return ret;

	ts->reset = devm_gpiod_get_optional(dev, "focaltech,reset", GPIOD_OUT_LOW);
	if (IS_ERR(ts->reset))
		return PTR_ERR(ts->reset);
	ts->iovcc = devm_gpiod_get_optional(dev, "focaltech,iovcc", GPIOD_OUT_HIGH);
	if (IS_ERR(ts->iovcc))
		return PTR_ERR(ts->iovcc);

	if (ts->reset)
		gpiod_set_value_cansleep(ts->reset, 0);
	msleep(10);
	if (ts->iovcc)
		gpiod_set_value_cansleep(ts->iovcc, 1);
	msleep(10);

	pctl = devm_pinctrl_get(dev);
	if (!IS_ERR(pctl)) {
		cs_state = pinctrl_lookup_state(pctl, "focaltech_spi3_cs_as_spi3_cs");
		if (!IS_ERR(cs_state))
			pinctrl_select_state(pctl, cs_state);
	}

	if (ts->reset)
		gpiod_set_value_cansleep(ts->reset, 1);

	ts->irq = spi->irq;
	if (ts->irq <= 0) {
		ts->irq_gpio = devm_gpiod_get(dev, "focaltech,irq", GPIOD_IN);
		if (IS_ERR(ts->irq_gpio))
			return dev_err_probe(dev, PTR_ERR(ts->irq_gpio), "irq GPIO missing\n");
		ts->irq = gpiod_to_irq(ts->irq_gpio);
		if (ts->irq < 0)
			return ts->irq;
	}

	for (attempt = 0; attempt < 5; attempt++) {
		msleep(200);
		ret = ft3383_spi_read(ts, FT3383_REG_CHIP_ID_H, &id_h, 1);
		if (!ret) {
			status = ts->rx[3];
			if (attempt == 0 || id_h != 0x55)
				dev_info(dev, "probe[%d] reg 0xa3 rx[10]: %*ph\n", attempt, 10, ts->rx);
		}
		ret = ft3383_spi_read(ts, FT3383_REG_CHIP_ID_L, &id_l, 1);
		if (!ret && (attempt == 0 || id_l != 0x72))
			dev_info(dev, "probe[%d] reg 0x9f rx[10]: %*ph\n", attempt, 10, ts->rx);
		if (!ret && id_h == 0x55 && id_l == 0x72)
			break;
	}
	dev_info(dev, "FT3383 chip id = 0x%02x%02x (status=0x%02x, ret=%d, attempts=%d)\n",
		 id_h, id_l, status, ret, attempt < 5 ? attempt + 1 : 5);

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	input->name = FT3383_DRV_NAME;
	input->id.bustype = BUS_SPI;
	input->id.vendor = 0x2808;
	input->id.product = 0x3383;

	input_set_abs_params(input, ABS_MT_POSITION_X, 0, FT3383_MAX_X - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, FT3383_MAX_Y - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	input_set_abs_params(input, ABS_MT_PRESSURE, 0, 255, 0, 0);
	ret = input_mt_init_slots(input, FT3383_MAX_POINTS,
				  INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (ret)
		return ret;
	ret = input_register_device(input);
	if (ret)
		return ret;
	ts->input = input;

	spi_set_drvdata(spi, ts);
	ret = devm_request_threaded_irq(dev, ts->irq, NULL, ft3383_irq_thread,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					FT3383_DRV_NAME, ts);
	if (ret)
		return ret;

	dev_info(dev, "FT3383 front touch ready (%ux%u, swap_xy=%d, invert_x=%d, invert_y=%d, irq=%d)\n",
		 FT3383_MAX_X, FT3383_MAX_Y, swap_xy, invert_x, invert_y, ts->irq);
	return 0;
}

static const struct of_device_id ft3383_of_match[] = {
	{ .compatible = "focaltech,fts" },
	{ .compatible = "focaltech,ft3383" },
	{}
};
MODULE_DEVICE_TABLE(of, ft3383_of_match);

static const struct spi_device_id ft3383_id[] = {
	{ "fts", 0 },
	{ "ft3383" },
	{}
};
MODULE_DEVICE_TABLE(spi, ft3383_id);

static struct spi_driver titan2_ft3383_driver = {
	.probe = ft3383_probe,
	.driver = {
		.name = FT3383_DRV_NAME,
		.of_match_table = ft3383_of_match,
	},
	.id_table = ft3383_id,
};
module_spi_driver(titan2_ft3383_driver);

MODULE_DESCRIPTION("Unihertz Titan 2 Elite FocalTech FT3383 SPI3 touchscreen");
MODULE_LICENSE("GPL");
