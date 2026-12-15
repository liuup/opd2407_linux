TP := /b/vendor/oplus/kernel/touchpanel/oplus_touchscreen_v2
ccflags-y += -I$(TP) -I$(TP)/touchpanel_notify -I/b/kernel_device_modules-6.1/include -I/b/kernel_device_modules-6.1/include/uapi -I/b/kernel_device_modules-6.1/drivers/misc/mediatek/include
ccflags-y += -include $(TP)/opd_undef_fb.h -Wno-error

obj-m += oplus_bsp_tp_notify.o
oplus_bsp_tp_notify-y := touchpanel_notify/touchpanel_event_notify.o

obj-m += oplus_bsp_tp_custom.o
oplus_bsp_tp_custom-y := touch_custom/touch.o
CFLAGS_touch_custom/touch.o += -DCONFIG_OPLUS_FEATURE_OPROJECT

obj-m += oplus_bsp_tp_common.o
oplus_bsp_tp_common-y := \
	util_interface/touch_interfaces.o \
	touch_comon_api/touch_comon_api.o \
	touchpanel_healthinfo/touchpanel_healthinfo.o \
	touchpanel_healthinfo/touchpanel_exception.o \
	touchpanel_autotest/touchpanel_autotest.o \
	touchpanel_prevention/touchpanel_prevention.o \
	touchpanel_common_driver.o \
	touchpanel_proc.o \
	tp_ioctl.o \
	touchpanel_tui_support/touchpanel_tui_support.o \
	message_list.o \
	touch_pen/touch_pen_core.o \
	touch_pen/touch_pen_algo.o

COMMON_FLAGS := -DCONFIG_TOUCHPANEL_NOTIFY -DCONFIG_TOUCHPANEL_OPLUS_MODULE -DCONFIG_TOUCHPANEL_MTK_PLATFORM
CFLAGS_util_interface/touch_interfaces.o += $(COMMON_FLAGS)
CFLAGS_touch_comon_api/touch_comon_api.o += $(COMMON_FLAGS)
CFLAGS_touchpanel_healthinfo/touchpanel_healthinfo.o += $(COMMON_FLAGS)
CFLAGS_touchpanel_healthinfo/touchpanel_exception.o += $(COMMON_FLAGS)
CFLAGS_touchpanel_autotest/touchpanel_autotest.o += $(COMMON_FLAGS)
CFLAGS_touchpanel_prevention/touchpanel_prevention.o += $(COMMON_FLAGS)
CFLAGS_touchpanel_common_driver.o += $(COMMON_FLAGS)
CFLAGS_touchpanel_proc.o += $(COMMON_FLAGS)
CFLAGS_tp_ioctl.o += $(COMMON_FLAGS)
CFLAGS_touchpanel_tui_support/touchpanel_tui_support.o += $(COMMON_FLAGS)
CFLAGS_message_list.o += $(COMMON_FLAGS)
CFLAGS_touch_pen/touch_pen_core.o += $(COMMON_FLAGS)
CFLAGS_touch_pen/touch_pen_algo.o += $(COMMON_FLAGS)

obj-m += oplus_bsp_tp_novatek_common.o
oplus_bsp_tp_novatek_common-y := Novatek/novatek_common.o

obj-m += oplus_bsp_tp_nt36532_noflash.o
oplus_bsp_tp_nt36532_noflash-y := Novatek/NT36532_noflash/nvt_drivers_nt36532_noflash.o
