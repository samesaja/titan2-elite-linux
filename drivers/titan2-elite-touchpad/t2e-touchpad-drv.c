// SPDX-License-Identifier: GPL-2.0-only
/*
 * Unihertz Titan 2 Elite keyboard capacitive touchpad driver
 * (Hynitron CST76xx on I2C2 @ 0x5b, 1080x600).
 *
 * DT node: /soc/i2c@11c22000/kb_touch@5b
 * GPIOs: reset=GPIO4, irq=GPIO75, tpad=GPIO59
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/kstrtox.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/sysfs.h>

#include "cst76xx-core.h"

#define TOUCHPAD_NAME	"titan2-elite-touchpad"
#define TOUCHPAD_ADDR	0x5b

static bool debug_raw;
module_param(debug_raw, bool, 0644);
MODULE_PARM_DESC(debug_raw, "Log ratelimited raw I2C touchpad frames");

struct titan2_elite_tp {
	struct i2c_client *client;
	struct input_dev *input;
	struct gpio_desc *reset;
	struct gpio_desc *irq_gpio;
	struct gpio_desc *tpad_gpio;
	struct mutex lock;
	int irq;
	bool sleeping;
	bool stopping;
};

static int tp_write_be32(struct i2c_client *client, u32 reg)
{
	u8 cmd[4] = {
		(u8)(reg >> 24),
		(u8)(reg >> 16),
		(u8)(reg >> 8),
		(u8)(reg & 0xffu),
	};
	int ret = i2c_master_send(client, (const char *)cmd, sizeof(cmd));

	if (ret == (int)sizeof(cmd))
		return 0;
	return ret < 0 ? ret : -EIO;
}

static int tp_read_reg_be32(struct i2c_client *client, u32 reg, u8 *out, u16 len)
{
	u8 cmd[4] = {
		(u8)(reg >> 24),
		(u8)(reg >> 16),
		(u8)(reg >> 8),
		(u8)(reg & 0xffu),
	};
	struct i2c_msg msgs[2] = {
		{ .addr = client->addr, .flags = 0, .len = sizeof(cmd), .buf = cmd },
		{ .addr = client->addr, .flags = I2C_M_RD, .len = len, .buf = out },
	};
	int ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));

	if (ret == (int)ARRAY_SIZE(msgs))
		return 0;
	return ret < 0 ? ret : -EIO;
}

static int tp_read_raw(struct i2c_client *client, u8 *out, u16 len)
{
	int ret = i2c_master_recv(client, (char *)out, len);

	if (ret == (int)len)
		return 0;
	return ret < 0 ? ret : -EIO;
}

static void tp_hw_reset(struct titan2_elite_tp *tp)
{
	if (!tp->reset)
		return;
	gpiod_set_value_cansleep(tp->reset, 0);
	msleep(20);
	gpiod_set_value_cansleep(tp->reset, 1);
	msleep(60);
}

static void tp_release_all_locked(struct titan2_elite_tp *tp)
{
	unsigned int i;

	if (!tp->input)
		return;
	for (i = 0; i < CST76XX_MAX_POINTS; ++i) {
		input_mt_slot(tp->input, i);
		input_mt_report_slot_state(tp->input, MT_TOOL_FINGER, false);
	}
	input_mt_sync_frame(tp->input);
	input_sync(tp->input);
}

static irqreturn_t tp_irq_thread(int irq, void *ctx)
{
	struct titan2_elite_tp *tp = ctx;
	u8 buf[CST76XX_MAX_BUF_LEN] = { 0 };
	struct cst76xx_frame frame;
	bool seen[CST76XX_MAX_POINTS] = { false };
	int cnt, ret;
	u32 frame_len;
	unsigned int i;

	mutex_lock(&tp->lock);
	if (tp->stopping || tp->sleeping) {
		mutex_unlock(&tp->lock);
		return IRQ_HANDLED;
	}

	ret = tp_read_reg_be32(tp->client, CST76XX_REG_READ_REPORT, buf,
			       CST76XX_HEADER_LEN);
	if (ret) {
		dev_dbg(&tp->client->dev, "header read failed: %d\n", ret);
		goto out;
	}

	cnt = cst76xx_header_count(buf);
	if (cnt < 0)
		goto ack;
	if (cnt >= 2) {
		u16 extra = (u16)(cnt * CST76XX_POINT_SIZE - CST76XX_POINT_SIZE);

		ret = tp_read_raw(tp->client, buf + CST76XX_HEADER_LEN, extra);
		if (ret)
			goto ack;
	}

	frame_len = (u32)(CST76XX_HEADER_LEN +
			  (cnt >= 2 ? (cnt - 1) * CST76XX_POINT_SIZE : 0));
	ret = cst76xx_decode_frame(buf, frame_len,
				   CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, &frame);
	if (debug_raw)
		dev_info_ratelimited(&tp->client->dev,
				     "raw[14]=%*ph ret=%d valid=%d cnt=%u\n",
				     14, buf, ret, frame.valid_touch, frame.count);
	if (!ret && frame.valid_touch) {
		for (i = 0; i < frame.count; ++i) {
			const struct cst76xx_point *pt = &frame.points[i];

			if (!pt->active)
				continue;
			seen[pt->id] = true;
			input_mt_slot(tp->input, pt->id);
			input_mt_report_slot_state(tp->input, MT_TOOL_FINGER, true);
			input_report_abs(tp->input, ABS_MT_POSITION_X, pt->x);
			input_report_abs(tp->input, ABS_MT_POSITION_Y, pt->y);
			input_report_abs(tp->input, ABS_MT_TOUCH_MAJOR, pt->pressure);
		}
		for (i = 0; i < CST76XX_MAX_POINTS; ++i) {
			if (!seen[i]) {
				input_mt_slot(tp->input, i);
				input_mt_report_slot_state(tp->input, MT_TOOL_FINGER, false);
			}
		}
		input_mt_sync_frame(tp->input);
		input_sync(tp->input);
	}

ack:
	/* Mandatory ACK to clear INT line on Hynitron CST76xx. */
	tp_write_be32(tp->client, CST76XX_REG_ACK_REPORT);
out:
	mutex_unlock(&tp->lock);
	return IRQ_HANDLED;
}

static ssize_t sleep_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct titan2_elite_tp *tp = dev_get_drvdata(dev);
	bool sleeping;

	mutex_lock(&tp->lock);
	sleeping = tp->sleeping;
	mutex_unlock(&tp->lock);
	return sysfs_emit(buf, "%u\n", sleeping ? 1U : 0U);
}

static ssize_t sleep_store(struct device *dev, struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct titan2_elite_tp *tp = dev_get_drvdata(dev);
	bool sleep;
	int ret;

	ret = kstrtobool(buf, &sleep);
	if (ret)
		return ret;

	mutex_lock(&tp->lock);
	if (sleep == tp->sleeping) {
		mutex_unlock(&tp->lock);
		return count;
	}
	tp->sleeping = sleep;
	if (sleep) {
		disable_irq(tp->irq);
		tp_release_all_locked(tp);
		if (tp->reset)
			gpiod_set_value_cansleep(tp->reset, 0);
	} else {
		tp_hw_reset(tp);
		enable_irq(tp->irq);
	}
	mutex_unlock(&tp->lock);
	return count;
}
static DEVICE_ATTR_RW(sleep);

static struct attribute *tp_attrs[] = {
	&dev_attr_sleep.attr,
	NULL,
};
ATTRIBUTE_GROUPS(tp);

static void tp_stop(void *ctx)
{
	struct titan2_elite_tp *tp = ctx;

	mutex_lock(&tp->lock);
	tp->stopping = true;
	mutex_unlock(&tp->lock);
}

static int titan2_elite_tp_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct titan2_elite_tp *tp;
	struct input_dev *input;
	int ret;

	if (client->addr != TOUCHPAD_ADDR)
		return -ENODEV;
	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -EOPNOTSUPP;

	tp = devm_kzalloc(dev, sizeof(*tp), GFP_KERNEL);
	if (!tp)
		return -ENOMEM;
	tp->client = client;
	mutex_init(&tp->lock);

	tp->reset = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(tp->reset))
		return PTR_ERR(tp->reset);
	tp->tpad_gpio = devm_gpiod_get_optional(dev, "tpad", GPIOD_OUT_HIGH);
	if (IS_ERR(tp->tpad_gpio))
		return PTR_ERR(tp->tpad_gpio);

	tp->irq = client->irq;
	if (tp->irq <= 0) {
		tp->irq_gpio = devm_gpiod_get(dev, "irq", GPIOD_IN);
		if (IS_ERR(tp->irq_gpio))
			return dev_err_probe(dev, PTR_ERR(tp->irq_gpio), "irq GPIO missing\n");
		tp->irq = gpiod_to_irq(tp->irq_gpio);
		if (tp->irq < 0)
			return tp->irq;
	}

	tp_hw_reset(tp);

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	input->name = TOUCHPAD_NAME;
	input->id.bustype = BUS_I2C;
	input->id.vendor = 0x2c68;
	input->id.product = 0x7600;

	input_set_capability(input, EV_KEY, BTN_LEFT);
	input_set_abs_params(input, ABS_X, 0, CST76XX_TP_MAX_X - 1, 0, 0);
	input_set_abs_params(input, ABS_Y, 0, CST76XX_TP_MAX_Y - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, CST76XX_TP_MAX_X - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, CST76XX_TP_MAX_Y - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	input_abs_set_res(input, ABS_X, CST76XX_TP_RES_X);
	input_abs_set_res(input, ABS_Y, CST76XX_TP_RES_Y);
	input_abs_set_res(input, ABS_MT_POSITION_X, CST76XX_TP_RES_X);
	input_abs_set_res(input, ABS_MT_POSITION_Y, CST76XX_TP_RES_Y);
	ret = input_mt_init_slots(input, CST76XX_MAX_POINTS,
				  INPUT_MT_POINTER | INPUT_MT_DROP_UNUSED);
	if (ret)
		return ret;
	ret = input_register_device(input);
	if (ret)
		return ret;
	tp->input = input;

	i2c_set_clientdata(client, tp);
	ret = devm_add_action_or_reset(dev, tp_stop, tp);
	if (ret)
		return ret;

	ret = devm_request_threaded_irq(dev, tp->irq, NULL, tp_irq_thread,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					TOUCHPAD_NAME, tp);
	if (ret)
		return ret;

	dev_info(dev, "CST76xx keyboard touchpad ready on i2c@0x%02x (%ux%u, pointer, irq %d)\n",
		 client->addr, CST76XX_TP_MAX_X, CST76XX_TP_MAX_Y, tp->irq);
	return 0;
}

static const struct of_device_id tp_of_match[] = {
	{ .compatible = "kb_touch" },
	{ .compatible = "hynitron,cst76xx-pad" },
	{}
};
MODULE_DEVICE_TABLE(of, tp_of_match);

static const struct i2c_device_id tp_id[] = {
	{ "t2e-touchpad" },
	{}
};
MODULE_DEVICE_TABLE(i2c, tp_id);

static struct i2c_driver titan2_elite_tp_driver = {
	.probe = titan2_elite_tp_probe,
	.driver = {
		.name = TOUCHPAD_NAME,
		.of_match_table = tp_of_match,
		.dev_groups = tp_groups,
	},
	.id_table = tp_id,
};
module_i2c_driver(titan2_elite_tp_driver);

MODULE_DESCRIPTION("Unihertz Titan 2 Elite CST76xx keyboard touchpad (I2C2 @ 0x5b)");
MODULE_LICENSE("GPL");
