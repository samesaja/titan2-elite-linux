// SPDX-License-Identifier: GPL-2.0-only
#define pr_fmt(fmt) "t2e-touch-rail-vtp: " fmt

#include <linux/delay.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/string.h>

#define CONTROLLER_PATH "/soc/spmi@1cc04000"

#define PMIF_IRQ_FLAG(bank) (0x428 + (bank) * 0x10)
#define PMIF_ACC 0x880
#define PMIF_WDATA 0x884
#define PMIF_RDATA 0x894
#define PMIF_VLDCLR 0x8a4
#define PMIF_STA 0x8a8
#define PMIF_FSM(sta) (((sta) >> 1) & 7)
#define FSM_IDLE 0
#define FSM_VALID 6
#define ACC_EXT_LONG (3U << 30)
#define ACC_WRITE BIT(29)
#define MASTER_STA 0x008
#define MASTER_BUSY BIT(0)
#define WAIT_US 10
#define TIMEOUT_US 10000

#define SID_MT6369 5
#define REG_SWCID 0x000b
#define SWCID_MT6369 0x69
#define REG_VTP_EN 0x1c15
#define VTP_EN_BIT BIT(0)
#define REG_VTP_VOCAL 0x1da4
#define REG_VTP_VOSEL 0x1da5
#define VTP_VOSEL_MASK 0xf
#define VTP_VOSEL_2V8 9
#define VTP_RAMP_US 1000

static bool enable;
module_param(enable, bool, 0444);
MODULE_PARM_DESC(enable, "Turn MT6369 VTP rail on at 2.8 V (default: false = read-only)");

static void __iomem *pmif_base;
static void __iomem *master_base;

static bool right_device(void)
{
	struct device_node *root = of_find_node_by_path("/");
	const char *model = NULL;
	bool ok = false;

	if (!root)
		return false;
	if (of_device_is_compatible(root, "agold,hw_info") &&
	    !of_property_read_string(root, "model", &model) &&
	    !strcmp(model, "MT6878"))
		ok = true;
	of_node_put(root);
	return ok;
}

static int events_clean(void)
{
	unsigned int bank;

	for (bank = 0; bank < 5; bank++) {
		u32 flg = readl(pmif_base + PMIF_IRQ_FLAG(bank));

		if (flg) {
			pr_err("PMIF IRQ flag bank %u = 0x%08x\n", bank, flg);
			return -EIO;
		}
	}
	return 0;
}

static int wait_fsm(unsigned int state, bool before)
{
	unsigned int waited;
	u32 fsm;
	int ret;

	for (waited = 0; waited <= TIMEOUT_US; waited += WAIT_US) {
		ret = events_clean();
		if (ret)
			return ret;
		fsm = PMIF_FSM(readl(pmif_base + PMIF_STA));
		if (fsm == state)
			return 0;
		if (before && fsm == FSM_VALID)
			return -EBUSY;
		udelay(WAIT_US);
	}
	return -ETIMEDOUT;
}

static int pmic_transact(u16 addr, bool write, u8 value, u8 *out)
{
	int ret;

	ret = wait_fsm(FSM_IDLE, true);
	if (!ret && (readl(master_base + MASTER_STA) & MASTER_BUSY))
		ret = -EBUSY;
	if (!ret) {
		if (write) {
			writel(value, pmif_base + PMIF_WDATA);
			writel(ACC_EXT_LONG | ACC_WRITE | (SID_MT6369 << 24) | addr,
			       pmif_base + PMIF_ACC);
			ret = wait_fsm(FSM_IDLE, false);
		} else {
			writel(ACC_EXT_LONG | (SID_MT6369 << 24) | addr,
			       pmif_base + PMIF_ACC);
			ret = wait_fsm(FSM_VALID, false);
			if (!ret) {
				*out = readl(pmif_base + PMIF_RDATA) & 0xff;
				ret = events_clean();
			}
			if (!ret) {
				writel(1, pmif_base + PMIF_VLDCLR);
				ret = wait_fsm(FSM_IDLE, false);
			}
		}
	}
	return ret;
}

static int pmic_read(u16 addr, u8 *out)
{
	return pmic_transact(addr, false, 0, out);
}

static int pmic_write(u16 addr, u8 value)
{
	return pmic_transact(addr, true, value, NULL);
}

static int read_rail(u8 *en, u8 *vocal, u8 *vosel)
{
	return pmic_read(REG_VTP_EN, en) ?: pmic_read(REG_VTP_VOCAL, vocal) ?:
	       pmic_read(REG_VTP_VOSEL, vosel);
}

static int __init t2e_vtp_init(void)
{
	struct device_node *np = NULL;
	struct platform_device *pdev = NULL;
	u8 id = 0, en = 0, vocal = 0, vosel = 0;
	int ret;

	if (!right_device())
		return -ENODEV;

	np = of_find_node_by_path(CONTROLLER_PATH);
	if (!np || !of_device_is_compatible(np, "mediatek,mt6878-spmi")) {
		pr_err("missing mediatek,mt6878-spmi node\n");
		ret = -ENODEV;
		goto out_put;
	}
	pdev = of_find_device_by_node(np);
	if (!pdev) {
		pr_err("missing spmi platform_device\n");
		ret = -ENODEV;
		goto out_put;
	}
	if (pdev->dev.driver) {
		pr_err("spmi@1cc04000 already bound to driver %s\n", pdev->dev.driver->name);
		ret = -EBUSY;
		goto out_put;
	}

	pmif_base = of_iomap(np, 0);
	master_base = of_iomap(np, 1);
	if (!pmif_base || !master_base) {
		pr_err("of_iomap failed (pmif=%p master=%p)\n", pmif_base, master_base);
		ret = -ENOMEM;
		goto out_unmap;
	}

	ret = pmic_read(REG_SWCID, &id);
	if (ret) {
		pr_err("read SWCID failed: %d (PMIF_STA=0x%08x MASTER_STA=0x%08x)\n",
		       ret, readl(pmif_base + PMIF_STA), readl(master_base + MASTER_STA));
		goto out_unmap;
	}
	if (id != SWCID_MT6369) {
		pr_err("unexpected SWCID 0x%02x (expected 0x%02x)\n", id, SWCID_MT6369);
		ret = -ENODEV;
		goto out_unmap;
	}

	ret = read_rail(&en, &vocal, &vosel);
	if (ret) {
		pr_err("read VTP failed: %d\n", ret);
		goto out_unmap;
	}
	pr_info("MT6369 SWCID=0x%02x VTP before: en=0x%02x vocal=0x%02x vosel=0x%02x\n",
		id, en, vocal, vosel);

	if (enable) {
		if ((vosel & VTP_VOSEL_MASK) != VTP_VOSEL_2V8) {
			ret = pmic_write(REG_VTP_VOSEL, (vosel & ~VTP_VOSEL_MASK) | VTP_VOSEL_2V8);
			if (ret) {
				pr_err("write VTP_VOSEL failed: %d\n", ret);
				goto out_unmap;
			}
		}
		if (!(en & VTP_EN_BIT)) {
			ret = pmic_write(REG_VTP_EN, en | VTP_EN_BIT);
			if (ret) {
				pr_err("write VTP_EN failed: %d\n", ret);
				goto out_unmap;
			}
			usleep_range(VTP_RAMP_US, VTP_RAMP_US + 500);
		}
		ret = read_rail(&en, &vocal, &vosel);
		if (ret) {
			pr_err("readback VTP failed: %d\n", ret);
			goto out_unmap;
		}
		pr_info("MT6369 VTP after enable=1: en=0x%02x vocal=0x%02x vosel=0x%02x\n",
			en, vocal, vosel);
	}

	if (pdev)
		put_device(&pdev->dev);
	of_node_put(np);
	return 0;

out_unmap:
	if (master_base)
		iounmap(master_base);
	if (pmif_base)
		iounmap(pmif_base);
	master_base = NULL;
	pmif_base = NULL;
out_put:
	if (pdev)
		put_device(&pdev->dev);
	of_node_put(np);
	return ret;
}

static void __exit t2e_vtp_exit(void)
{
	if (master_base)
		iounmap(master_base);
	if (pmif_base)
		iounmap(pmif_base);
}

module_init(t2e_vtp_init);
module_exit(t2e_vtp_exit);

MODULE_DESCRIPTION("Titan 2 Elite standalone MT6369 VTP 2.8V touch rail helper");
MODULE_LICENSE("GPL");
