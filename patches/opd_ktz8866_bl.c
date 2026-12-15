// SPDX-License-Identifier: GPL-2.0
/*
 * OPD2407: dual KTZ8866 I2C backlight driver (6-0011 master + 11-0011 slave).
 *
 * Exposes standard /sys/class/backlight/opd-backlight (0..2047) without
 * touching the VSP/VSN panel bias rails configured by the bootloader.
 */
#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/workqueue.h>
#include <linux/mutex.h>
#include <linux/pm.h>

#define REG_BL_CFG2	0x03
#define REG_BL_LSB	0x04
#define REG_BL_MSB	0x05
#define REG_BL_EN	0x08
#define MAX_BL_LEVEL	2047

static DEFINE_MUTEX(bl_lock);
static struct i2c_client *bl_clients[2];
static int bl_nclients;
static struct backlight_device *bl_dev;
static u8 bl_en_reg = 0x4F;
static bool bl_is_on = true;

static int ktz_write_all(u8 reg, u8 val)
{
	int i, ret = 0, r;

	for (i = 0; i < bl_nclients; i++) {
		if (!bl_clients[i])
			continue;
		r = i2c_smbus_write_byte_data(bl_clients[i], reg, val);
		if (r < 0) {
			dev_err(&bl_clients[i]->dev, "write reg 0x%02x=0x%02x failed: %d\n",
				reg, val, r);
			ret = r;
		}
	}
	return ret;
}

static int opd_bl_update_status(struct backlight_device *bd)
{
	int level = backlight_get_brightness(bd);
	int ret;

	level = clamp(level, 0, MAX_BL_LEVEL);

	mutex_lock(&bl_lock);
	if (level > 0) {
		/* the panel driver (mediatek-drm) switches the KTZ8866 off and on with the panel (HWEN low resets
		 * the chip), so the cached state may be stale: trust the BL enable bit in the chip */
		if (bl_is_on && bl_nclients && bl_clients[0]) {
			int en = i2c_smbus_read_byte_data(bl_clients[0], REG_BL_EN);

			if (en >= 0 && !(en & 0x40))
				bl_is_on = false;
		}
		ret = ktz_write_all(REG_BL_LSB, level & 0x07);
		if (!ret)
			ret = ktz_write_all(REG_BL_MSB, (level >> 3) & 0xFF);
		if (!ret && !bl_is_on) {
			usleep_range(5000, 5500);
			ret = ktz_write_all(REG_BL_EN, bl_en_reg);
			if (!ret)
				bl_is_on = true;
		}
	} else {
		ktz_write_all(REG_BL_LSB, 0);
		ktz_write_all(REG_BL_MSB, 0);
		ret = ktz_write_all(REG_BL_EN, 0x00);
		if (!ret)
			bl_is_on = false;
	}
	mutex_unlock(&bl_lock);
	return ret;
}

static int opd_bl_get_brightness(struct backlight_device *bd)
{
	int lsb, msb, en;

	mutex_lock(&bl_lock);
	if (!bl_nclients || !bl_clients[0]) {
		mutex_unlock(&bl_lock);
		return bd->props.brightness;
	}
	en = i2c_smbus_read_byte_data(bl_clients[0], REG_BL_EN);
	lsb = i2c_smbus_read_byte_data(bl_clients[0], REG_BL_LSB);
	msb = i2c_smbus_read_byte_data(bl_clients[0], REG_BL_MSB);
	mutex_unlock(&bl_lock);

	if (en < 0 || lsb < 0 || msb < 0)
		return bd->props.brightness;
	if (!(en & 0x40))
		return 0;
	return ((msb & 0xFF) << 3) | (lsb & 0x07);
}

static const struct backlight_ops opd_bl_ops = {
	.update_status = opd_bl_update_status,
	.get_brightness = opd_bl_get_brightness,
};

static int opd_ktz8866_probe(struct i2c_client *client)
{
	struct backlight_properties props;
	int lsb, msb, en, cur = 800;

	mutex_lock(&bl_lock);
	if (bl_nclients < ARRAY_SIZE(bl_clients))
		bl_clients[bl_nclients++] = client;

	if (!bl_dev) {
		en = i2c_smbus_read_byte_data(client, REG_BL_EN);
		lsb = i2c_smbus_read_byte_data(client, REG_BL_LSB);
		msb = i2c_smbus_read_byte_data(client, REG_BL_MSB);
		if (en > 0 && (en & 0x40))
			bl_en_reg = en;
		if (lsb >= 0 && msb >= 0)
			cur = clamp(((msb & 0xFF) << 3) | (lsb & 0x07), 0, MAX_BL_LEVEL);
		bl_is_on = (cur > 0) && (en < 0 || (en & 0x40));

		memset(&props, 0, sizeof(props));
		props.type = BACKLIGHT_RAW;
		props.max_brightness = MAX_BL_LEVEL;
		props.brightness = cur;
		bl_dev = backlight_device_register("opd-backlight", &client->dev,
						   NULL, &opd_bl_ops, &props);
		if (IS_ERR(bl_dev)) {
			int err = PTR_ERR(bl_dev);
			bl_dev = NULL;
			mutex_unlock(&bl_lock);
			return err;
		}
		dev_info(&client->dev, "opd-backlight registered (cur=%d/%d, en=0x%02x)\n",
			 cur, MAX_BL_LEVEL, bl_en_reg);
		/*
		 * No VT switch on suspend: with an empty pm_vt_switch list the PM core switches to the suspend
		 * console, Xorg leaves its VT and turns the (DPMS-off) panel back on, and mediatek-drm's
		 * system suspend then hangs in drm_atomic_helper_suspend.  (Needs console_suspend=Y.)
		 */
		pm_vt_switch_required(&client->dev, false);
	} else {
		dev_info(&client->dev, "attached secondary ktz8866 (%d total)\n", bl_nclients);
	}
	mutex_unlock(&bl_lock);
	return 0;
}

static void opd_ktz8866_remove(struct i2c_client *client)
{
	int i;

	mutex_lock(&bl_lock);
	for (i = 0; i < bl_nclients; i++) {
		if (bl_clients[i] == client)
			bl_clients[i] = NULL;
	}
	if (bl_dev && bl_dev->dev.parent == &client->dev) {
		pm_vt_switch_unregister(&client->dev);
		backlight_device_unregister(bl_dev);
		bl_dev = NULL;
	}
	mutex_unlock(&bl_lock);
}

static const struct of_device_id opd_ktz8866_of_match[] = {
	{ .compatible = "ktz,ktz8866" },
	{ }
};
MODULE_DEVICE_TABLE(of, opd_ktz8866_of_match);

static const struct i2c_device_id opd_ktz8866_id[] = {
	{ "ktz8866", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, opd_ktz8866_id);

static struct i2c_driver opd_ktz8866_driver = {
	.driver = {
		.name = "opd-ktz8866-bl",
		.of_match_table = opd_ktz8866_of_match,
	},
	.probe_new = opd_ktz8866_probe,
	.remove = opd_ktz8866_remove,
	.id_table = opd_ktz8866_id,
};
/*
 * With mediatek-drm the panel driver powers the KTZ8866 down with the panel (HWEN low -> chip reset) and the
 * BL enable/level are lost on power-up.  Restore our brightness after every unblank (display notifier chain,
 * exported by opd_oplus_stub).  Delayed a little so it lands after the panel driver's own backlight writes.
 */
#define OPD_DISP_EVENT_BLANK		0x01	/* MTK_DISP_EVENT_BLANK */
#define OPD_DISP_BLANK_UNBLANK		0	/* MTK_DISP_BLANK_UNBLANK */
int mtk_disp_notifier_register(const char *source, struct notifier_block *nb);
int mtk_disp_notifier_unregister(struct notifier_block *nb);

static void opd_bl_restore_fn(struct work_struct *w)
{
	mutex_lock(&bl_lock);
	bl_is_on = false;	/* force the BL enable write */
	mutex_unlock(&bl_lock);
	if (bl_dev) {
		opd_bl_update_status(bl_dev);
		dev_info(&bl_dev->dev, "restored after panel power-on (level %d)\n",
			 backlight_get_brightness(bl_dev));
	}
}
static DECLARE_DELAYED_WORK(opd_bl_restore, opd_bl_restore_fn);

static int opd_bl_disp_event(struct notifier_block *nb, unsigned long event, void *data)
{
	int *blank = data;

	if (event == OPD_DISP_EVENT_BLANK && blank && *blank == OPD_DISP_BLANK_UNBLANK)
		schedule_delayed_work(&opd_bl_restore, msecs_to_jiffies(100));
	return NOTIFY_DONE;
}
static struct notifier_block opd_bl_disp_nb = { .notifier_call = opd_bl_disp_event };

static int __init opd_ktz8866_init(void)
{
	int ret = i2c_add_driver(&opd_ktz8866_driver);

	if (!ret)
		mtk_disp_notifier_register("opd_ktz8866_bl", &opd_bl_disp_nb);
	return ret;
}

static void __exit opd_ktz8866_exit(void)
{
	mtk_disp_notifier_unregister(&opd_bl_disp_nb);
	cancel_delayed_work_sync(&opd_bl_restore);
	i2c_del_driver(&opd_ktz8866_driver);
}
module_init(opd_ktz8866_init);
module_exit(opd_ktz8866_exit);

MODULE_DESCRIPTION("OPD2407 dual KTZ8866 I2C backlight driver");
MODULE_LICENSE("GPL");
