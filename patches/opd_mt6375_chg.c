// SPDX-License-Identifier: GPL-2.0
/*
 * OPD2407: minimal MT6375 charger control without the vendor charger stack.
 *
 * The stock mt6375-charger.ko needs the TCPC (Type-C) stack and runs BC1.2
 * detection on D+/D-, which would disturb the USB gadget link our root
 * filesystem runs over. This module only borrows the MT6375 regmap (already
 * set up by mt6375.ko) and exposes a few charger registers:
 *
 *   /sys/module/opd_mt6375_chg/parameters/
 *     aicr_ma   rw  input current limit, 100..max_aicr_ma (25 mA steps)
 *     ichg_ma   rw  fast-charge current, 300..max_ichg_ma (50 mA steps)
 *     chg_en    rw  charging enable (CHG_EN); input power still feeds the system
 *     cv_mv     ro  charge voltage (left as configured by the bootloader)
 *     mivr_mv   ro  input voltage regulation (VBUS droop protection)
 *     state     ro  charger state machine, CHG_EN, HZ, watchdog
 *     wdt_kick  wo  write 1 to kick the charger watchdog (if enabled)
 *     hz        rw  high-impedance mode (HZ): input power off, the system runs from the battery while
 *                   USB data keeps working (lets the fuel gauge measure the full drain with USB attached)
 *
 * Nothing is written at load time.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#define REG_TOP1	0x120	/* bit0 CHG_EN, bit3 HZ */
#define REG_AICR	0x122	/* bits0-6: 100 + 25 * (reg - 2) mA, bit7 ILIM_EN */
#define REG_MIVR	0x123	/* bits0-6: 3900 + 100 * reg mV */
#define REG_VCHG	0x125	/* bits0-6: 3900 + 10 * reg mV */
#define REG_ICHG	0x126	/* bits0-5: 300 + 50 * (reg - 6) mA */
#define REG_WDT		0x12A	/* bits0-1 timeout, bit2 RST, bit3 EN */
#define REG_STAT	0x134	/* bits0-3 charger state */

static unsigned int max_aicr_ma = 1500;
module_param(max_aicr_ma, uint, 0644);
MODULE_PARM_DESC(max_aicr_ma, "upper bound accepted for aicr_ma (default 1500)");
static unsigned int max_ichg_ma = 3000;
module_param(max_ichg_ma, uint, 0644);
MODULE_PARM_DESC(max_ichg_ma, "upper bound accepted for ichg_ma (default 3000)");

static struct regmap *rmap;

static const char *const stat_names[16] = {
	"sleep", "vbus-ready", "trickle", "pre-charge", "fast-charge", "end-of-charge",
	"background", "done", "fault", "9", "10", "11", "12", "13", "14", "otg",
};

static int rd(unsigned int reg, unsigned int *val)
{
	return rmap ? regmap_read(rmap, reg, val) : -ENODEV;
}

/* ---- aicr_ma ---- */
static int aicr_get(char *buf, const struct kernel_param *kp)
{
	unsigned int v; int ret = rd(REG_AICR, &v);
	if (ret)
		return ret;
	v &= 0x7f;
	return sysfs_emit(buf, "%u\n", v < 2 ? 100 : 100 + 25 * (v - 2));
}
static int aicr_set(const char *val, const struct kernel_param *kp)
{
	unsigned int ma, reg; int ret = kstrtouint(val, 0, &ma);
	if (ret)
		return ret;
	if (!rmap)
		return -ENODEV;
	ma = clamp(ma, 100u, min(max_aicr_ma, 3225u));
	reg = (ma - 100) / 25 + 2;
	ret = regmap_update_bits(rmap, REG_AICR, 0x7f, reg);
	pr_info("opd_mt6375_chg: AICR -> %u mA\n", 100 + 25 * (reg - 2));
	return ret;
}
static const struct kernel_param_ops aicr_ops = { .get = aicr_get, .set = aicr_set };
module_param_cb(aicr_ma, &aicr_ops, NULL, 0644);

/* ---- ichg_ma ---- */
static int ichg_get(char *buf, const struct kernel_param *kp)
{
	unsigned int v; int ret = rd(REG_ICHG, &v);
	if (ret)
		return ret;
	v &= 0x3f;
	return sysfs_emit(buf, "%u\n", v < 6 ? 300 : 300 + 50 * (v - 6));
}
static int ichg_set(const char *val, const struct kernel_param *kp)
{
	unsigned int ma, reg; int ret = kstrtouint(val, 0, &ma);
	if (ret)
		return ret;
	if (!rmap)
		return -ENODEV;
	ma = clamp(ma, 300u, min(max_ichg_ma, 3150u));
	reg = (ma - 300) / 50 + 6;
	ret = regmap_update_bits(rmap, REG_ICHG, 0x3f, reg);
	pr_info("opd_mt6375_chg: ICHG -> %u mA\n", 300 + 50 * (reg - 6));
	return ret;
}
static const struct kernel_param_ops ichg_ops = { .get = ichg_get, .set = ichg_set };
module_param_cb(ichg_ma, &ichg_ops, NULL, 0644);

/* ---- read-only views ---- */
static int cv_get(char *buf, const struct kernel_param *kp)
{
	unsigned int v; int ret = rd(REG_VCHG, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", 3900 + 10 * (v & 0x7f));
}
static const struct kernel_param_ops cv_ops = { .get = cv_get };
module_param_cb(cv_mv, &cv_ops, NULL, 0444);

static int mivr_get(char *buf, const struct kernel_param *kp)
{
	unsigned int v; int ret = rd(REG_MIVR, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", 3900 + 100 * (v & 0x7f));
}
static const struct kernel_param_ops mivr_ops = { .get = mivr_get };
module_param_cb(mivr_mv, &mivr_ops, NULL, 0444);

static int state_get(char *buf, const struct kernel_param *kp)
{
	unsigned int top, stat, wdt, aicr; int ret;
	ret = rd(REG_TOP1, &top) ?: rd(REG_STAT, &stat) ?: rd(REG_WDT, &wdt) ?: rd(REG_AICR, &aicr);
	if (ret)
		return ret;
	return sysfs_emit(buf, "%s chg_en=%u hz=%u ilim_en=%u wdt_en=%u wdt_sel=%u\n",
			  stat_names[stat & 0xf], top & 1, (top >> 3) & 1, (aicr >> 7) & 1,
			  (wdt >> 3) & 1, wdt & 3);
}
static const struct kernel_param_ops state_ops = { .get = state_get };
module_param_cb(state, &state_ops, NULL, 0444);

/* ---- chg_en: software JEITA (the battery NTC is not wired to the charger TS pin) ---- */
static int chg_en_get(char *buf, const struct kernel_param *kp)
{
	unsigned int v; int ret = rd(REG_TOP1, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", v & 1);
}
static int chg_en_set(const char *val, const struct kernel_param *kp)
{
	bool en; int ret = kstrtobool(val, &en);
	if (ret)
		return ret;
	if (!rmap)
		return -ENODEV;
	pr_info("opd_mt6375_chg: charging %s\n", en ? "enabled" : "disabled");
	return regmap_update_bits(rmap, REG_TOP1, BIT(0), en ? BIT(0) : 0);
}
static const struct kernel_param_ops chg_en_ops = { .get = chg_en_get, .set = chg_en_set };
module_param_cb(chg_en, &chg_en_ops, NULL, 0644);

static int hz_get(char *buf, const struct kernel_param *kp)
{
	unsigned int v; int ret = rd(REG_TOP1, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", (v >> 3) & 1);
}
static int hz_set(const char *val, const struct kernel_param *kp)
{
	bool en; int ret = kstrtobool(val, &en);
	if (ret)
		return ret;
	if (!rmap)
		return -ENODEV;
	pr_info("opd_mt6375_chg: HZ %s\n", en ? "on (input off)" : "off");
	return regmap_update_bits(rmap, REG_TOP1, BIT(3), en ? BIT(3) : 0);
}
static const struct kernel_param_ops hz_ops = { .get = hz_get, .set = hz_set };
module_param_cb(hz, &hz_ops, NULL, 0644);

static int wdt_kick_set(const char *val, const struct kernel_param *kp)
{
	return rmap ? regmap_update_bits(rmap, REG_WDT, BIT(2), BIT(2)) : -ENODEV;
}
static const struct kernel_param_ops wdt_kick_ops = { .set = wdt_kick_set };
module_param_cb(wdt_kick, &wdt_kick_ops, NULL, 0200);

static int __init opd_chg_init(void)
{
	struct device_node *np;
	struct platform_device *pdev;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6375-chg");
	if (!np)
		return -ENODEV;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return -EPROBE_DEFER;
	rmap = pdev->dev.parent ? dev_get_regmap(pdev->dev.parent, NULL) : NULL;
	put_device(&pdev->dev);
	if (!rmap) {
		pr_err("opd_mt6375_chg: MT6375 regmap not available (mt6375.ko/i2c-mt65xx loaded?)\n");
		return -EPROBE_DEFER;
	}
	pr_info("opd_mt6375_chg: attached to MT6375 charger registers\n");
	return 0;
}
module_init(opd_chg_init);

static void __exit opd_chg_exit(void) { }
module_exit(opd_chg_exit);

MODULE_DESCRIPTION("OPD2407 minimal MT6375 charger register control");
MODULE_LICENSE("GPL");
