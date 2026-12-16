# Building the images locally

How the kernel / boot image, the kernel modules and the Debian root filesystem are built and deployed on the
author's setup (Apple Silicon Mac, Docker, the tablet in Android with Magisk root). Paths and container names
are the ones the scripts in `tools/` and `rootfs/` expect.

> Flashing writes the **slot B** boot partition and `misc` only. Keep backups of both (step 1), and never write
> slot A, `userdata`, preloader, LK or the partition table.

## Overview

| Output | Built from | Where |
|---|---|---|
| `Image` (kernel + built-in initramfs) | OnePlus kernel tree + `patches/0001-0003` + `kernel/opd2407.config` + `initramfs/` | docker `kbuild` |
| `boot_b` image | `Image.lz4` + stock `boot.img` header data (`tools/mkboot_v4.py`), spliced onto the stock `boot_b` AVB footer (`tools/splice_avb.py`) | Mac |
| vendor kernel modules (`.ko`) | `kernel_device_modules-6.1` + `vendor/` trees + `patches/0004-0018` | docker `kbuild` |
| own modules (`opd_*.ko`) | `patches/opd_*.c` | docker `kbuild` (out of tree) |
| `rootfs/debian.img` | Debian trixie + `rootfs/overlay/` | docker `rootfsbuild` (privileged) |

## 0. Prerequisites

- Docker (Docker Desktop or Colima) running **arm64** containers; Python 3 with `lz4` (`.venv`), Homebrew `lz4`,
  Android platform tools (`adb`, `fastboot`), `expect`.
- A **case-sensitive** filesystem for the kernel sources (the Linux tree has files differing only by case, e.g.
  `xt_DSCP.h` / `xt_dscp.h`). The author uses a case-sensitive APFS sparse bundle (`ksbuild.sparsebundle`, mounted
  at `/Volumes/KSRC`) and the container's own filesystem (`/b`). If the tree was ever checked out on a
  case-insensitive volume, restore the clobbered netfilter files from `case_fix/`.
- Sources (see [Upstream sources](README.md#upstream-sources)), at the commits listed there:
  - `android_kernel_oneplus_mt6897` -> `kbuild:/b/kernel-6.1`
  - `android_kernel_modules_and_devicetree_oneplus_mt6897`: `kernel/kernel_device_modules-6.1` ->
    `kbuild:/b/kernel_device_modules-6.1`, `vendor/` -> `kbuild:/b/vendor`
- Stock files of **your** device (not in the repo): `boot.img` of the running firmware (header reference; the author
  extracted the full OTA payload to `fwmeta/`), firmware blobs and NVRAM for `rootfs/overlay/usr/lib/firmware/`.

## 1. Back up slot B and prepare the A/B control block (once)

With the tablet in Android (adb + Magisk root):

```sh
mkdir -p backup_slot_b backup_misc
for p in boot vendor_boot init_boot dtbo vbmeta; do
  adb exec-out "su -c 'dd if=/dev/block/by-name/${p}_b bs=4096 2>/dev/null'" > backup_slot_b/${p}_b.bak.img
done
adb exec-out "su -c 'dd if=/dev/block/by-name/misc bs=4096 2>/dev/null'" > backup_misc/misc.full.bak.img
# bootloader_control for "A: priority 14, successful / B: priority 15, 1 try, not successful"
python3 tools/abctl.py backup_misc/misc.full.bak.img backup_misc/bc_new.bin 14 1 1 15 1 0
```

`tools/boot_linux.sh` and `tools/splice_avb.py` use `backup_slot_b/boot_b.bak.img` and `backup_misc/bc_new.bin`.

## 2. Build container `kbuild`

```sh
docker run -d --name kbuild -v /Volumes/KSRC/android-root:/src debian:trixie sleep infinity
docker exec kbuild bash -c 'apt-get update && apt-get install -y --no-install-recommends \
  clang-17 lld-17 llvm-17 make bc bison flex libssl-dev libelf-dev python3 cpio kmod dwarves rsync perl lz4'
```

All builds use `PATH=/usr/lib/llvm-17/bin:$PATH` and `make O=out2 ARCH=arm64 LLVM=1 LLVM_IAS=1`.
Do not `docker rm` the container: `/b` lives in its filesystem.

## 3. Kernel sources and patches

```sh
cd /b/kernel-6.1
patch -p1 < 0001-regulator-core-add-regulator_ignore_unused.patch
patch -p1 < 0002-simpledrm-opd2407-fb.patch
patch -p1 < 0003-drm-fb-helper-fix-full-scanline-damage.patch
```

The other patches go to the module trees. Their headers are not uniform, so apply them per file
(`patch <file> < patch`) to these targets:

| Patch | Target file |
|---|---|
| 0004 | `kernel_device_modules-6.1/drivers/iio/adc/mt6375-auxadc.c` |
| 0005 | `vendor/oplus/kernel/touchpanel/oplus_touchscreen_v2/touchpanel_common_driver.c` |
| 0006 | `vendor/mediatek/kernel_modules/connectivity/bt/mt66xx/btif/btmtk_mt66xx.c` |
| 0007 | `kernel_device_modules-6.1/sound/soc/mediatek/common/mtk-sp-spk-amp.c` |
| 0008, 0014 | `kernel_device_modules-6.1/sound/soc/codecs/mt6368.c` |
| 0009 | `vendor/oplus/kernel/audio/codecs/aw882xx/aw882xx.c` |
| 0010 | `kernel_device_modules-6.1/drivers/misc/mediatek/smi/mtk-smi-dbg.c` |
| 0011 | `kernel_device_modules-6.1/drivers/interconnect/mediatek/mmqos-mtk.c` |
| 0012 | `kernel_device_modules-6.1/drivers/gpu/drm/mediatek/mml/mtk-mml-core.c` |
| 0013 | `kernel_device_modules-6.1/drivers/gpu/drm/mediatek/mediatek_v2/mtk_drm_crtc.c` |
| 0015 | `kernel_device_modules-6.1/drivers/misc/mediatek/scp/rv/scp_dvfs.c` |
| 0016 | `kernel_device_modules-6.1/drivers/gpu/drm/panel/ktz8866.c` |
| 0017 | `kernel_device_modules-6.1/drivers/misc/mediatek/power_throttling/mtk_dynamic_loading_throttling.h` |
| 0019 | `kernel_device_modules-6.1/drivers/gpu/drm/mediatek/mediatek_v2/mtk_drm_lowpower.c` |

## 4. Initramfs (built into the kernel)

`kernel/opd2407.config` sets `CONFIG_INITRAMFS_SOURCE="/b/initramfs.list"`; the list
(`initramfs/initramfs.list`) pulls from `/b/rootfs/`:

| In the container | From |
|---|---|
| `/b/initramfs.list` | `initramfs/initramfs.list` |
| `/b/rootfs/init` | `initramfs/rootfs/init` |
| `/b/rootfs/bin/busybox` | Debian `busybox-static` (`dpkg-deb -x busybox-static_*.deb`, `usr/bin/busybox`) |
| `/b/rootfs/bin/nbd-attach` | `tools/nbdroot/nbd-attach.c`, static aarch64 (musl) build |
| `/b/rootfs/lib/modules/*.ko` + `load_order` | the 13 USB / clock / PMIC / watchdog modules from step 6, order in `initramfs/load_order` |

The initramfs is rebuilt with every `make Image`, so changes there only need step 5 again.

## 5. Kernel `Image` and boot image

```sh
docker exec kbuild bash -c 'export PATH=/usr/lib/llvm-17/bin:$PATH; cd /b/kernel-6.1
  mkdir -p out2 && cp /path/to/kernel/opd2407.config out2/.config
  make O=out2 ARCH=arm64 LLVM=1 LLVM_IAS=1 KCONFIG_EXT_PREFIX=../kernel_device_modules-6.1/ olddefconfig
  make O=out2 ARCH=arm64 LLVM=1 LLVM_IAS=1 KCONFIG_EXT_PREFIX=../kernel_device_modules-6.1/ -j10 Image'
docker cp kbuild:/b/kernel-6.1/out2/arch/arm64/boot/Image out_boot/Image
cd out_boot
lz4 -l -12 -f Image Image.lz4                       # legacy LZ4 frame, as the stock kernel
: > empty                                           # no separate ramdisk (initramfs is built in)
python3 ../tools/mkboot_v4.py ../fwmeta/boot.img Image.lz4 empty boot_b_linux_vN.img
```

- The kernel command line is in the config (`CONFIG_CMDLINE`, extended by the bootloader's arguments):
  `regulator_ignore_unused clk_ignore_unused pd_ignore_unused opdfb=0xf93af000,2800,2000,11264 ...`.
- **Size limit**: the image must stay below **17272832 bytes** (offset of the stock vbmeta blob in `boot_b`,
  checked by `splice_avb.py` / `boot_linux.sh`). v12 is ~16.40 MB, so new drivers go into modules, not built-in.
- Changing built-in options changes the kernel ABI (`vmlinux.symvers`): rebuild all modules afterwards.

## 6. Kernel modules

MTK device modules (incremental, log in `kbuild:/b/logs/devmods.log`). The top-level
`kernel_device_modules-6.1/Kbuild` is a trimmed `obj-y` list: copy `kernel/device_modules.Kbuild` over it first.

```sh
tools/build_device_modules.sh
```

Vendor / OPLUS modules from `/b/vendor` (Wi-Fi, BT, touch, audio amps, ...), e.g.:

```sh
make O=out2 ARCH=arm64 LLVM=1 LLVM_IAS=1 M=/b/vendor/oplus/kernel/audio/codecs/aw882xx \
  CONFIG_SND_SOC_AW882XX=m KBUILD_MODPOST_WARN=1 -j10 modules
```

Per-driver options (e.g. `conninfra` with `-DCONFIG_MTK_COMBO_CHIP_CONSYS_6897=1`, `oplus_touchscreen_v2.Kbuild`)
are noted in `STATUS.md`.

Own modules (`patches/opd_*.c`) build out of tree, one directory each with `obj-m := <name>.o`:

```sh
make O=out2 ARCH=arm64 LLVM=1 LLVM_IAS=1 M=/b/extmod/<dir> modules
```

Never run in-tree targets (`make O=out2 ... mm/foo.ko`) without
`KCONFIG_EXT_PREFIX=../kernel_device_modules-6.1/`: syncconfig then rewrites `out2/.config` without the vendor
options, `CONFIG_MTK_GPU_SUPPORT` disappears and kbase silently builds nothing. Recover with
`cp out2/.config.old out2/.config`, `syncconfig` with the prefix, then rerun `tools/build_device_modules.sh`
(it also restores `Module.symvers`).

zram swap: `CONFIG_ZRAM=m` / `CONFIG_ZSMALLOC=m`, but the MTK tree comments zram out of `drivers/block/Makefile`, so
`zsmalloc.c` and `drivers/block/zram/*.[ch]` are copied to `/b/extmod/zram` (`obj-m := zsmalloc.o zram.o`,
`zram-y := zcomp.o zram_drv.o`) and built like the own modules (`PATH=/usr/lib/llvm-17/bin:$PATH`). Installed to
`extra/opd2407/`; `systemd-zram-generator` (`/etc/systemd/zram-generator.conf`: ram/2, zstd) loads it at boot.

bluez (Debian 5.82 + `patches/bluez/*`, fixes a bluetoothd crash with the Flydigi APEX 5 in BLE mode):
`tools/build_bluez.sh` (docker `rootfsbuild`, `apt-get source` + `dpkg-buildpackage`) -> `scratch/bluez/*.deb`;
install `bluez`, `bluez-obexd`, `libbluetooth3` with `dpkg -i` and `apt-mark hold` them.

GPU (Mali kbase r44p1 out of tree, after the device modules; log in `kbuild:/b/logs/gpu_kbase.log`):

```sh
tools/build_gpu_modules.sh
```

Apply `patches/0018` and `0020` first (`patch -p1` in `.../mali-r44p1/drivers/gpu/arm/midgard`). It builds `mali_mgm`,
`mali_prot_alloc` and `mali_kbase_mt6897_r44` from
`/b/vendor/mediatek/kernel_modules/gpu/gpu_mali/mali_avalon/mali-r44p1/drivers` with `BUILD_RULE=OOT`,
`MTK_PLATFORM_VERSION=mt6897` and `KCFLAGS=-D__ANDROID_COMMON_KERNEL__`. The CSF firmware `mali_csffw.bin`
comes from the stock vendor partition (`/usr/lib/firmware/`).

Strip before installing (`llvm-strip --strip-debug`). Module CRC mismatches against the stock symbols can be checked
with `tools/modcheck.py` and fixed with `tools/fix_modversion.py`.

Install locations in the rootfs (`rootfs/overlay/`):

| Modules | Path | Loaded by |
|---|---|---|
| general (Wi-Fi, BT, audio, battery, ...) | `/usr/lib/modules/6.1.128/extra/opd2407/` | `modules-load.d`, udev (`depmod -a 6.1.128`) |
| display stack | `/usr/local/lib/opd-display/modules/` | `opd-display.service`, order in `load_order` |
| sensor hub | `/usr/local/lib/opd-sensors/modules/` | `opd-sensors.service` |
| GPU (SSPM, GPUEB, gpufreq, GED, kbase) | `/usr/local/lib/opd-gpu/modules/` | `opd-gpu.service`, order in `load_order` |

Keep the display and sensor modules **out of** `/lib/modules` (symbol clashes after `depmod`, see `STATUS.md`).

## 6b. Mesa (PanVK-kbase + Zink, for GL / glamor / zero-copy presentation)

```sh
git clone --depth 1 --branch 3.0.0 https://github.com/VagnerSilva/panvk-g615 scratch/gpu/panvk-g615-src
tools/build_mesa.sh          # ~20 min the first time; container "mesabuild" (arm64 debian:trixie)
```

It fetches Mesa at the commit pinned in the clone's `sources.lock`, applies the G615 series with the clone's
`apply-patches.sh --profile g615-v11-csf --with-kbase-sync`, then `patches/mesa/*.patch`, builds with prefix
`/opt/mesa-opd` and writes `scratch/gpu/mesa-opd/mesa-opd.tgz` and `rootfs/mesa-opd.tgz` (step 7 unpacks the latter
into the image). On a running tablet: `tar -C / -xzf mesa-opd.tgz && ldconfig`, then restart lightdm.

## 6c. gamescope + MangoHud (per-game resolution and performance overlay, used by `opd-game`)

```sh
tools/build_gamescope.sh     # needs the "mesabuild" container from 6b; ~10 min
```

Builds gamescope 3.17.1 (+ `patches/gamescope`), the newer wayland / libdrm / xkbcommon / pixman /
wayland-protocols its wlroots needs, and MangoHud 0.8.4 with mangoapp (+ `patches/mangohud`) into `/opt/gamescope`
and writes `scratch/gamescope/gamescope.tgz` and `rootfs/gamescope.tgz` (unpacked by step 7). On a running tablet:
`tar -C / -xzf gamescope.tgz`; runtime packages are in `rootfs/build_rootfs.sh`.

## 7. Root filesystem image

```sh
docker run -d --privileged --name rootfsbuild -v "$PWD/rootfs:/out" debian:trixie sleep infinity
docker exec rootfsbuild bash -c 'apt-get update && apt-get install -y debootstrap e2fsprogs'
docker exec rootfsbuild bash /out/build_rootfs.sh            # debootstrap + packages into /rootfs
docker exec rootfsbuild bash /out/configure_rootfs.sh 8G     # config, users, overlay -> /out/debian.img
```

- `configure_rootfs.sh` copies `rootfs/overlay/` (as `/out/overlay`) into the tree, runs `depmod` and enables the
  `opd-*` services. Put the modules (step 6) and the firmware / NVRAM files into the overlay first, and
  `rootfs/mesa-opd.tgz` (step 6b) next to the scripts; without it Xorg falls back to the shadow framebuffer and GL to
  llvmpipe (the PanVK ICD in the overlay points into `/opt/mesa-opd`).
- Default users and passwords are set in `configure_rootfs.sh` -- change them for anything but a USB-only setup.
- Back up an existing `debian.img` before repacking: packages installed later on the live image are not in the
  `/rootfs` tree (see "Warnings" in `STATUS.md`).

## 8. Deploy and boot

```sh
tools/install_services.sh install               # NBD server for rootfs/debian.img (:10809) + HTTP proxy
tools/boot_linux.sh --boot out_boot/boot_b_linux_vN.img   # tablet in Android: flash boot_b + arm slot B, boot once
tools/boot_linux.sh                             # later boots: arm slot B again, no flashing
```

`boot_linux.sh` splices the image onto `backup_slot_b/boot_b.bak.img`, backs up and patches `misc`, flashes via
fastboot and waits for SSH on `192.168.7.2`. Any reboot or crash falls back to Android.

Updating modules or files on a running system does not need a new image: copy them with `tools/opd_scp.sh` and
install them as root with `tools/opd_root.sh`.
