// SPDX-License-Identifier: GPL-2.0
/*
 * OPD2407: minimal stubs for optional MTK connectivity/power-throttling/fwlog
 * helper symbols referenced by connfem, conninfra, wlan_drv_gen4m_6897, and
 * bt_drv_6897 on native Linux (without SCP/LBAT/WMT debug daemons).
 */
#include <linux/err.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <conn_dbg.h>
#include <conn_power_throttling.h>
#include <connectivity_build_in_adapter.h>
#include <pmic_lbat_service.h>
#include <wmt_build_in_adapter.h>

unsigned int get_PCB_Version(void) { return 5; }
EXPORT_SYMBOL(get_PCB_Version);

/* ---- conn_power_throttling ---- */
int conn_pwr_init(struct conn_pwr_plat_info *data) { return 0; }
EXPORT_SYMBOL(conn_pwr_init);

int conn_pwr_deinit(void) { return 0; }
EXPORT_SYMBOL(conn_pwr_deinit);

int conn_pwr_resume(void) { return 0; }
EXPORT_SYMBOL(conn_pwr_resume);

int conn_pwr_suspend(void) { return 0; }
EXPORT_SYMBOL(conn_pwr_suspend);

int conn_pwr_register_event_cb(enum conn_pwr_drv_type type, CONN_PWR_EVENT_CB cb)
{
	return 0;
}
EXPORT_SYMBOL(conn_pwr_register_event_cb);

int conn_pwr_send_msg(enum conn_pwr_drv_type drv, enum conn_pwr_msg_type msg, void *data)
{
	return 0;
}
EXPORT_SYMBOL(conn_pwr_send_msg);

int conn_pwr_drv_pre_on(enum conn_pwr_drv_type type, enum conn_pwr_low_battery_level *level)
{
	if (level)
		*level = CONN_PWR_THR_LV_0;
	return 0;
}
EXPORT_SYMBOL(conn_pwr_drv_pre_on);

int conn_pwr_drv_post_off(enum conn_pwr_drv_type type) { return 0; }
EXPORT_SYMBOL(conn_pwr_drv_post_off);

/* ---- connectivity_build_in_adapter ---- */
void connectivity_export_show_stack(struct task_struct *tsk, unsigned long *sp) { }
EXPORT_SYMBOL(connectivity_export_show_stack);

void connectivity_export_conap_scp_init(unsigned int chip_info, phys_addr_t emi_phy_addr) { }
EXPORT_SYMBOL(connectivity_export_conap_scp_init);

void connectivity_export_conap_scp_deinit(void) { }
EXPORT_SYMBOL(connectivity_export_conap_scp_deinit);

void connectivity_export_conap_scp_state_change(enum conn_event_type type) { }
EXPORT_SYMBOL(connectivity_export_conap_scp_state_change);

void connectivity_export_conap_scp_trigger_cmd(enum conn_hif_dbg_drv_type drv_type,
					       enum conn_hif_dbg_cmd cmd, int param) { }
EXPORT_SYMBOL(connectivity_export_conap_scp_trigger_cmd);

/* ---- wmt_build_in_adapter ---- */
void wmt_export_platform_bridge_register(struct wmt_platform_bridge *cb) { }
EXPORT_SYMBOL(wmt_export_platform_bridge_register);

void wmt_export_platform_dbg_bridge_register(const struct wmt_platform_dbg_bridge *cb) { }
EXPORT_SYMBOL(wmt_export_platform_dbg_bridge_register);

void wmt_export_platform_dbg_bridge_unregister(void) { }
EXPORT_SYMBOL(wmt_export_platform_dbg_bridge_unregister);

/* ---- conn_dbg & wifi fw log ---- */
int conn_dbg_add_log(enum conn_dbg_log_type type, const char *buf) { return 0; }
EXPORT_SYMBOL(conn_dbg_add_log);

int fw_log_wifi_inf_init(void) { return 0; }
EXPORT_SYMBOL(fw_log_wifi_inf_init);

void fw_log_wifi_inf_deinit(void) { }
EXPORT_SYMBOL(fw_log_wifi_inf_deinit);

void wifi_fwlog_event_func_register(void (*func)(int, int)) { }
EXPORT_SYMBOL(wifi_fwlog_event_func_register);

/* ---- pmic_lbat_service ---- */
struct lbat_user *lbat_user_register(const char *name, unsigned int hv_thd_volt,
				     unsigned int lv1_thd_volt,
				     unsigned int lv2_thd_volt,
				     void (*callback)(unsigned int thd_volt))
{
	return ERR_PTR(-ENODEV);
}
EXPORT_SYMBOL(lbat_user_register);

MODULE_DESCRIPTION("OPD2407 MTK connectivity helper symbol stubs");
MODULE_LICENSE("GPL");
