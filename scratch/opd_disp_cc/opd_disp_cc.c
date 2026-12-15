// SPDX-License-Identifier: GPL-2.0
/* OPD2407 runtime-test shim: the two mtk_disp_notify call-chain exports that mediatek-drm needs,
 * for a boot where opd_oplus_stub already owns mtk_disp_notifier_register (no-op chains). */
#include <linux/module.h>
int mtk_disp_notifier_call_chain(unsigned long val, void *v) { return 0; }
EXPORT_SYMBOL_GPL(mtk_disp_notifier_call_chain);
int mtk_disp_sub_notifier_call_chain(unsigned long val, void *v) { return 0; }
EXPORT_SYMBOL_GPL(mtk_disp_sub_notifier_call_chain);
MODULE_LICENSE("GPL");
