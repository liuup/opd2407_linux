# Native Linux on the OnePlus OPD2407 tablet (MediaTek MT6897)

![Debian 13 + XFCE on the OPD2407 (VNC view): Thunar, terminal with fastfetch](pics/desktop.png)

Debian 13 (trixie) + XFCE running natively on the OPD2407 tablet, next to the stock Android 15.
The Linux kernel is the vendor 6.1 GKI kernel with MediaTek/OPLUS vendor modules (plus patches and a few
small drivers of our own); the root filesystem is served from a Mac over USB (NBD).

> **Status: personal research project, not an installer.** It runs on one device, from one Mac. Expect to read
> the scripts and `STATUS.md` before doing anything. Flashing a boot partition can brick a device -- you are on
> your own.

## Design

- **Android stays intact.** Linux lives only in the **slot B** boot partition. Slot A, `userdata`, preloader, LK
  and the partition table are never written.
- **One-shot boot.** `tools/boot_linux.sh` (run while the tablet is in Android with adb + Magisk root) sets slot B
  to priority 15 / 1 try / not successful in `misc` and reboots. Any reboot, panic or watchdog reset in Linux
  therefore falls back to Android automatically.
- **Boot image**: kernel + our initramfs packed as a boot image v4 (`tools/mkboot_v4.py`) and spliced onto the stock
  `boot_b` image so its AVB footer stays in place (`tools/splice_avb.py`; the bootloader is unlocked, "orange state").
- **Root over USB**: the initramfs (`initramfs/rootfs/init`) brings up a USB ACM + NCM gadget (`usb0` =
  192.168.7.2, Mac = 192.168.7.1), attaches `/dev/nbd0` from `tools/nbd_server.py` on the Mac with a small static
  netlink NBD client (`tools/nbdroot/nbd-attach.c`) and `switch_root`s into Debian. In Debian
  `opd-nbd-watch.service` keeps the NBD link alive across USB/TCP hiccups.
- **Recovery paths**: USB serial root shell (`tools/rescue_cmd.py`), SSH, VNC, systemd-driven HW watchdog,
  panic -> reboot -> Android; `scratch/auto_recover.sh` saves the pstore/ramoops console of a crashed Linux boot
  from Android and boots Linux again.

## What works

✅ works  ❓ partly works / not fully tested  ❌ not working / not done

| Area | Feature | Status | Notes |
|---|---|:-:|---|
| Display | Panel output | ✅ | `mediatek-drm` (dual DSI + DSC), 2800x2000; simpledrm on the LK framebuffer as automatic fallback |
| | Screen off / on (DPMS) | ✅ | panel power cycles with picture, backlight and touch restored; power key toggles it |
| | Refresh rate | ❓ | 120/144 Hz modes exist, but the panel idles at 60 Hz (Xorg never page-flips) |
| | Hardware cursor | ❓ | cursor commits corrupt the other half of the dual pipe -> software cursor |
| | Auto-rotation | ❓ | `opd-autorotate` installed, disabled until the orientation mapping is verified |
| | GPU acceleration | ❓ | Mali-G615 via vendor `mali_kbase` r44p1 + PanVK-kbase (own Mesa build, `tools/build_mesa.sh`): Vulkan 1.4 (vkmark ~1200 @1080p), OpenGL 4.6 / GLES 3.2 through Zink (glmark2 655), Xorg glamor on the GPU, zero-copy DRI3 presentation (dma-buf, page flips for vsynced fullscreen windows), DVFS 265-1400 MHz, loaded at boot by `opd-gpu.service` |
| Backlight | Brightness control | ✅ | dual KTZ8866 over I2C (`opd_ktz8866_bl`), panel slider + volume keys |
| | Auto-brightness | ✅ | from the ambient light sensor (`opd-autobrightness`) |
| Input | Touchscreen | ✅ | OPLUS NT36532 driver chain + libinput, multi-touch scrolling / zoom in Firefox |
| | Stylus | ❓ | reported as a tablet device; pressure and buttons not verified |
| | Power / volume keys | ✅ | short press = screen off/on, 5 s long press = power off |
| | Pogo keyboard | ❌ | not attempted |
| Wireless | Wi-Fi | ✅ | MT6897 connsys, gen4m driver, NetworkManager, direct internet |
| | Bluetooth | ❓ | `hci0` up, scanning works; pairing audio / HID devices not tested |
| Audio | Speakers | ✅ | 4 AW882xx amps, PipeWire; -6 dB attenuation since there is no DSP speaker protection |
| | Microphones | ✅ | both internal mics, PipeWire default source |
| | Headset / USB-C audio | ❌ | needs USB host |
| Sensors | Accel / gyro / mag / ALS / orientation | ✅ | SCP sensor hub (24 sensors), `opd-sensor` CLI |
| Power | Battery level | ✅ | MT6375 coulomb counter + `opd-powerd`, XFCE battery plugin |
| | Charging | ❓ | works, input limited to 500 mA on the Mac USB port: the battery drains slowly while the screen is on |
| | Thermal / cpufreq | ✅ | `schedutil`, throttling and emergency power-off in `opd-powerd` |
| | RTC / power off | ✅ | with USB attached the PMIC powers back on into Android |
| | Suspend (s2idle) | ❓ | suspend/resume incl. display and touch works, but disabled: ~244 mA vs ~296 mA awake with the screen off |
| | Deep idle / low-power sleep | ❌ | all deep cpuidle states are rejected: the MTK LPM/SPM/MCUPM stack is not ported |
| USB | Gadget (root fs, SSH, serial) | ✅ | NCM + ACM; NBD root reconnects after link drops |
| | Host mode | ❌ | the only USB-C port carries the root filesystem; also needs the MTK TCPC stack |
| Other | Camera | ❌ | not attempted |
| | Root fs on internal storage | ❌ | root runs from the Mac over USB (NBD) |

Details, root causes and measurements: [`STATUS.md`](STATUS.md).

## Repository layout

| Path | Content |
|---|---|
| `STATUS.md` | the real documentation: current state, how each subsystem was brought up, pitfalls, next steps |
| `patches/` | patches against the vendor kernel / modules (targets listed in [`BUILDING.md`](BUILDING.md)) and our own module sources (`opd_*.c`) |
| `case_fix/` | netfilter files whose names only differ by case (the kernel tree on a case-insensitive macOS volume) |
| `kernel/opd2407.config` | kernel config used for the Linux boot image |
| `kernel_config.txt` | stock Android kernel config (`/proc/config.gz`), for reference |
| `initramfs/` | `rootfs/init` (USB gadget, NBD root, rescue shell), `initramfs.list` and module `load_order` for the built-in initramfs |
| `tools/` | Mac-side tools: boot into Linux, build/flash boot images, NBD server, HTTP proxy, ssh/scp/serial helpers, launchd services, module CRC tools |
| `rootfs/build_rootfs.sh`, `rootfs/configure_rootfs.sh` | build the Debian rootfs image (in a privileged `debian:trixie` container) |
| `rootfs/overlay/` | files copied into the rootfs: `opd-*` systemd services and scripts (display, Wi-Fi, BT, audio, sensors, power daemon, standby, suspend hook), udev/X11/systemd config |
| `scratch/` | experiment and test scripts (display, audio, sensors, suspend, register dump module, NBD tests) |

### Not in the repository

Vendor kernel and module sources (see [Upstream sources](#upstream-sources)), built kernels and `.ko` modules,
firmware and NVRAM files taken from the stock Android image, partition backups, the rootfs image, logs and SSH keys.
All of them are listed in `.gitignore`; a fresh clone needs the vendor sources and a module build before the overlay
is complete.

## Upstream sources

| Source | Used for |
|---|---|
| [OnePlusOSS/android_kernel_oneplus_mt6897](https://github.com/OnePlusOSS/android_kernel_oneplus_mt6897) @ [`bdf1628`](https://github.com/OnePlusOSS/android_kernel_oneplus_mt6897/commit/bdf1628572ce25c64d3fd33f09a925d54d616454) | Linux 6.1.128 GKI kernel (OPD2407_15.0.0.1351(CN01), MTK `t-alps-release-u0.mp1.rc-V6.64`); `case_fix/` are files from this tree |
| [OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_mt6897](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_mt6897) @ [`7899d51`](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_mt6897/commit/7899d51d0baf10b258fd9d9f9329770c19d1a87c) | MediaTek `kernel_device_modules-6.1`, connectivity (Wi-Fi gen4m, BT, conninfra), OPLUS touch / panel / audio drivers, device trees; the `patches/*.patch` apply to these two trees |
| [Debian 13 "trixie"](https://www.debian.org/releases/trixie/) (arm64) | root filesystem, built with `debootstrap` from `deb.debian.org` |
| [BusyBox](https://busybox.net/) (Debian `busybox-static` 1.38.0) | initramfs userland |
| [Magisk](https://github.com/topjohnwu/Magisk) | root on the stock Android, needed by `tools/boot_linux.sh` to write `misc` / `boot_b` |
| Stock OPD2407 Android 15 firmware | proprietary firmware blobs and factory NVRAM (Wi-Fi, BT, touch, audio, SCP), stock `boot_b` image + AVB footer; extracted from the device, not redistributed |

The kernel and its modules are GPL-2.0; files derived from them in `patches/` keep that license.

## Usage (on the author's setup)

Building the boot image, the modules and the rootfs from source: [`BUILDING.md`](BUILDING.md).

```sh
tools/install_services.sh install     # Mac: NBD server (rootfs/debian.img) + HTTP proxy as launchd agents
tools/boot_linux.sh                   # tablet in Android, USB to Mac: boot slot B into Linux once
tools/boot_linux.sh --boot IMG        # same, after flashing a new kernel image to boot_b
tools/opd_ssh.sh 'opd-status'         # run a command as user opd; tools/opd_root.sh for root
```

Builds run in Docker: `kbuild` for the kernel and vendor modules (`tools/build_device_modules.sh`), `rootfsbuild`
for the Debian image (`rootfs/build_rootfs.sh`, then `rootfs/configure_rootfs.sh`). Default credentials of the
generated image are in `rootfs/configure_rootfs.sh`; change them before using the image anywhere but over USB.

## Hard-won warnings

- Do not read `/sys/kernel/debug/clk/clk_summary` or other debugfs register dumps: unpowered multimedia domains
  hang the bus -> watchdog reset.
- The display/sensor module stacks must stay outside `/lib/modules` (symbol clashes after `depmod`); they are loaded
  in a fixed order by `opd-display.service` / `opd-sensors.service`.
- Test DRM and suspend changes with `dmesg -w` streamed to the Mac: a hang loses everything on the tablet.

More in [`STATUS.md`](STATUS.md).
