#!/bin/bash
# Incremental build of kernel_device_modules-6.1 (MTK vendor modules) in docker kbuild.
# Output .ko files land in kbuild:/b/kernel-6.1/kernel_device_modules-6.1/...; log: kbuild:/b/logs/devmods.log
docker exec kbuild bash -c 'export PATH=/usr/lib/llvm-17/bin:$PATH; cd /b/kernel-6.1
make O=out2 ARCH=arm64 LLVM=1 LLVM_IAS=1 KCONFIG_EXT_PREFIX=../kernel_device_modules-6.1/ M=../kernel_device_modules-6.1 \
  DEVICE_MODULES_REL_DIR=../kernel_device_modules-6.1 "DEVICE_MODULES_PATH=\$(srctree)/../kernel_device_modules-6.1" \
  "DEVCIE_MODULES_INCLUDE=-I\$(srctree)/../kernel_device_modules-6.1/include" KBUILD_MODPOST_WARN=1 -j10 -k modules > /b/logs/devmods.log 2>&1
echo EXIT $?; grep "error:" /b/logs/devmods.log | head -5'
