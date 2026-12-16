# OPD2407 native Linux: status / handoff

Tablet: OPD2407 (MT6897), Android 15 on slot A (untouched). Linux boots from slot B only.

## Daily use
- Enter Linux (tablet in Android, USB to Mac): `tools/boot_linux.sh` (`--boot IMG` to also flash a kernel)
- Any reboot/poweroff in Linux falls back to Android (slot B gets one try per boot_linux.sh run)
- Mac services (launchd): `tools/install_services.sh status|install|uninstall`
  - NBD root server `tools/nbd_server.py rootfs/debian.img` :10809 (caffeinate while attached; if a stale connection causes `nbd-attach: connection reset by peer`, run `launchctl kickstart -k gui/$(id -u)/com.opd2407.nbd`)
  - HTTP proxy `tools/http_proxy.py` :3128 (tablet internet fallback, apt; `/epoch` for the clock)
- Access: `ssh opd@192.168.7.2` / `tools/opd_ssh.sh 'cmd'`, `tools/opd_scp.sh`, VNC `vnc://192.168.7.2`,
  USB serial = root shell (autologin), `tools/rescue_cmd.py`. Passwords: opd2407 (opd, root, VNC)
- Status on tablet: `opd-status`
- Android root over adb: `su` or `/debug_ramdisk/su` (Magisk 31 sometimes doesn't mount su in /system/bin)

## Current state (kernel v12 on boot_b)
- Kernel 6.1.128 GKI + MTK modules, built in docker `kbuild` (`/b/kernel-6.1`, `out2`), packed via
  `tools/mkboot_v4.py` + `tools/splice_avb.py` (image limit 17272832 B; v12 = ~16.40 MB, ~872 KB left
  -> new drivers as modules in the rootfs, not built-in).
  Key cmdline args: `regulator_ignore_unused clk_ignore_unused pd_ignore_unused opdfb=0xf93af000,2800,2000,11264`
- initramfs (`initramfs/rootfs/init`): USB chain modules, ACM+NCM gadget, usb0 192.168.7.2,
  `nbd-attach` (netlink NBD, `tools/nbdroot/`) -> switch_root to Debian; falls back to rescue shell after 90 s
- Debian 13 + XFCE (LightDM autologin, Xorg modesetting on simpledrm 2800x2000, 2x scaling), locale en_US, TZ America/New_York;
  `firefox-esr` (default XFCE browser, `MOZ_USE_XINPUT2=1` for touch scrolling/pinch-zoom), `blueman` tray, `nm-applet`, `onboard`, `curl`;
  Mac proxy removed from `/etc/environment` and `/etc/apt/apt.conf.d/01proxy` (direct internet via Wi-Fi)
- Display & Backlight: simpledrm on LK framebuffer (patches 0001/0002/0003; 0001 keeps panel rails alive via `regulator_ignore_unused`);
  orange-state overlay layer remains (needs `mediatek-drm`). Hardware backlight works via custom dual-KTZ8866 I2C driver
  `opd_ktz8866_bl` (`patches/opd_ktz8866_bl.c`, binds `6-0011` + `11-0011`, `/sys/class/backlight/opd-backlight`, 0..2047),
  udev rule `90-opd-backlight.rules` (`video` group writable), and CLI `/usr/local/bin/opd-bl` (volume keys temporarily bound to ±10%)
- Wi-Fi & Bluetooth (MT6897 Connsys): `mt6315-regulator` + `mt6363-regulator` + 9 `clk-mt6897-*` + `mtk-scpsys`/`mtk-scpsys-mt6897`
  unlock `1c001000.power-controller` and `10001000.consys`; `rfkill`/`cfg80211`/`bluetooth`/`rfcomm`/`hidp`/`hci_vhci` +
  `opd_conn_stub` (`patches/opd_conn_stub.c`) + `connfem` + `conninfra` (built with `-DCONFIG_MTK_COMBO_CHIP_CONSYS_6897=1`) +
  `wlan_page_pool` + `wmt_chrdev_wifi_connac2` + `wlan_drv_gen4m_6897` + `bt_drv_6897` (patch 0006 keeps `psm.force_on=TRUE`).
  Firmware + factory NVRAM (`WIFI.nvram`, `BT_Addr.nvram`) in `rootfs/overlay/usr/lib/firmware/`; `regulatory.db-upstream` active.
  - Wi-Fi: `opd-wifi.service` (`/usr/local/sbin/opd-wifi-init`) pushes NVRAM via `WR-BUF:NVRAM`, enables STA on `/dev/wmtWifi`
    (`wlan0`, factory MAC `78:6c:ab:xx:xx:xx`), and removes the initramfs `default via 192.168.7.1 dev usb0` route so `wlan0` DHCP
    becomes the default route while `192.168.7.0/24 dev usb0` keeps NBD/SSH intact; `NetworkManager` + `nm-applet` running with
    `/etc/NetworkManager/conf.d/10-unmanaged-usb0.conf` protecting `usb0`. Real AP association and direct internet (`ping 1.1.1.1`
    ~11 ms, direct HTTPS 204) verified.
  - Bluetooth: `opd-bt-bridge.service` (`/usr/local/sbin/opd-bt-bridge`) bridges `/dev/stpbt` <-> `/dev/vhci` (`hci0`, MediaTek BT 5.4,
    factory MAC `78:6C:AB:xx:xx:xx`, filters `LMP_SYNC_TRAIN` bit on Ext Features page 2 for Linux `hci_init4`); BlueZ 5.82 scans 40+ devices concurrently with Wi-Fi and remains responsive across idle periods.
- Audio (speakers): `snd-soc-mt6897-afe` + `snd-soc-mt6368` + `mt6897-mt6368` machine + 4x `oplus_audio_aw882xx` (I2C 6-0034..37,
  `aw882xx_acf.bin`), patches 0007 (spk-amp without ADSP IPI), 0008 (mt6368 without efuse), 0009 (aw882xx registers its DAPM
  AIF_RX -> audio_out widgets without the MTK ADSP; without them the I2SOUT4 BE had no DAPM endpoint, so the I2S pins/clocks were never
  enabled and the amps failed `pll&clk check`). Build: `make O=out2 ... M=/b/vendor/oplus/kernel/audio/codecs/aw882xx CONFIG_SND_SOC_AW882XX=m`
  (needs `PATH=/usr/lib/llvm-17/bin:$PATH`). Path: PCM hw:0,0 (`Playback_1` = DL0) -> I2SOUT4 4 slots (L R L R) -> amps, set up by
  `opd-audio.service` (`/usr/local/sbin/opd-audio-init`, amp attenuation `AMP_ATTN=48` = -6 dB since there is no Android DSP speaker
  protection). PipeWire sink `alsa_output.platform-sound.stereo-fallback`; XFCE `pulseaudio` panel plugin (plugin-19) handles volume keys.
  Verified remotely via the amps' I/V feedback (I2SIN4 -> UL3 = `hw:0,16`, `scratch/iv_test.sh`): 1 kHz tone ~48 dB above idle.
- Audio (microphones, 12-15): WORK. MT6368 AIN0 (mic 1) / AIN2 (mic 2) -> MTKAIF -> AFE UL1 = `hw:0,14` ("Capture_2").
  Root cause of the silent ADCs ("adc_l calibration fail", pure zeros): our config lacks `CONFIG_MT6685_AUDCLK`, so the
  codec never enabled the MT6685 26 MHz audio clock buffer (BBCK5, MT6685 reg 0x79e) -> `patches/0014` forces the
  `mt6685_set_dcxo()` calls; `mt6685-audclk.ko` is loaded via `softdep` (`/etc/modprobe.d/opd2407-audio.conf`).
  Routing in `opd-audio-init` (`MIC_PGA`, default 3); PipeWire source `opd2407_internal_mic`
  (`/etc/pipewire/pipewire.conf.d/50-opd2407-mic.conf`, default source). Acoustic loopback (1 kHz on the speakers):
  mic 1 -29 dBFS, mic 2 -40 dBFS, ~100 dB above the noise floor (`scratch/audio/wavstat.py`, `scratch/audio/*.wav`).
  Note: the codec's `mtksocanaaudio` debugfs dump reads all-zero (stale file from a deferred probe); read the codec
  registers via `/sys/kernel/debug/regmap/0-05/registers` with `dd bs=9 skip=$((REG))` instead.
  Not done: 3rd mic (AIN3/ADC_3), headset/USB-C audio, speaker calibration
- NBD root reconnect: `opd-nbd-watch.service` runs `/usr/local/sbin/nbd-attach -w 192.168.7.1 10809 /dev/nbd0 30 600`
  (static, mlockall'd; sets a 30 s request timeout + 600 s dead-connection grace via `NBD_CMD_RECONFIGURE`, listens for
  `NBD_CMD_LINK_DEAD` on the `nbd_mc_group` multicast group and hands the kernel a fresh socket). Before this, any USB/TCP
  hiccup (Mac keepalive drops `Errno 60` at 13:26/13:53/13:58 on 12-14) left the tablet hung forever with a dead root fs.
  Tested in the Colima VM (`scratch/nbdtest/`): server killed and restarted -> reconnects in ~10 s, writes made during the outage survive
- Remote safety: `systemd` drives the MTK HW watchdog (`/etc/systemd/system.conf.d/opd-watchdog.conf`), `sysctl.d/90-opd-panic.conf`
  (panic/oops/softlockup -> reboot in 10 s -> Android). Root SSH by key: `tools/opd_root.sh 'cmd'` (`.ssh_opd/id_ed25519`)
- Thermal & cpufreq: `nvmem_mtk-devinfo` + `soc_temp_lvts` + `opd_therm_stub`, LVTS HW reset armed at 117 C;
  `mediatek-cpufreq-hw` (built with `patches/opd_undef_cpufreq_oplus.h`, 3 clusters: 0.48–2.20 / 0.40–3.20 / 0.40–3.35 GHz,
  `schedutil`); `opd-powerd` caps cluster frequencies at SoC 75/85/92/98 C (battery 50 C, hotplug fallback),
  poweroff at SoC 105 C / battery 58 C / low voltage
- Battery/charging: `opd_oplus_stub` (`get_project=24922` + TP stubs) + `i2c-mt65xx` + MT6375 ADC/AUXADC (patched isink_load optional, 0004),
  `opd_mt6375_chg` (ICHG 2000 mA, software JEITA in `opd-powerd`). AICR is 500 mA (`AICR_MA` in `opd-powerd`): 1500 mA is suspected of dropping the Mac USB link (NBD root lost)
- Touchscreen: `spi-mt65xx` + OPLUS NT36532 driver chain (`oplus_bsp_tp_notify`/`custom`/`common`/`novatek_common`/`nt36532_noflash`,
  patch 0005 fixes `libinput` ABS axis ranges + pen resolution); stripped raw firmware `FW_NT36532_HUAXING.img` (`fw_ver=0x14`)
  loaded at boot by `opd-tp-fw.service`; Xorg `libinput` active (`touchpanel` + `touchpanel_pen`) with 90° CCW
  `TransformationMatrix` (`0 1 0 -1 0 1 0 0 1`) in `30-touchscreen.conf`; `onboard`/`xinput`/`evtest` installed
- Physical keys: `mtk-kpd` (`KEY_VOLUMEDOWN`) + `mtk-pmic-keys` (`KEY_POWER` + `KEY_VOLUMEUP`);
  `systemd-logind` (`logind.conf.d/opd2407.conf`) ignores short press & powers off on 5 s long press;
  XFCE binds `XF86PowerOff` -> `xfce4-session-logout` (power menu)
- RTC MT6685 works (`mt6685-core` + `rtc-mt6685`). Poweroff works (with USB plugged the PMIC powers back on -> Android)
- Clean shutdown verified (root remounted ro, image clean)
- Rootfs files to rebuild: `rootfs/build_rootfs.sh`, `rootfs/configure_rootfs.sh` (default 8G; current `debian.img` is 6G),
  `rootfs/overlay/` (run in docker `rootfsbuild`, mounted at `/out`)
- Docker note: `kbuild:/b/kernel-6.1` and `rootfsbuild:/rootfs` live in container overlay FS (do not `docker rm`);
  `kbuild:/src` bind-mounts `/Volumes/KSRC/android-root` (mount `ksbuild.sparsebundle` after Mac reboot)
- Patches / own module sources: `patches/` (all `.patch` files apply with `-p1`; `oplus_touchscreen_v2.Kbuild` for TP modules)

## Warnings (learned the hard way)
- Never read `/sys/kernel/debug/clk/clk_summary` (or other debugfs register dumps) on Linux: it touches clock
  controllers in unpowered multimedia domains -> bus hang -> HW watchdog reset (recovered to Android automatically)
- `debian.img` was repacked from the `rootfsbuild:/rootfs` tree on 12-14 ~13:18 (audio work). That tree predates the
  live-installed Wi-Fi/BT/desktop packages, so the repack dropped `network-manager`, `bluez`, `blueman`, `firefox-esr`,
  `onboard`, `wpasupplicant`, ... and left all `opd-*` services disabled. 12-14 ~14:00: services re-enabled and packages
  reinstalled on the live image via the Mac proxy. Treat `debian.img` as the master copy (back it up before repacking);
  only repack after installing the same packages into `/rootfs`.

- Sensors (12-15): WORK via the SCP sensor hub (LK loads the SCP firmware). `opd-sensors.service` insmods
  `clk-fmeter-mt6897` -> `scp` -> `hf_manager` -> `sensorhub` from `/usr/local/lib/opd-sensors/modules`;
  `/proc/hf_manager` lists 24 sensors (bmi3xy acc/gyro, mxg4300 mag, stk3b6x als/cct, gravity, rot_vec, dev_orient,
  step counter, ...). Read with `opd-sensor TYPE [s] [ms]` (1 acc, 2 mag, 4 gyro, 5 als, 27 dev_orient); values / gain
  (acc 1000 -> m/s^2; measured |g| 9.5). Config: out2 `CONFIG_MTK_TINYSYS_SCP_SUPPORT=m`, `..._LOGGER_SUPPORT=y`,
  `CONFIG_MTK_SENSOR_SUPPORT=m`, `CONFIG_MTK_SENSORHUB=m` (+ `make syncconfig`); `patches/0015` (scp_dvfs builds without
  the MT6397 MFD; its init wait spun forever with a WARN per ms when scp_dvfs failed -> now times out after 3 s and
  fails the module). scp_dvfs needs `clk-fmeter-mt6897` (else "failed to init ccf fmeter api"). The AP I2C buses do
  not see the sensors at all (`scratch/sensors/i2cprobe.py`, `i2c-dev.ko` built out of tree).
  `opd-autorotate.service` (dev_orient -> xrandr + touch matrix, `/etc/opd-autorotate.conf` MAP) is installed but NOT
  enabled until the orientation mapping is verified on the device.
- Module layout (12-15): the display and sensor stacks must NOT be under `/lib/modules`: after a `depmod` there,
  modprobe resolved `mtk_disp_notifier_call_chain` to `mtk_disp_notify.ko` (clashes with `opd_disp_cc`) -> touchscreen,
  Wi-Fi and BT modules failed with "Exec format error", and udev autoloaded display modules out of order. They now live
  in `/usr/local/lib/opd-display/modules` and `/usr/local/lib/opd-sensors/modules`.

- Auto-brightness (12-15): `opd-autobrightness.service` (`/usr/local/sbin/opd-autobrightness`) reads the ALS (hf_manager
  type 5) and sets `/sys/class/backlight/opd-backlight` on a log curve (`/etc/opd-autobrightness.conf`: BASE SLOPE FMIN
  GAMMA). A manual change is kept as a bias relative to the curve; does nothing while `bl_power` != 0 or while
  `/var/lib/opd-autobrightness/off` exists. Manual control: panel sun icon -> `opd-brightness` (slider + auto switch;
  CLI `opd-brightness 40|+10|-10`).
- Microphones (12-15): only 2 analog mics exist (AIN0, AIN2). The ADC3 path works (verified by routing AIN2 into it,
  UL2 = `hw:0,19`), but AIN3 carries only -73 dBFS crosstalk; AIN1 (headset mic, MICBIAS1) is silent with nothing plugged.
  There is no 3.5 mm jack: headsets are USB-C audio devices, i.e. they need USB host (below).
- Fuel gauge (12-15): `opd_battery.ko` (`patches/opd_battery.c`, built out of tree in `kbuild:/b/extmod/opdbat`) reads the
  MT6375 fuel-gauge ADC through the mt6375 regmap: instant current (CIC1, 0.61 mA LSB) and the coulomb counter
  (CAR, 0.085 uAh LSB), both x car_tune 0.98; `/sys/module/opd_battery/parameters/{ibat_ma,car_uah}`. `opd-powerd` does the
  SoC: OCV estimate (DT battery0-profile-t1, IR-compensated) at start, then coulomb counting, slow re-anchoring to OCV
  while |I| < 150 mA, 100 % at end of charge; state persisted in `/var/lib/opd-power/gauge`; full = 9479 mAh (profile).
  Published as `/sys/class/power_supply/battery` + `usb-in` -> upower + XFCE battery panel plugin (`upower`,
  `xfce4-battery-plugin` installed, plugin-20). The instant current is very noisy (+-250 mA); power_supply reports the
  CAR-derived average.
- Suspend (12-15): s2idle works (`systemctl suspend`, or Suspend in the power menu; wake by RTC alarm or the power key
  ("pwrkey wakelock" wakeup source -- not tested by hand yet)). Two things reset the SoC ~30 s into a suspend (Android then
  reports `ro.boot.bootreason=Watchdog`): the mtk_wdt keeps counting in s2idle, and the deep cpuidle states (cpuoff ..
  "s2idle" PSCI state) need the MTK SPM/LPM stack. `/usr/lib/systemd/system-sleep/opd-sleep` therefore, before sleeping,
  sets systemd `RuntimeWatchdogUSec=0` (releases the HW watchdog), disables cpuidle states 1-8 and turns the panel (DPMS)
  and backlight off; after resume it restores all of it. `sleep.conf.d/opd2407.conf`: freeze only, hibernation disabled.
  Tested: 67 s `systemctl suspend` -> RTC wake -> display/X/sensors/services fine; NBD root reconnects by itself
  (a few "Connection timed out, retrying" lines, no I/O errors). mediatek-drm results + power draw: see the
  "Display power-cycle bug" section (s2idle ~244 mA vs ~296 mA awake with the screen off).
- Crash logs: `scratch/auto_recover.sh` saves Android's `/sys/fs/pstore` (= the console of the Linux boot that died) and
  the Android boot reason to `logs/pstore/<time>/` before it reboots into Linux. Set
  The log stops at "Suspending console(s)" (console_suspend must stay Y on mediatek-drm, see below); for a hang in the
  suspend path use `touch /run/opd-sleep-keep-wdt` so the watchdog reset keeps ramoops.
- USB host: blocked by the setup, not by a driver. The single USB-C port carries the NBD root and SSH (gadget mode, role
  forced to device), so a USB device can only be plugged in after the Mac cable is out, which kills the root fs. Host mode
  also needs the MTK TCPC stack (`tcpc_mt6375`, `tcpci_core`, `rt_pd_manager`; `CONFIG_TCPC_CLASS` is off) and the MT6375
  OTG boost; never turn the OTG boost on while the Mac supplies VBUS. Needs the root off USB first (e.g. NBD over Wi-Fi).

## Desktop / remaining items
- Bluetooth device pairing (audio/HID) not yet tested end-to-end

## Next steps (planned order)
1. `mediatek-drm` display stack -- WORKS, loaded at boot by `opd-display.service` (12-15): `scratch/disp_load.sh scratch/disp_load_order.txt`
   (on the tablet `/root/disp_load.sh /root/disp_load_order.txt`, logs `/var/log/opd-disp/`) loads 44 modules from
   `/usr/local/lib/opd-display/modules/` and ends with `reprobe:1400d000.dsi` (the DSI host defers until the panel
   driver exists, and the panel module depends on mediatek-drm, so the DSI must be re-probed after the panel module).
   Result: `card1` (`Mediatek SoC DRM`), `DSI-1` connected, 7 modes 2800x2000 @ 120 (preferred)/144/90/60/50/48/30 Hz;
   disp-mutex/OVL/DSI IRQs run at 120/s; Xorg modesetting on `/dev/dri/by-path/platform-14000000.dispsys-config-card`
   (`/root/xorg-backup/20-mediatek.conf`, `AutoAddGPU false`) runs XFCE with no errors. Fixes needed on the way:
   - `patches/0010`: `mtk-smi-dbg` used `devm_ioremap` on the (unprobed) SMI common devices -> their probe failed with
     "Resources present before probing"; also `mtk-dvfsrc`/`-regulator` must load before `mtk-smi-dbg` (SMI supplier)
   - `tools/fix_modversion.py`: `mediatek-drm.ko` `get_boot_mode` CRC rewritten to the `opd_oplus_stub` one (`unsigned int`
     vs `int`, same ABI); `opd_disp_cc` provides `mtk_disp_*notifier_call_chain`
   - `mmqos-mt6897` + `mtk-emi` must be loaded (else NULL `gmmqos` oops in `mtk_drm_bind`); `patches/0011` null check
   - `mtk-mml-mt6897` (topology) must be loaded (else oops in `mml_topology_create` on the first modeset); `patches/0012`
   - `vcp.ko` probes (`[VCP] vcp_set_clk: fail clk` warning seen when MML enables the VCP; not yet investigated)
   - Xorg grabs `card1` via AutoAddGPU when it appears -> stop lightdm before testing with `modetest`
   - Never test DRM over a non-streamed log: hangs lose `/root` files; stream `dmesg -w` to the Mac (`logs/modeset_live*.log`)
   - `cmdq-platform-mt6897.ko` must be loaded after `mtk-cmdq-drv-ext` (else ~3 lines/s of
     "cmdq_util_get_hw_id ... util_hw_id is NULL" from the ESD thread flood dmesg)
   - vblank (12-15): works. `drm_crtc_vblank_get` / `WAIT_VBLANK` OK (`scratch/disp/vbltest*.py`), page-flip events OK
     (`modetest -v` 38-70 Hz; the earlier "no flips" was modetest quitting on stdin EOF -- run it as `sleep N | modetest ...`).
     "invalid vblank:0" was an Oplus trackpoint outside the `if` that leaked one vblank reference per flip -> `patches/0013`.
     With 0013 the counter advances 1 per frame and, while a client holds vblank, the pipe leaves idle: 120 Hz
     (8.3 ms per `WAIT_VBLANK`, `scratch/disp/vbltest3.py`). Before 0013 the leaked references kept vblank on, 2 counts/frame.
   - Boot test (12-15): `opd-display.service` loads the chain in 4 s, Xorg comes up on DSI-1, crash marker cleared.
   - Refresh: mode 120 Hz, but the panel runs at 60 Hz while idle (idle manager programs `vfp_low_power` = VFP_60HZ;
     DSI0 VFP_NL reads 2250). MTK fbs have no `dirty` hook, so Xorg (ShadowFB, no page flips) never commits and the
     pipe stays in idle at 60 Hz. Fine for a desktop; 120/144 Hz would need a dirtyfb hook or a compositor that flips.
   - ESD: no failures in 50 min idle; one "esd check fail -> recovery" right after a `modetest` modeset.
   - `opd-display.service` (`/usr/local/sbin/opd-display-init`, order `/usr/local/lib/opd-display/load_order`): loads the
     chain before lightdm, writes `/etc/X11/xorg.conf.d/20-display.conf` (mediatek, else simpledrm). Crash guard:
     `/var/lib/opd-display/pending` is synced before loading and removed 120 s after success; if it survives a boot,
     `/var/lib/opd-display/disabled` is created and simpledrm is used until it is deleted. `/etc/opd-display.conf`
     `MODE=simpledrm` forces the fallback. A clean shutdown (`ExecStop=... stop`) clears the marker, so quick reboots
     are not taken for crashes. The generated config uses the real `/dev/dri/cardN` plus `AutoAddGPU false` (with a
     by-path kmsdev Xorg re-added the same card as a GPU screen and died: "Cannot run in framebuffer mode").
     Both paths reboot-tested 12-15 (simpledrm fallback -> card0, normal -> card1).
   TODO: confirm the picture on the panel (orange-state overlay gone?), backlight via `leds-mtk`, touch rotation check,
   DPMS/blanking, 144 Hz.
2. Audio leftovers: Bluetooth A2DP test (headsets are USB-C only -> after USB host)
3. Later: GPU acceleration, Pogo keyboard/USB Host, rootfs on internal storage (risky); enable auto-rotation after
   checking the dev_orient -> xrandr mapping on the device

## Display power-cycle bug (12-15) -- FIXED 12-15 night (see end of section)
- With mediatek-drm, any power-off of the panel (DPMS off/on, ESD recovery, s2idle) leaves the panel black:
  backlight on (KTZ8866 BL_EN 0x4f, level OK), OVL/mutex IRQs running, but no image. The panel's ESD GPIOs then read
  1/1 and the ESD thread resets the panel every ~5.6 s forever (`logs/dpms_cycle_esd_loop.log`). After s2idle there
  are also OVL underflows ("smi hang") and the ESD thread holds the DRM lock for seconds -> X/UI hang
  (`logs/suspend_resume_mediatek_drm_hang.log`). Only the bootloader-initialised panel state works.
- Not the TDDI touch firmware (reloaded OK after a recovery, errors continue). `echo esd_check:0 > /sys/kernel/debug/mtkfb`
  stops the loop but the screen stays black.
- Side bug: the panel driver turns the KTZ8866 off on power-off, while `opd_ktz8866_bl` caches `bl_is_on` and does not
  re-enable it (write 0 then the level to recover). Fix in the driver when the panel init is fixed.
- FIXED (12-15 night, user-verified: DPMS off/on several times, picture + backlight + touch OK). Three causes:
  1. Panel bias never re-enabled: the panel driver programs the KTZ8866 bias (OUTP/OUTN +-6.0 V, 0x0C/0x0D/0x0E/0x09)
     through `lcd_bl_i2c_m_client` from the vendor `ktz8866.ko`, which never probed (both chips are bound to
     `opd_ktz8866_bl`) -> NULL client -> writes silently skipped; after HWEN low the chip is reset -> no panel bias
     -> black, ESD GPIOs 1/1, endless ESD recovery. `patches/0016-ktz8866-adopt-bound-i2c-clients.patch`: at init
     the vendor module borrows the already-bound clients 6-0011/11-0011 (bus_find_device_by_name). ESD reads 0/0.
  2. Touch dead after a panel power cycle (TDDI: the touch controller is reset with the panel and needs its firmware
     again). `mtk_disp_notifier_*` were no-op stubs, so the oplus touch driver never got BLANK/UNBLANK.
     `patches/opd_oplus_stub.c` now has real blocking notifier chains (register + call_chain + sub_*), same CRCs as
     mediatek-drm imports; `opd_disp_cc.ko` dropped from `load_order`. Touch resume re-downloads fw 0x14 in ~0.2 s.
     (wlan/bt/conninfra also receive blank events now, as on Android.)
  3. Backlight off after power-on (chip reset). `opd_ktz8866_bl` registers on the display notifier and re-applies its
     level 100 ms after UNBLANK; it also re-checks the BL enable bit instead of trusting its cache.
  MIPI TX HSTX swing becomes 0xE (Android value) after the first power cycle (LK leaves 0x8; harmless either way).
- Power key (`opd-standby`): on mediatek-drm it now really powers the panel down (`xset dpms force off`, touch
  xinput-disabled, bl_power 4) and back on; state is read from X (`xset q`) so a DPMS wake by X stays in sync.
  On the simpledrm fallback it only switches the backlight. User-verified.
- Suspend (s2idle) on mediatek-drm retested 12-15 night -- WORKS, but left disabled (`AllowSuspend=no`, user's choice):
  10 s / 120 s / 300 s `systemctl suspend` + RTC wake, picture + backlight + touch + Wi-Fi fine after resume
  (user-verified), no OVL underflow / smi hang. Fixes needed on the way:
  1. Hang in `mtk_drm_sys_suspend` -> `drm_atomic_helper_suspend` (CRTC on): the PM core's VT switch
     (`pm_prepare_console`, taken when the pm_vt_switch list is empty) made Xorg drop DRM master -> fbdev restore ->
     panel back on right after "PM: suspend entry". `opd_ktz8866_bl` now calls `pm_vt_switch_required(dev, false)`;
     console_suspend must stay Y (N forces the VT switch -> hang), so the ramoops console stops at suspend entry.
  2. `opd-sleep` post hook: `x dpms force on` first, wait for the connector to report On, then restore bl_power
     (writing it while the panel/KTZ8866 is unpowered fails with ENXIO).
  3. Debug aid: `touch /run/opd-sleep-keep-wdt` leaves the HW watchdog armed during the suspend, so a hang ends in a
     warm watchdog reset that keeps ramoops (a long power-key press is a cold reset). Remove it for real suspends,
     otherwise the watchdog resets the SoC ~30 s in.
  Tests: `scratch/suspend_test2.sh [s] [keepwdt]` (runtime AllowSuspend=yes drop-in in /run, RTC alarm, waits for
  the cycle), `scratch/suspend_power.sh [s]` (coulomb counter delta with the charger in HZ).
  Power (battery, charger in HZ = `/sys/module/opd_mt6375_chg/parameters/hz`, new): screen on ~600 mA, awake screen
  off ~296 mA, s2idle ~244 mA. Every deep cpuidle state (cpuoff .. system-vcore) is REJECTED by the firmware even at
  runtime (only WFI is ever entered): the MTK LPM/SPM/MCUPM modules (`drivers/misc/mediatek/lpm`, `mcupm`) are not
  built/loaded. That is the next big power item (Android deep sleep is ~10-20 mA). On USB the Mac supplies less than
  the screen-on draw, so the battery slowly drains while in use and charges (+~250 mA) while suspended.
  If suspend is enabled later: user prefers "auto-suspend a few minutes after the power key blanked the screen,
  power key wakes"; set `AllowSuspend=yes` in `rootfs/overlay/etc/systemd/sleep.conf.d/opd2407.conf` (+ tablet).
- 12-15 evening: mediatek-drm output on the panel is GARBLED (coloured snow; touching the left half changes the noise in
  the bottom right, and vice versa) -- it had never been checked visually before; all "picture OK" reports up to then
  were simpledrm. Tablet left on `MODE=simpledrm` (`/etc/opd-display.conf`).
  Register comparison (`scratch/regdump/opd_regdump.ko`, `/proc/opd_regdump`; logs `logs/regs_*`):
  DSC wraps and DSI0/1 config are identical between LK (simpledrm boot) and mediatek-drm, except that LK runs the
  stream through DSC wrap 0x1420c000 and the kernel through 0x1400c000 (+ OBUF 0x074 0x190 vs 0x185). The mmsys
  DL_VALID/READY status (0x14000C00..) shows LK uses a short path, the kernel the full PQ path (many direct links).
  Next: dump the kernel path components (OVL/blender, PQ blocks, ODDMR/SPR/postmask/dither, merge) and try a minimal
  path / PQ bypass; check DSC wrap <-> DSI routing.
- 12-15 night: garbling SOLVED (workaround). The picture is fine until the first atomic commit; every hardware-cursor
  move (touch -> cursor jumps) is a commit, and each commit garbles the *other* half of the panel (touch right -> left
  half snow, bottom ~5/6). Xorg now uses `Option "SWcursor" "true"` (written by `opd-display-init`) -> no commits
  while drawing (ShadowFB, no flips). User-verified: no snow on touch/windows, orange-state overlay gone, 180 deg
  `xrandr` rotation (a full modeset with a new fb) also clean. Root cause of the cursor-commit corruption not fixed
  (probably the dual-pipe plane split for a small plane on one half).
  Comparison tooling: `echo diagnose > /proc/mtkfb; cat /proc/mtkfb` works on BOTH Android (Magisk su) and Linux
  (full OVL/PQ/DSC/DSI/MIPI register dump in the logger buffer); `scratch/disp/diagdiff.py` diffs two dumps per
  section (`logs/android_disp/diag.txt` vs `logs/linux_disp/diag.txt`). Android has the same helper options
  (PRIM_DUAL_PIPE=1), same path, same DSC/DSI config. One real difference: MIPI TX VOLTAGE_SEL (0x11e50008/0x11e60008)
  HSTX_LDO_REF_SEL is 0xE on Android (`oplus_enhance_mipi_strength = 2` from the panel probe) but 0x8 on Linux --
  not the cause of the snow; check whether it matters for the panel power-cycle bug.
  `scratch/regdump/opd_regdump.ko` can now also write: `echo "w 0xADDR 0xVAL" > /proc/opd_regdump`.
  `scratch/auto_recover.sh`: `touch scratch/auto_recover.pause` keeps the tablet in Android.
- 12-15 user tests (simpledrm): touch OK, Wi-Fi OK, brightness slider + auto-brightness OK, Sound Test (speakers + mics)
  OK, battery display OK. Power key -> `opd-standby.service` (short press: backlight off + touchscreen xinput-disabled,
  press again: on; panel stays powered; long press 5 s = poweroff via logind) OK; XF86PowerOff -> logout binding removed.
  Desktop icons (single click): Brightness, Sound Test, Auto Rotate (`opd-rotate-toggle`, polkit rule
  `50-opd2407.rules` lets group sudo start/stop opd-autorotate). Auto-rotate mapping `/etc/opd-autorotate.conf`
  MAP="1:normal 2:right 3:inverted 0:left" (dev_orient 1 = landscape, 0 = portrait with the charging port down);
  OUTPUT=auto (None-1 on simpledrm, DSI-1 on mediatek-drm); xinput devices are addressed by id (name is ambiguous).
- System language switched to English (`/etc/default/locale`, `/etc/locale.conf` LANG=en_US.UTF-8); zh_CN locale kept.

## GPU (12-15) -- kernel side and Vulkan work, loaded at boot by opd-gpu.service
- Build: `tools/build_gpu_modules.sh` (kbase r44p1 OOT) + device modules with `kernel/device_modules.Kbuild`
  (`obj-y += drivers/gpu/mediatek/`) and the GPU configs in `kernel/opd2407.config` (MTK_GPU_SUPPORT, GPUFREQ_V2,
  SSPM v3, QOS, PBM, MDPM). DLPT / low-battery / battery-OC / GPU power throttling stay off: `pmic_lbat_service`
  clashes with `opd_conn_stub` (`lbat_user_register`). `patches/0017` makes `register_dlpt_notify` `static inline`.
  None of these configs touch vmlinux, so the boot image is unchanged.
- Load order (`scratch/gpu/gpu_load_order.txt`, `scratch/gpu/gpu_load.sh`, modules in `/usr/local/lib/opd-gpu/modules/`):
  mtk-mbox-mailbox, mtk_mdpm, mtk_pbm, sspm_v3, mtk_qos, gpueb, mtk_gpu_hal, mtk_gpufreq_wrapper, mtk_gpufreq_mt6897,
  mtk_gpu_qos, ged, mali_prot_alloc, mali_mgm, mali_kbase.
- `mtk-mbox-mailbox.ko` (tinysys mailbox) was never loaded on Linux, so `firmware:scmi` stayed in deferred probe and
  `get_scmi_tinysys_info()` returned NULL: `sspm_v3` oopsed in `sspm_plt_init` (pstore 20261215_140421), and the
  display chain logs `mminfra_check_scmi_status: tinfo is wrong`. With it loaded: "SCMI Protocol v1.0 'mtk:mtk'",
  `scmi-tinysys` binds, SSPM / QOS IPIs work.
- Result: gpueb probe and reserved memory identical to Android, `/proc/gpufreqv2` (65 working OPPs, GPUEB mode),
  ged probe done, `mali 13000000.mali: Probed as mali0`, arch 11.8.10 r1p3. CSF firmware 0x2050000
  (git_sha 9f6c2edb..., same as Android) boots on the first context (`scratch/gpu/mali_probe.py`); GPU powers off when idle.
- User space: PanVK-kbase (VagnerSilva/panvk-g615 v3.0.0, glibc prebuilt, Mesa 27.0-devel) as
  `/usr/local/lib/panvk/libvulkan_panfrost.so` + `/etc/vulkan/icd.d/panvk_g615.json`. `vulkaninfo`: Mali-G615 MC6,
  Vulkan 1.4. `vkcube` on X11 renders correctly, ~2000 fps (500x500).
- Boot: `mtk-mbox-mailbox` is now in the display chain (`opd-display/load_order`, before `tinysys-scmi`), so SCMI
  binds at boot (also fixes `mminfra ... tinfo is wrong`). `opd-gpu.service` (`/usr/local/sbin/opd-gpu-init`, after
  opd-display) loads `/usr/local/lib/opd-gpu/load_order` in ~1 s, with the same crash guard as opd-display
  (`/var/lib/opd-gpu/{pending,disabled}`, `/etc/opd-gpu.conf` `MODE=off`).
- DVFS: GED's timer-based policy (100 ms, `[GED_K] Timer kicked` in `/sys/kernel/debug/ged/logbufs/ged_dvfs_debug`)
  works. GED tuning is identical to Android (loading mode 5, margin 530), but Android also gets frame hints (KPI);
  with the timer only, mode 5 settles at 480-600 MHz under 98-100 % load (vkmark 1080p 635). opd-gpu-init sets
  `dvfs_loading_mode=0` (GPU active time): full load -> 1400 MHz (vkmark 1080p ~1200, 2800x2000 600), idle -> GPU
  powered off. 60 s full load at 1400 MHz: 55 -> 64 'C (GPUEB and soc_max), still rising slowly. No AP-side GPU
  cooling device on Linux (THERMAL_AP limiter unused) -> `MAX_OPP` in `/etc/opd-gpu.conf` caps it if needed.
  vkcube on X11 barely loads the GPU (presentation is a CPU copy). After boot GED skips its first 200 DVFS rounds
  (`MTK_DEFER_DVFS_WORK_MS`/50 ms, counted only while the GPU is powered, 100 ms each): the first ~20 s of GPU
  activity run at the lowest OPP.
- `patches/0018`: kbase printed `kbase_csf_cpu_queue_read_dump_req ... Status failed` (dev_info) on every event read
  from PanVK (~10/s) -> dev_dbg.
- OpenGL (12-15): Debian's Mesa 25.0 Zink on top of PanVK -> OpenGL 4.6 core / GLES 3.2, "zink Vulkan 1.4(Mali-G615 MC6
  (MESA_PANVK))", GLX and EGL (X11, device). Xorg modesetting has no glamor -> no DRI3, so Zink needs
  `LIBGL_KOPPER_DRI2=1` (presents through PanVK's X11 WSI, a CPU copy). `/etc/X11/Xsession.d/45opd-gpu-zink` exports
  `MESA_LOADER_DRIVER_OVERRIDE=zink LIBGL_KOPPER_DRI2=1` for the session when `/dev/mali0` exists (`ZINK=0` in
  `/etc/opd-gpu.conf` turns it off). glmark2 800x600 subset: llvmpipe 147 -> Zink 689 (terrain 7 -> 223 fps);
  full glmark2 1280x800: 563, all scenes pass, no kbase errors; most scenes cap at ~630 fps (presentation copy).
  Firefox ESR runs with PanVK loaded in the parent process (WebRender on the GPU). xfwm4 compositing is off (no GL).
- Zero-copy presentation and the self-built Mesa: see "Own Mesa + Xorg glamor" below (12-16).
- Open: FW idle policy (Android: enabled via KPI) left off.

## GPU zero-copy (12-15) -- proven at the KMS level
- `scratch/gpu/zerocopy/kms_vk_zc.c` (build in the arm64 `rootfsbuild` container: gcc + libdrm-dev + libvulkan-dev):
  mediatek-drm dumb BO (or dma-heap buffer -> PRIME import) -> dma-buf -> Vulkan import
  (`VK_EXT_external_memory_dma_buf` + DRM modifier LINEAR, explicit pitch) -> PanVK renders -> `drmModePageFlip`.
  2800x2000@120: 1200 flips, 110 fps (render-then-flip, serial), pixel readback from the scanout memory correct,
  no kernel errors. `ZC_NOFLIP=1` runs next to X, `ZC_SRC=linear|optimal` uses Vulkan-owned images, `ZC_HEAP=system|
  mtk_mm` allocates from `/dev/dma_heap`.
- Speed: every imported dma-buf (dumb, system, system-uncached, mtk_mm) rendered at ~9.5 ms per 2800x2000 frame vs
  0.7 ms for a Vulkan-owned linear image. Cause: PanVK-kbase imports with `BASE_MEM_COHERENT_SYSTEM` (0x400) and the
  GPU runs in ACE-lite coherency (mode 0), so every GPU access to the import snoops the CPU caches.
  `PANVK_KBASE_IMPORT_CLEAR=0x400` -> 0.91 ms, readback still correct (scanout buffers are not CPU-cached anyway).
  `BASE_MEM_IMPORT_SHARED` alone makes no difference.
- GBM on card1 works (`scratch/gpu/zerocopy/gbm_probe.c`: SCANOUT BO 2800x2000, stride 11264, AddFB2 OK), but EGL/GL
  on it is llvmpipe even with `MESA_LOADER_DRIVER_OVERRIDE=zink`: zink's `zink_render_rdev()` (Mesa 25.0) requires a
  DRM render node on the fd and mediatek-drm is display-only -> no Zink for Xorg glamor / DRI3 / GBM compositors.
  PanVK also reports `VkPhysicalDeviceDrmPropertiesEXT` hasPrimary = hasRender = false (no DRM node for kbase).
- Needed for the desktop (done 12-16, below): an own Mesa build (PanVK patches) with zink accepting a KMS-only fd (+ fixed import flags),
  then either Xorg glamor on zink (DRI3, GPU blits, flips for fullscreen) or a Wayland compositor with a Vulkan renderer.

### Own Mesa + Xorg glamor + dma-buf DRI3 (12-16) -- default, zero copy
- Own Mesa (`tools/build_mesa.sh`): panvk-g615 3.0.0 series (Mesa 651a12d357, 227 patches, profile g615-v11-csf) +
  `patches/mesa/0001..0004`, arm64 `debian:trixie` container `mesabuild`, prefix `/opt/mesa-opd` (zink, llvmpipe,
  softpipe; PanVK-kbase; GBM/EGL/GLX via glvnd). Picked up system-wide by `/etc/ld.so.conf.d/00-opd-mesa.conf`, Vulkan
  ICD `/etc/vulkan/icd.d/panvk_g615.json` -> `/opt/mesa-opd/lib/libvulkan_panfrost.so` (replaces the prebuilt v3.0.0).
  - 0001 zink accepts a display-only KMS fd (no render node -> default Vulkan device)
  - 0002 PanVK-kbase: BOs without `WB_MMAP` come from `/dev/dma_heap/system-uncached` (write-combined CPU mapping)
    and, like external imports (scanout / DRI3 buffers), are imported without `BASE_MEM_COHERENT_SYSTEM`; only
    CPU-cached BOs stay system-coherent. kbase rejects MEM_SYNC on imports, so a cached (system heap) BO imported
    non-coherent gave the GPU stale command streams/descriptors -> `TRANSLATION_FAULT`s, zink "DEVICE LOST", frozen X
    and twice a hard reset (first version of 0002). Coherent everywhere is safe but slow (snooping): glmark2 426.
  - 0003 EGL platform_drm (GBM) accepts the KMS-only device for zink (EGLDevice = software device)
  - 0004 driconf: kernel driver `mediatek` -> `dri_driver=zink` (no env override needed)
- Xorg: `/usr/local/bin/opd-Xorg` (lightdm `xserver-command`) switches the generated xorg.conf to `AccelMethod glamor`
  (no ShadowFB) when `/dev/mali0` and `/opt/mesa-opd` exist -> "glamor X acceleration enabled on zink Vulkan 1.4
  (Mali-G615 MC6)", DRI3 + AIGLX on zink; falls back to the shadow fb with `GLAMOR=0` in `/etc/opd-gpu.conf`, on
  simpledrm, or after 4 glamor starts in one boot; writes `/run/opd-xorg/accel`. `opd-gpu.service` runs before the
  display manager. `Xsession.d/45opd-gpu-zink`: with glamor `PANVK_KBASE_DRI3=1` (PanVK presents dma-bufs; needs
  `/dev/dma_heap/system{,-uncached}` for the video group, `70-opd-dma-heap.rules`; `KBASE_DRI3=0` -> SHM images),
  otherwise the old kopper path.
- vblank: Present (vsynced swaps) hung and from then on every `WAIT_VBLANK` timed out: the MTK idle manager entered
  idle whenever the vblank refcount was 0 -- also for the moment between one delivered event and the next request,
  while DRM keeps vblank enabled (vblankoffdelay). Idle stops the vblank irq, and as vblank is never re-enabled,
  `enable_vblank()` never kicks the pipe out of idle. `patches/0019` (mtk_drm_lowpower.c): enter idle only when vblank
  is disabled too. `scratch/gpu/zerocopy/vblank_test.c` (WAIT_VBLANK, events, CRTC sequence) 8/8 runs at 120 Hz;
  `enable_idlemgr:0` in `/sys/kernel/debug/mtkfb` also fixed it but costs ~40-100 mA. Idle desktop still ~-200 mA.
- Page flips: modesetting never flips while the software cursor is visible (`SWcursor`, needed on this panel) and has
  no async flips here (no `DRM_CAP_ASYNC_PAGE_FLIP`), so only vsynced fullscreen windows with a hidden cursor are
  scanned out directly; `unclutter-xfixes` (`/etc/default/unclutter`: `--timeout 3 --hide-on-touch`) hides it.
  Everything else is a GPU blit by glamor.
- Results (2800x2000 panel, 120 Hz): glmark2 1280x800 windowed 655 (563 with the CPU-copy path), full suite clean;
  fullscreen `build` unsynced 372-418 fps (125 before: CPU copy), vsynced 120 fps with flips at ~14 % CPU each for
  Xorg and glmark2 (before: 1.4 + 0.4 cores at 125 fps); full fullscreen suite (vsync and unsynced) without GPU
  faults, X responsive, vblank OK afterwards.
- Debug notes: Xorg debug symbols `xserver-xorg-core-dbgsym` (debian-debug); `tools/build_mesa.sh --debug` keeps
  Mesa's. Deadlock signature of a GPU fault: Xorg in `zink_batch_usage_unflushed_wait` (device lost, batch never
  submitted); kbase page faults show the MTK `[mmu]` map/unmap log.

### GPU memory bandwidth (12-16)
- `scratch/gpu/bw/vk_bw.c` (+ `bw_*.comp`, SPIR-V headers via `glslangValidator --vn`): Vulkan compute read / write /
  copy and `vkCmdCopyBuffer` / `vkCmdFillBuffer` on 256 MiB buffers, GPU timestamps, GPU pinned at 1400 MHz
  (`custom_boost_gpu_freq` 0), DDR at 8533 Mbps throughout (DVFSRC dump; LPDDR5X 64-bit: 68.3 GB/s theoretical).
- Best: copy 53.3 GB/s (read + write, `vkCmdCopyBuffer` or one uvec4 per thread), read 45.3 GB/s (512 workgroups),
  write 42.5 GB/s (`vkCmdFillBuffer` / shader with >= 16k workgroups) -> 62-78 % of theoretical, with the panel
  scanout (~1.3-2.7 GB/s) running alongside. Same for all three memory types (incl. HOST_CACHED) and for dma-heap vs
  native kbase allocations. NBD root does not matter (all data in DRAM).
- Note: DDR stays at 8533 Mbps even on an idle desktop (DVFSRC never scales down) -> power to-do.

## Steam via FEX-Emu (12-16)
- Storage: `rootfs/debian.img` grown 6G -> 16G (sparse; `truncate`, restart `com.opd2407.nbd` while the tablet is in
  Android, then online `resize2fs /dev/nbd0`). `nbd_server.py` reads the size only at start. Mac has ~13 GiB free:
  do not grow the image further without more space on the Mac or an external disk.
- NBD throughput: ~35-37 MB/s read and write (fsync) = USB 2.0 limit; the gadget enumerates at high-speed although
  the UDC supports super-speed-plus (to-do: USB3 link). Readahead size makes no difference.
- FEX-2612.1 built by `tools/build_fex.sh` (container `fexbuild`, thunks off for now) -> `/opt/fex`, binfmt
  `FEX-x86`/`FEX-x86_64` in `/etc/binfmt.d`, `/etc/ld.so.conf.d/10-fex.conf`, `/etc/profile.d/fex.sh` (PATH).
  x86 rootfs: FEX Ubuntu 24.04 erofs `/opt/fex-rootfs/Ubuntu_24_04.ero` loop-mounted (fstab) at
  `/opt/fex-rootfs/ubuntu2404`; `~/.fex-emu/Config.json` (root, opd) sets `RootFS`.
- 39-bit VA (kernel `ARM64_VA_BITS=39`) is enough so far: x86-64 guests get a 512 GB address space, 8x1 GB mmap OK,
  high hints fall back low. Steam (`~/steam-pkg`, launcher 1.0.0.87, `FEXBash -c '.../bin_steam.sh -no-cef-sandbox'`)
  bootstraps, updates to the 64-bit client (steamrt64), steamwebhelper runs, store/library render, login works
  (steam ~97 GB VIRT, webhelper ~55 GB). Proton/Wine not tested yet.
- FEX thunks (12-16): `tools/build_fex.sh` now builds GL/EGL/Vulkan/drm/... thunks (guest x86 + i386, host arm64).
  Enabled: GL, Vulkan, drm (`~/.fex-emu/Config.json` `ThunksDB`). x86 `vulkaninfo` -> PanVK, x86 `glxinfo` -> zink on
  PanVK (GL 4.6, host Mesa 27), x86 `vkcube` renders; x86 `glxgears` 350-420 fps vs native 570-590.
  EGL thunk left off: x86 `eglinfo` fails with `undefined symbol: eglGetConfigs`.
- Steam runs its client in pressure-vessel (steamrt3c). Inside, the guest opens GL from
  `/usr/lib/pressure-vessel/overrides/lib/x86_64-linux-gnu` -> `/var/pressure-vessel/gfx/main/...` and the env points
  `VK_ICD_FILENAMES`/`VK_DRIVER_FILES`/layer paths at x86 ICDs, which the host Vulkan loader (in Zink and the Vulkan
  thunk) also reads -> no driver. Fixes: `patches/fex/0001` (every host thunk lib drops those vars and sets
  `VK_DRIVER_FILES=$FEX_HOST_VK_DRIVER_FILES`), `/etc/X11/Xsession.d/46opd-fex` exports
  `FEX_HOST_VK_DRIVER_FILES=/opt/mesa-opd/share/vulkan/icd.d/panfrost_icd.aarch64.json`, user `ThunksDB.json`
  (`/etc/skel/.fex-emu/`) adds the pressure-vessel gfx paths. Test x86 programs inside the container with
  `.../steamrt64/pv-runtime/steam-runtime-steamrt/run -- <x86 binary>` (plain `glxinfo` there is the native arm64 one).
- Steam UI now GPU composited: CEF `gl=egl-angle,angle=opengl`, renderer "ANGLE (zink ... Mali-G615 ...) Mesa 26.1.6"
  = x86 Mesa (EGL not thunked) on the Vulkan thunk -> PanVK; `gpu_compositing: enabled`, no GPU faults. CPU on the
  animated store page ~60 % for one webhelper process (was software rendering before).
- zram (12-16): 3.7 GB zstd swap (`systemd-zram-generator`, `vm.swappiness=150`), modules see BUILDING.
- GPU compute (12-16, `scratch/gpu/bw/vk_flops.c`, 1400 MHz): FP32 FMA 1.04 TFLOPS (97 % of 6 cores x 64 FMA x
  1.4 GHz), FP16 2.08 TFLOPS. Steam Deck: 1.6 / 3.2 TFLOPS, 88 GB/s -> ~65 % of its GPU on paper.
- Launcher: `/usr/local/bin/opd-steam` (menu entry "Steam (FEX)"), fetches `steam_latest.deb` on first run.
- Balatro (12-16, Proton Experimental + SLR 4.0): runs; path Wine opengl32 -> FEX GL thunk -> native zink -> PanVK.
  First launch (prefix creation) ~4 min. `GALLIUM_HUD` FPS at 2240x1600 window (Windowed, vsync off) on the 2800x2000 desktop: main menu ~135,
  in a round avg 100 (p5 82, p50 102, 176 samples), collection overlay with heavy blur ~36. Game process ~210 % CPU,
  Xorg ~40 %; SoC 81 C, battery ~-1.47 A; Steam + game 5.9 GB RAM + 1 GB zram.
- `opd-game %command%` (launch option for every game): raises the game's first window once -- Steam Big Picture
  stays fullscreen on top on X11, so games (e.g. Stardew Valley, native x86 Linux build, GL thunk) ran hidden behind
  it; BPM "Resume" itself raises the game fine. Per-game `gs=WxH` (gamescope, below) or `res=WxH` (-> opd-lowres)
  from `~/.config/opd-game.conf`.
  Steam's slow downloads (~10 Mbps vs ~50-110 Mbps raw Wi-Fi): `~/.local/share/Steam/steam_dev.cfg` with
  `@nClientDownloadEnableHTTP2PlatformLinux 0` + `@fDownloadRateImprovementToAddAnotherConnection 1.0` (untested yet).
- Kernel panic (12-16) on an Xorg GPU fault while an x86 glmark2 ran on the GL thunk: kcpu FENCE_SIGNAL timeout ->
  `kbasep_csf_sync_kcpu_dump_locked` sums `snprintf` returns past its 256-byte buffer -> UBSAN bounds BRK. Fixed by
  `patches/0020` (`scnprintf`). The underlying glamor fault is not investigated.
- Lower render resolution (12-16): `/usr/local/bin/opd-lowres WxH [cmd]` shrinks the X screen and lets Xorg scale it
  to the panel (RandR `--scale-from`, panel stays 2800x2000@120); with a command it restores on exit. Steam launch
  option: `opd-lowres 1400x1000 %command%` (set it in the Steam UI -- Steam rewrites localconfig.vdf on exit).
  mediatek-drm quirk: `mtk_drm_crtc_mode_check()` copies the panel mode into the CRTC state even when disabling, so
  Xorg's disable + same-mode re-enable fails with "active without enabled" (EINVAL) and the panel stays off; the
  script always switches via another refresh rate (60 <-> 120). Kernel fix (skip the copy when !enable) still TODO.
  Balatro borderless at 1400x1000: menu ~210 fps (was ~135), collection overlay ~150 (was ~36), in a round avg 112
  (p5 84, was 100) -> in-game is CPU bound (game ~170-210 % CPU under FEX), not GPU. SoC ~80 C, ~-1.6 A, vsync off.
- gamescope (12-16, `tools/build_gamescope.sh` -> `/opt/gamescope`, 3.17.1): nested on Xorg (SDL backend, PanVK
  swapchain to Xorg via DRI3), per game `gs=WxH` in `~/.config/opd-game.conf` -> `gamescope -w W -h H -W 2800 -H 2000 -f -- <game>`
  (plain bilinear scaling, no upscaler by default; optional `filter=fsr|nis|nearest|pixel`, `sharp=N`). wlroots 0.20 needs
  newer wayland/libdrm/xkbcommon/pixman/wayland-protocols than trixie -> built into /opt/gamescope (rpath).
  `patches/gamescope/0001`: PanVK-kbase has no DRM node ("physical device has no render node") -> use the
  mediatek-drm KMS node (card1) as the dma-buf main device (Xwayland then runs glamor on zink via GBM, DRI3 +
  Present inside gamescope) and skip explicit sync (mediatek-drm has no syncobj). From Steam's FEX shell the native
  gamescope starts fine and runs the x86 game via binfmt.
  Stardew Valley title screen (game caps at 60): native 2800x2000 60.1 fps; gamescope 1400x1000 linear 59.9, FSR
  54.9 (FSR pass costs a few fps on this GPU). Do not use `-r` (nested refresh): with `-r 60` every config dropped
  to ~47 fps (timer vblank vs the game's vsync). vkcube through the whole chain ~110 fps uncapped. GED GPU load
  reads 93-98 % in every case (also native), so it is no headroom measure here. One Stardew segfault in ~15 launches
  (FEX side, not reproduced since).
- Performance overlay (12-16): MangoHud 0.8.4 `mangoapp` (what SteamOS' Performance Overlay is) built with
  gamescope into /opt/gamescope; opd-game passes `--mangoapp` unless `hud=off`. mangoapp is a separate native
  process fed frame times by gamescope, so x86 games under FEX need nothing injected. `/etc/MangoHud.conf`: one
  horizontal bar on the top edge, `offset_x=100` so the rounded panel corner does not cut it (MangoHud's top-center
  shifts a horizontal bar left by `table_columns * 64` px), font 36; FPS + frametime, CPU load/clock/temp, GPU
  load/clock/temp, RAM, battery % + W; live reload on edit, Right Shift + F12 toggles. `patches/mangohud/0001`:
  GPU via the GED HAL (`gpu_utilization`, `current_freqency`, made 0444 by opd-gpu-init; `gpu1/2` zones read
  -274 C while the GPU is off), `soc_max` as CPU temp, `battery` (type Battery, scope System) instead of BAT*.
  Stardew title: GPU 97-98 % 1400 MHz, SoC 74-81 C, ~5-6 W, 55-63 fps. FEX stats (`fex_stats`) stay empty: this
  FEX build publishes no stats shm. Once (first try) the bar did not appear in an upscaled fullscreen gamescope;
  not reproduced in 6 later starts.
- Crash capture (12-16): `debug=on` in opd-game.conf runs the game as a child of opd-game and writes
  `~/opd-game-logs/<appid>-<time>.{env.txt,out.log,fex.log,dotnet.*,core}` (FEX_SILENTLOG=0/FEX_OUTPUTLOG, .NET
  crash report + minidump, `ulimit -c` 3 GB; core_pattern is plain `core`, moved out of the game dir; a FEX core is
  sparse: 1.7 GB apparent, 6.6 MB on disk for a crashed bash). Stardew Valley segfaulted (SIGSEGV, no kernel/GPU
  message, no .NET error log) ~1 min after start while picking a save in the load menu, launched from Steam
  without opd-game; also once in ~15 test launches.

## Game controller over Bluetooth (12-16) -- Flydigi APEX 5 works in Xbox and Switch mode
- Xbox (PC) mode ("Xbox Wireless Controller", 045e:02e0 fw 0903, classic BT) -> built-in `hid-microsoft`: event5
  (+kbd for the guide key), sticks 0..65535, analog triggers ABS_Z/ABS_RZ 0..1020, D-pad hat, buttons verified.
  Preferred (Xbox layout, analog triggers).
- Switch mode ("Pro Controller", 057e:2009) -> built-in `hid-nintendo`: "Nintendo Switch Pro Controller" (event5,
  IMU event6), digital ZL/ZR. Each mode has its own BT address; both bonds can coexist. Reconnect: press HOME.
  Steam needs hidraw/uinput access: `/etc/udev/rules.d/60-steam-{input,vr}.rules` (copied from steam.deb, overlay).
- Pairing quirk (both modes): the pad keeps the bond only if the HID channels come up on the pairing connection.
  Procedure (`scratch/bt/pad_pair.sh <MAC>`): pad in Connect -> Re-pairing, `bluetoothctl trust`, `pair`, `connect`
  back to back; the pad then drops (it opens a second HID channel set reusing a busy source CID -> refused) and
  reconnects ~5 s later opening HID itself. GUI pairing (blueman) alone leaves the pad in "pairing".
- BLE mode ("Flydigi APEX 5", HOGP): legacy SMP, encryption OK, but the pad never distributes its keys -> SMP
  timeout. It also crashed bluetoothd 5.82 (SIGSEGV in discovery_op_complete, the pad hides its HID service until
  encrypted) -> `patches/bluez/0001` = upstream a338533f913b, `tools/build_bluez.sh` -> bluez 5.82-1.1+opd1
  (installed + apt-mark hold on the tablet: bluez, bluez-obexd, libbluetooth3).
- After `systemctl restart bluetooth` the adapter came up unpowered once (`bluetoothctl power on`); blueman-applet
  must be restarted after a bluetoothd restart or pairing fails with "No agent available". Not investigated.
- The pad's 2.4G dongle is the other option once the USB port is free (rootfs no longer on NBD).

## VNC (12-16)
- Mac Screen Sharing got no picture although x11vnc listened and served other clients (`scratch/vnc/rfb_snap.py`
  fetched frames): the Screen Sharing socket was never read (Recv-Q grew). `systemctl restart x11vnc` fixed it.
  Cause unknown (x11vnc starts right after Xorg/glamor); a runtime drop-in (`/run/systemd/system/x11vnc.service.d/`,
  gone after reboot) runs it without `-quiet`, log `/root/x11vnc.log`.
