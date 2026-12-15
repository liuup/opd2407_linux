#!/system/bin/sh
# Run as root on the stock Android (OPD2407): collects GPU driver / firmware / GPUEB state.
# usage: adb push collect_android_gpu.sh /data/local/tmp/ && adb shell su -c 'sh /data/local/tmp/collect_android_gpu.sh'
# output: /data/local/tmp/gpu_collect/ (text) and /data/local/tmp/gpu_collect/blobs/ (firmware + .ko, not for redistribution)
O=/data/local/tmp/gpu_collect
rm -rf $O; mkdir -p $O/blobs/modules $O/blobs/firmware
MD=$(ls -d /vendor_dlkm/lib/modules 2>/dev/null || echo /vendor/lib/modules)
GPU_MODS="mali_kbase_mt6897_r44 mali_mgm_mt6897_r44 mali_prot_alloc_mt6897_r44 mali_dmabuf_test_mt6897_r44 gpueb mtk_gpufreq_mt6897 mtk_gpufreq_wrapper ged mtk_gpu_hal mtk_gpu_qos mtk_gpu_power_throttling"

for m in $GPU_MODS; do
  f=$MD/$m.ko
  echo "== $m ($f)"
  modinfo $f 2>/dev/null | grep -vE "^(sig|signer|sig_key|sig_hashalgo|signature)"
  echo "-- parameters:"
  for p in /sys/module/$m/parameters/*; do [ -r "$p" ] && echo "$(basename $p) = $(cat $p 2>/dev/null)"; done
  cp $f $O/blobs/modules/ 2>/dev/null
done > $O/modinfo_gpu.txt 2>&1

# load order of the GPU chain within modules.load
grep -nE "mali|gpueb|gpufreq|ged|gpu_|mcupm|sspm|lpm|tinysys|mtk_mbox|fhctl|tmem|sec_heap" $MD/modules.load > $O/modules_load_gpu.txt 2>&1

# firmware
ls -lR /vendor/firmware > $O/vendor_firmware_ls.txt 2>&1
ls -l /vendor/firmware | grep -iE "mali|csf|gpu|eb" > $O/firmware_gpu.txt 2>&1
for f in $(ls /vendor/firmware | grep -iE "mali|csffw|gpueb"); do cp /vendor/firmware/$f $O/blobs/firmware/; done

# devices
grep -E "mali|gpu|ged|gpueb" /proc/devices > $O/proc_devices.txt
ls -l /dev/mali* /dev/ged* /dev/dri 2>&1 > $O/dev_nodes.txt

# kbase sysfs
D=$(ls -d /sys/class/misc/mali0/device 2>/dev/null)
{
  echo "device: $(readlink -f $D)"
  for f in $D/*; do
    [ -f "$f" ] && [ -r "$f" ] || continue
    echo "--- $(basename $f)"; head -c 4000 "$f" 2>/dev/null; echo
  done
} > $O/mali0_sysfs.txt 2>&1
ls -l $D/ $D/devfreq/* 2>/dev/null > $O/mali0_sysfs_ls.txt
cat /sys/kernel/debug/mali0/version /sys/kernel/debug/mali0/gpu_memory 2>/dev/null > $O/mali0_debugfs.txt
ls /sys/kernel/debug/mali0 >> $O/mali0_debugfs.txt 2>&1

# gpufreq / GPUEB / GED
{
  for d in /proc/gpufreqv2 /proc/gpueb /proc/ged /sys/kernel/ged/hal /sys/kernel/debug/gpueb /sys/kernel/debug/gpufreqv2; do
    [ -d $d ] || continue
    echo "##### $d"
    for f in $d/*; do
      [ -f "$f" ] && [ -r "$f" ] || continue
      echo "--- $f"; head -c 6000 "$f" 2>/dev/null; echo
    done
  done
} > $O/gpufreq_gpueb_ged.txt 2>&1
ls -lR /proc/gpufreqv2 /proc/gpueb /sys/kernel/ged 2>&1 | head -300 > $O/gpufreq_gpueb_ged_ls.txt

# device tree as the running kernel sees it
for n in mali gpueb gpufreq gpufreq-wrapper ged; do
  p=$(find /proc/device-tree -maxdepth 3 -name "$n*" 2>/dev/null | head -3)
  for q in $p; do echo "== $q"; ls $q; done
done > $O/dt_gpu_nodes.txt 2>&1

# kernel log (GPU parts), boot props
dmesg 2>/dev/null | grep -iE "mali|kbase|gpueb|gpufreq|ged|csf|mfg|gpu" | head -600 > $O/dmesg_gpu.txt
getprop | grep -iE "gpu|mali|egl|vulkan|opengl|hwui|renderer" > $O/getprop_gpu.txt
dumpsys SurfaceFlinger 2>/dev/null | grep -iE "GLES|EGL|vulkan|driver" | head -20 > $O/surfaceflinger_gl.txt
ls -l /vendor/lib64/egl /vendor/lib64/hw 2>/dev/null | grep -iE "mali|vulkan|gles|egl" > $O/userspace_libs.txt
cat /proc/version > $O/kernel_version.txt
echo done
