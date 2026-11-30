# Mainline Kernel Patches (`mainline/patches/common/`)

These patches are applied on top of the upstream kernel (layered after `third_party/mu300-linux/upstream/patches/`). Each patch addresses a specific hardware peripheral or driver adaptation required for the Anbernic RG Slide (Unisoc T820 / `ums9620_2h10`).

## Patch Inventory

| File | Subsystem | Description & Upstream Status |
| :--- | :--- | :--- |
| `0001-usb-phy-generic-add-sprd-usb-dummy-phy.patch` | `drivers/usb/phy` | Adds Spreadtrum dummy USB PHY compatible string to avoid driver stalls during DWC3 controller registration. |
| `0002-ufs-sprd-match-vendor-ums9620-dt.patch` | `drivers/ufs/host` | Adds vendor-compatible string match for `sprd,ums9620-ufs` to enable Samsung UFS 4K sector storage from the stock `vendor_boot` DTB. |
| `0003-mmc-sdhci-sprd-allow-sdio-wifi.patch` | `drivers/mmc/host` | Relaxes SDHCI host capabilities to allow SDIO card detection for the Marlin3 wireless combo chip on SDIO bus 0. |
| `0004-drm-panfrost-add-sprd-ums9620-mali-g57.patch` | `drivers/gpu/drm/panfrost` | Adds Mali-G57 (Valhall v9, GPU ID `0x9091`) integration and DVFS clock scaling up to 680 MHz (`panfrost.sprd_dvfs_index=5`). |
| `0005-pwm-backlight-add-sprd-qogirn6pro.patch` | `drivers/video/backlight` | Enables PWM backlight control for the Spreadtrum QogirN6Pro PWM block (`64030000.pwm`). |
| `0006-drm-sprd-add-ums9620-dpu-r6p0-handoff.patch` | `drivers/gpu/drm/sprd` | DRM/KMS driver handoff for the UMS9620 DPU R6P0 display pipeline preserving the bootloader framebuffer (`logobuffer@b0000000`). |
| `0007-nvmem-core-deduplicate-sysfs-cell-names.patch` | `drivers/nvmem` | Deduplicates cell names in sysfs to prevent kernel warnings on PMICs with multi-bank eFuse layouts. |
| `0008-pwm-sprd-qogirn6pro-regs-shift.patch` | `drivers/pwm` | **LKML upstream candidate.** Introduces `match_data` for QogirN6Pro/UMS9620 to account for the 14-bit register stride between PWM channels, fixing fan frequency control. |
| `0009-input-touchscreen-edt-ft5x06-add-focaltech-fts.patch` | `drivers/input/touchscreen` | Parses `focaltech,display-coords` (`0 0 1279 959`) in `edt-ft5x06` to set correct ABS_X and ABS_Y ranges instead of defaulting to uncalibrated 0..65535. |
| `0010-power-supply-enable-rgslide-fgu-and-aw32257.patch` | `drivers/power/supply` | Enables fuel gauge reporting (`sc27xx-fgu`) and battery charging control (`aw32257` via `bq2415x_charger`). |
| `0011-drm-panfrost-enable-syncobj-timeline.patch` | `drivers/gpu/drm/panfrost` | Advertises `DRIVER_SYNCOBJ_TIMELINE` in `panfrost_drm_driver.driver_features` so timeline syncobj ioctls (`DRM_IOCTL_SYNCOBJ_TIMELINE_SIGNAL`/`WAIT`) work for Droidloom's Android SurfaceFlinger fence handoff. |
| `0012-drm-sprd-qogirn6pro-dsi-panel-pm.patch` | `drivers/gpu/drm/sprd` | Adds `s2idle` system suspend/resume for the UMS9620 DPU R6P0 and FT8201P MIPI DSI handoff pipeline (DPU stop, DCS `0x28`/`0x10` Sleep-In and `0x11`/`0x29` Sleep-Out, HS clock lane LP-11, and DPU/DSI clock gating), cutting sleep drain from ~279 mA to ~102 mA while preserving 120 Hz VRR and touch wake. |
| `0013-drm-panfrost-ums9620-858mhz-runtime-dvfs.patch` | `drivers/gpu/drm/panfrost` | Sets default Mali-G57 GPU DVFS index to 6 (full 858 MHz @ 0.80 V) and makes `/sys/module/panfrost/parameters/sprd_dvfs_index` runtime-writable (`0644`) for live profile switching (384/512/686/858 MHz). |
| `0014-drm-panfrost-ums9620-suspend-power-off.patch` | `drivers/gpu/drm/panfrost` | Powers off the UMS9620 Mali-G57 GPU domain (`clk_core_gpu_eb`, bulk clocks, `top_force_shutdown`, 1716 MHz `GPLL`, and PMIC `DCDC_GPU`) on system suspend and restores full 858 MHz DVFS on resume. |
