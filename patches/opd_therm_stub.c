// SPDX-License-Identifier: GPL-2.0
/*
 * OPD2407: minimal stand-in for MTK thermal_interface.ko.
 *
 * soc_temp_lvts.ko only needs set_reboot_temperature() and
 * set_cold_interrupt_enable_addr(), which publish values to the thermal
 * firmware via CSRAM. The real thermal_interface.ko drags in DRM, LEDs,
 * GPU DVFS and DRAMC modules we do not load. The hardware reboot point is
 * programmed by soc_temp_lvts itself, so these can safely be no-ops.
 */
#include <linux/module.h>
#include <linux/printk.h>

int set_reboot_temperature(int temp)
{
	pr_info("opd_therm_stub: reboot temperature %d mC (LVTS hw reboot point set by soc_temp_lvts)\n", temp);
	return 0;
}
EXPORT_SYMBOL(set_reboot_temperature);

int set_cold_interrupt_enable_addr(int val)
{
	return 0;
}
EXPORT_SYMBOL(set_cold_interrupt_enable_addr);

MODULE_DESCRIPTION("OPD2407 thermal_interface stub for soc_temp_lvts");
MODULE_LICENSE("GPL");
