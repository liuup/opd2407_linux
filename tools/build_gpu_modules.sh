#!/bin/bash
# Build the Mali kbase r44p1 (MT6897) modules out of tree in docker kbuild:
#   mali_kbase_mt6897_r44.ko, mali_mgm_mt6897_r44.ko (memory group manager), mali_prot_alloc_mt6897_r44.ko
# Needs the MTK GPU side (gpueb/gpufreq/ged/...) from tools/build_device_modules.sh first (symbols via
# KBUILD_EXTRA_SYMBOLS). Extra make variables are passed through, e.g. CONFIG_MALI_MTK_PROTECTED_PATCH=n.
# Log: kbuild:/b/logs/gpu_kbase.log
docker exec kbuild bash -c 'export PATH=/usr/lib/llvm-17/bin:$PATH; cd /b/kernel-6.1
G=/b/vendor/mediatek/kernel_modules/gpu/gpu_mali/mali_avalon/mali-r44p1/drivers
DM=/b/kernel_device_modules-6.1
rc=0
for d in base/arm/memory_group_manager base/arm/protected_memory_allocator gpu/arm/midgard; do
  echo "=== $d"
  make O=out2 ARCH=arm64 LLVM=1 LLVM_IAS=1 M=$G/$d \
    BUILD_RULE=OOT MTK_PLATFORM_VERSION=mt6897 KCFLAGS=-D__ANDROID_COMMON_KERNEL__ \
    CONFIG_MALI_MEMORY_GROUP_MANAGER=y CONFIG_MALI_PROTECTED_MEMORY_ALLOCATOR=y \
    DEVICE_MODULES_PATH=$DM "DEVCIE_MODULES_INCLUDE=-I$DM/include" \
    KBUILD_EXTRA_SYMBOLS="$(ls /b/kernel-6.1/kernel_device_modules-6.1/Module.symvers $G/base/arm/*/Module.symvers 2>/dev/null | tr "\n" " ")" \
    KBUILD_MODPOST_WARN=1 -j10 "$@" modules || rc=$?
done > /b/logs/gpu_kbase.log 2>&1
echo EXIT $rc; grep -E "error:|undefined!" /b/logs/gpu_kbase.log | sort -u | head -40
find $G -name "*.ko" -newer /b/gpu_build.stamp' -- "$@"
