// SPDX-License-Identifier: GPL-2.0
/*
 * OPD2407: battery power_supply for native Linux without the MTK battery stack (mtk_battery /
 * mt6375-gauge need the battery daemon, nvram and the TCPC/charger framework).
 *
 * Hardware part: the MT6375 fuel-gauge ADC (sense resistor 2 mOhm, configured by LK) is read
 * directly through the MT6375 regmap (owned by mt6375.ko):
 *   - instant battery current (CIC1), LSB 0.610352 mA, + = charging
 *   - coulomb counter (CAR), LSB 0.085 uAh, + = charged
 * both scaled by car_tune (DT car-tune-value, permille).
 *
 * Policy part: state of charge, voltage, temperature and the charging state are computed by
 * opd-powerd (OCV + coulomb counting) and written to the module parameters below; the module
 * publishes them as the power supplies "battery" and "usb-in" (upower / desktop battery icons).
 *
 *   /sys/module/opd_battery/parameters/
 *     ibat_ma    ro  instant battery current (mA, + = charging)
 *     car_uah    ro  coulomb counter (uAh, + = charged, arbitrary zero)
 *     capacity   rw  0..100 %
 *     voltage_mv rw  battery voltage
 *     temp_dc    rw  battery temperature, 0.1 C
 *     status     rw  0 unknown, 1 charging, 2 discharging, 3 not charging, 4 full
 *     online     rw  USB input present
 *     full_mah   rw  full charge capacity (mAh)
 *     iavg_ma    rw  averaged battery current (mA, + = charging), reported as current_now/avg
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/delay.h>
#include <linux/mutex.h>

#define RG_FGADC_CON2		0x26F
#define FG_LATCHDATA_ST		BIT(7)
#define RG_FGADC_CON3		0x270
#define FG_SW_CLEAR		BIT(3)
#define FG_SW_READ_PRE		BIT(0)
#define RG_FGADC_CAR_CON0	0x278
#define RG_FGADC_CUR_CON0	0x2E7

static struct regmap *rmap;
static DEFINE_MUTEX(fg_lock);
static struct power_supply *bat_psy, *usb_psy;

static int car_tune = 980;
module_param(car_tune, int, 0644);
MODULE_PARM_DESC(car_tune, "current/charge correction, permille (DT car-tune-value * 10)");

static int capacity = -1, voltage_mv, temp_dc = 250, status, online, full_mah = 9510;
static int iavg_ma = INT_MIN;

/* latch the gauge registers, read @len bytes at @reg, release the latch */
static int fg_read(unsigned int reg, void *buf, size_t len)
{
	unsigned int v;
	int i, ret;

	if (!rmap)
		return -ENODEV;
	mutex_lock(&fg_lock);
	ret = regmap_read(rmap, RG_FGADC_CON3, &v);
	if (!ret && (v & (FG_SW_READ_PRE | FG_SW_CLEAR)))	/* stale latch: release first */
		regmap_update_bits(rmap, RG_FGADC_CON3, FG_SW_READ_PRE | FG_SW_CLEAR, 0);
	ret = regmap_update_bits(rmap, RG_FGADC_CON3, FG_SW_READ_PRE | FG_SW_CLEAR, FG_SW_READ_PRE);
	if (ret)
		goto out;
	for (i = 0; i < 10; i++) {
		udelay(100);
		if (!regmap_read(rmap, RG_FGADC_CON2, &v) && (v & FG_LATCHDATA_ST))
			break;
	}
	ret = regmap_raw_read(rmap, reg, buf, len);
	regmap_update_bits(rmap, RG_FGADC_CON3, FG_SW_READ_PRE | FG_SW_CLEAR, FG_SW_CLEAR);
	for (i = 0; i < 10; i++) {
		udelay(100);
		if (!regmap_read(rmap, RG_FGADC_CON2, &v) && !(v & FG_LATCHDATA_ST))
			break;
	}
	regmap_update_bits(rmap, RG_FGADC_CON3, FG_SW_CLEAR, 0);
out:
	mutex_unlock(&fg_lock);
	return ret;
}

static int fg_current_ua(int *ua)
{
	__le16 raw;
	int ret = fg_read(RG_FGADC_CUR_CON0, &raw, sizeof(raw));

	if (ret)
		return ret;
	*ua = (int)div_s64((s64)(s16)le16_to_cpu(raw) * 610352 * car_tune, 1000000);
	return 0;
}

static int fg_car_uah(s64 *uah)
{
	__le32 raw;
	u32 v;
	s64 c;
	int ret = fg_read(RG_FGADC_CAR_CON0, &raw, sizeof(raw));

	if (ret)
		return ret;
	v = le32_to_cpu(raw);
	c = v & 0x7fffffff;
	if (v & BIT(31))
		c -= 0x7fffffff;
	*uah = div_s64(c * 85 * car_tune, 1000000);
	return 0;
}

static int ibat_get(char *buf, const struct kernel_param *kp)
{
	int ua, ret = fg_current_ua(&ua);

	return ret ? ret : sysfs_emit(buf, "%d\n", ua / 1000);
}
static const struct kernel_param_ops ibat_ops = { .get = ibat_get };
module_param_cb(ibat_ma, &ibat_ops, NULL, 0444);

static int car_get(char *buf, const struct kernel_param *kp)
{
	s64 uah;
	int ret = fg_car_uah(&uah);

	return ret ? ret : sysfs_emit(buf, "%lld\n", uah);
}
static const struct kernel_param_ops car_ops = { .get = car_get };
module_param_cb(car_uah, &car_ops, NULL, 0444);

/* writable values: store and notify user space when something visible changed */
static int val_set(const char *val, const struct kernel_param *kp)
{
	int old = *(int *)kp->arg, ret = param_set_int(val, kp);

	if (ret)
		return ret;
	if (*(int *)kp->arg != old) {
		if (kp->arg == &online && usb_psy)
			power_supply_changed(usb_psy);
		else if ((kp->arg == &capacity || kp->arg == &status) && bat_psy)
			power_supply_changed(bat_psy);
	}
	return 0;
}
static const struct kernel_param_ops val_ops = { .set = val_set, .get = param_get_int };
module_param_cb(capacity, &val_ops, &capacity, 0644);
module_param_cb(voltage_mv, &val_ops, &voltage_mv, 0644);
module_param_cb(temp_dc, &val_ops, &temp_dc, 0644);
module_param_cb(status, &val_ops, &status, 0644);
module_param_cb(online, &val_ops, &online, 0644);
module_param_cb(full_mah, &val_ops, &full_mah, 0644);
module_param_cb(iavg_ma, &val_ops, &iavg_ma, 0644);

static const int status_map[] = {
	POWER_SUPPLY_STATUS_UNKNOWN, POWER_SUPPLY_STATUS_CHARGING, POWER_SUPPLY_STATUS_DISCHARGING,
	POWER_SUPPLY_STATUS_NOT_CHARGING, POWER_SUPPLY_STATUS_FULL,
};

static enum power_supply_property bat_props[] = {
	POWER_SUPPLY_PROP_STATUS, POWER_SUPPLY_PROP_PRESENT, POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CAPACITY, POWER_SUPPLY_PROP_VOLTAGE_NOW, POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CURRENT_AVG,
	POWER_SUPPLY_PROP_TEMP, POWER_SUPPLY_PROP_CHARGE_FULL, POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_NOW, POWER_SUPPLY_PROP_SCOPE,
};

static int bat_get(struct power_supply *psy, enum power_supply_property psp,
		   union power_supply_propval *val)
{
	int ua;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = status_map[(unsigned int)status < ARRAY_SIZE(status_map) ? status : 0];
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = 1;
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LIPO;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		if (capacity < 0)
			return -ENODATA;
		val->intval = clamp(capacity, 0, 100);
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		if (voltage_mv <= 0)
			return -ENODATA;
		val->intval = voltage_mv * 1000;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
	case POWER_SUPPLY_PROP_CURRENT_AVG:
		if (iavg_ma != INT_MIN) {	/* smoothed by opd-powerd: the instant value is very noisy */
			val->intval = iavg_ma * 1000;
			break;
		}
		if (fg_current_ua(&ua))
			return -ENODATA;
		val->intval = ua;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = temp_dc;
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL:
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN:
		val->intval = full_mah * 1000;
		break;
	case POWER_SUPPLY_PROP_CHARGE_NOW:
		if (capacity < 0)
			return -ENODATA;
		val->intval = full_mah * 10 * clamp(capacity, 0, 100);
		break;
	case POWER_SUPPLY_PROP_SCOPE:
		val->intval = POWER_SUPPLY_SCOPE_SYSTEM;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static enum power_supply_property usb_props[] = { POWER_SUPPLY_PROP_ONLINE };

static int usb_get(struct power_supply *psy, enum power_supply_property psp,
		   union power_supply_propval *val)
{
	if (psp != POWER_SUPPLY_PROP_ONLINE)
		return -EINVAL;
	val->intval = !!online;
	return 0;
}

static char *usb_supplied_to[] = { "battery" };

static const struct power_supply_desc bat_desc = {
	.name = "battery", .type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = bat_props, .num_properties = ARRAY_SIZE(bat_props), .get_property = bat_get,
};
static const struct power_supply_desc usb_desc = {
	.name = "usb-in", .type = POWER_SUPPLY_TYPE_MAINS,
	.properties = usb_props, .num_properties = ARRAY_SIZE(usb_props), .get_property = usb_get,
};

static struct platform_device *pdev_self;

static int __init opd_bat_init(void)
{
	struct power_supply_config cfg = {}, ucfg = {};
	struct device_node *np;
	struct platform_device *pdev;
	int ua = 0, ret;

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
		pr_err("opd_battery: MT6375 regmap not available (mt6375.ko loaded?)\n");
		return -EPROBE_DEFER;
	}

	pdev_self = platform_device_register_simple("opd-battery", -1, NULL, 0);
	if (IS_ERR(pdev_self))
		return PTR_ERR(pdev_self);
	bat_psy = power_supply_register(&pdev_self->dev, &bat_desc, &cfg);
	if (IS_ERR(bat_psy)) {
		ret = PTR_ERR(bat_psy);
		goto err_dev;
	}
	ucfg.supplied_to = usb_supplied_to;
	ucfg.num_supplicants = ARRAY_SIZE(usb_supplied_to);
	usb_psy = power_supply_register(&pdev_self->dev, &usb_desc, &ucfg);
	if (IS_ERR(usb_psy)) {
		ret = PTR_ERR(usb_psy);
		goto err_bat;
	}
	ret = fg_current_ua(&ua);
	pr_info("opd_battery: MT6375 gauge attached, ibat %d mA (ret %d)\n", ua / 1000, ret);
	return 0;
err_bat:
	power_supply_unregister(bat_psy);
err_dev:
	platform_device_unregister(pdev_self);
	return ret;
}
module_init(opd_bat_init);

static void __exit opd_bat_exit(void)
{
	power_supply_unregister(usb_psy);
	power_supply_unregister(bat_psy);
	platform_device_unregister(pdev_self);
}
module_exit(opd_bat_exit);

MODULE_DESCRIPTION("OPD2407 battery power supply (MT6375 fuel-gauge ADC + opd-powerd)");
MODULE_LICENSE("GPL");
