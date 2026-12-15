# Android GPU survey (12-15, stock OPD2407_15.0.0.1351(CN01))

Collected with `collect_android_gpu.sh` (run as root on Android); raw output in `gpu_collect/`.
`gpu_collect/blobs/` (stock `.ko` modules + `mali_csffw.bin`) stays local (gitignored, not redistributable).

Key facts:
- GPU: Mali-G615 MC6, "GPU identified as 0x3 arch 11.8.10 r1p3"; kernel DDK `r44p1-01eac0`
  (vendor source: `vendor/mediatek/kernel_modules/gpu/mt6897/mali_avalon/mali-r44p1`).
  Android GLES: `OpenGL ES 3.2 v1.r44p1-01eac0...` (`/vendor/lib64/egl/mt6897/libGLES_mali.so`, `vulkan.mali.so`).
- CSF firmware: `/vendor/firmware/mali_csffw.bin` (290816 bytes).
- `/dev/mali0` (misc 10:104, mode 666). No `/sys/kernel/debug/mali0`.
- GPUEB firmware has its own partition (`gpueb` in `ro.product.ab_ota_partitions`), i.e. it is loaded by the
  bootloader like SCP/SSPM/MCUPM; `gpueb.ko` only sets up the mailbox IPI + reserved memory
  (`base_phys = 0x7fe70000, size = 0x180000`).
- Module chain (modules.load order): `mtk_gpu_power_throttling` -> `gpueb` -> `mtk_gpu_hal` -> `mtk_gpufreq_wrapper`
  -> `mtk_gpufreq_mt6897` -> `ged` -> `mali_prot_alloc_mt6897_r44` -> `mali_mgm_mt6897_r44` -> `mali_kbase_mt6897_r44`
  -> `mali_dmabuf_test_mt6897_r44`; later `mtk_gpu_qos`. Depends (modinfo):
  - `gpueb`: mtk_tinysys_ipi, mtk-mbox
  - `mtk_gpufreq_wrapper`: gpueb, mtk_tinysys_ipi, mtk_gpu_hal, mtk_pbm, device-apc-common
  - `ged`: mtk_gpufreq_wrapper, mtk_gpu_hal, system_heap, mediatek-drm, gpueb, mtk_tinysys_ipi, sspm_v3, mtk_gpu_qos
  - `mali_kbase_mt6897_r44`: aee_aed, mtk_gpufreq_wrapper, ged, mtk_gpu_hal, tinysys-scmi, oplus_bsp_mm_osvelte,
    mrdump, emi, mtk_sec_heap, tmem_ffa, irq-dbg
- gpufreq v2 OPP table: 1400 MHz @ 0.825 V down (`/proc/gpufreqv2/gpu_signed_opp_table`).
- Also in modules.load (for the LPM / deep-idle work): `mcupm`, `sspm_v3`, `mtk-lpm`, `mtk-lpm-plat-v1`,
  `mtk-lpm-dbg-common-v2`, `mtk-lpm-dbg-mt6897`; full list in `lsmod.txt`.
