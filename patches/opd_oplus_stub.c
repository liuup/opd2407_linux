// SPDX-License-Identifier: GPL-2.0
/*
 * OPD2407: stand-ins for OPLUS/MTK helper symbols referenced by vendor drivers
 * (i2c-mt65xx, mt6375-charger, oplus_bsp_tp_*) whose providers (oplus_bsp
 * project/boot/device_info/olc/fw_update, mtk_boot_common, mediatek-drm) are
 * not loaded on native Linux.
 *   get_boot_mode()   -> 0      NORMAL_BOOT
 *   get_project()     -> 24922  OPD2407 (oplusboot.prjname=24922; matches DT tp project)
 *   get_eng_version() -> 0      release build (no aging/test modes)
 */
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/module.h>
#include <linux/mtk_disp_notify.h>
#include <linux/notifier.h>
#include <soc/oplus/device_info.h>
#include <soc/oplus/system/olc.h>

unsigned int get_boot_mode(void) { return 0; }
EXPORT_SYMBOL(get_boot_mode);

unsigned int get_project(void) { return 24922; }
EXPORT_SYMBOL(get_project);

int get_eng_version(void) { return 0; }
EXPORT_SYMBOL(get_eng_version);

char verified_bootstate[32] = "orange";
EXPORT_SYMBOL(verified_bootstate);

/*
 * Display blank notifier chains (normally mtk_disp_notify.ko): mediatek-drm (mtk_dsi) calls them around panel
 * power off/on.  They must be real: the oplus touch driver (TDDI NT36532, reset together with the panel) only
 * re-downloads its firmware and resumes on MTK_DISP_EVENT_BLANK/UNBLANK -- with no-op chains touch is dead
 * after the first panel power cycle.  Lives here because the touch/wlan/bt drivers register long before
 * mediatek-drm is loaded (replaces the former opd_disp_cc.ko call-chain shim).
 */
static BLOCKING_NOTIFIER_HEAD(disp_notifier_list);
static BLOCKING_NOTIFIER_HEAD(disp_sub_notifier_list);

int mtk_disp_notifier_register(const char *source, struct notifier_block *nb)
{
	if (!source)
		return -EINVAL;
	pr_info("opd_oplus_stub: disp notifier client %s\n", source);
	return blocking_notifier_chain_register(&disp_notifier_list, nb);
}
EXPORT_SYMBOL(mtk_disp_notifier_register);

int mtk_disp_notifier_unregister(struct notifier_block *nb)
{
	return blocking_notifier_chain_unregister(&disp_notifier_list, nb);
}
EXPORT_SYMBOL(mtk_disp_notifier_unregister);

int mtk_disp_notifier_call_chain(unsigned long val, void *v)
{
	return blocking_notifier_call_chain(&disp_notifier_list, val, v);
}
EXPORT_SYMBOL_GPL(mtk_disp_notifier_call_chain);

int mtk_disp_sub_notifier_register(const char *source, struct notifier_block *nb)
{
	if (!source)
		return -EINVAL;
	return blocking_notifier_chain_register(&disp_sub_notifier_list, nb);
}
EXPORT_SYMBOL_GPL(mtk_disp_sub_notifier_register);

int mtk_disp_sub_notifier_unregister(struct notifier_block *nb)
{
	return blocking_notifier_chain_unregister(&disp_sub_notifier_list, nb);
}
EXPORT_SYMBOL_GPL(mtk_disp_sub_notifier_unregister);

int mtk_disp_sub_notifier_call_chain(unsigned long val, void *v)
{
	return blocking_notifier_call_chain(&disp_sub_notifier_list, val, v);
}
EXPORT_SYMBOL_GPL(mtk_disp_sub_notifier_call_chain);

int request_firmware_select(const struct firmware **firmware_p, const char *name,
			    struct device *device)
{
	return request_firmware(firmware_p, name, device);
}
EXPORT_SYMBOL(request_firmware_select);

int register_devinfo(char *name, struct manufacture_info *info)
{
	return 0;
}
EXPORT_SYMBOL(register_devinfo);

int register_device_proc(char *name, char *version, char *vendor)
{
	return 0;
}
EXPORT_SYMBOL(register_device_proc);

int olc_raise_exception(struct exception_info *exp)
{
	return 0;
}
EXPORT_SYMBOL(olc_raise_exception);

MODULE_DESCRIPTION("OPD2407 OPLUS/MTK helper symbol stubs");
MODULE_LICENSE("GPL");
