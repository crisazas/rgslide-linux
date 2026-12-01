# rgslide-linux — Mainline Linux 6.18 LTS (`main`)

This directory contains the **mainline Linux 6.18 LTS** kernel, patches, out-of-tree drivers, initramfs, build scripts, and shared Stage 2 userspace services for Anbernic Unisoc T820 (`ums9620_2h10`) handhelds (targeting both **Debian 13** and **Arch Linux ARM**).

The previous stock-kernel `5.4.233` (`v0.9.2`, `libhybris` + PanVK) stack is archived on the [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4) branch.

## Target Kernel

- **Primary target:** **Linux 6.18 LTS** (`6.18.60`, supported upstream through December 2027), built on top of the validated `ums9620` patchset from pinned [`mu300-linux`](../SOURCES.md).
- **Why 6.18 LTS:** Stable internal kernel APIs during out-of-tree driver bring-up (UFS, DSI, Panfrost, input, audio), proven `ums9620` boot path (stock `vendor_boot` DTB + LK load-offset stub), and full support for modern DRM/Panfrost, `drm_syncobj` timeline sync, `EROFS`, `dmabuf` heaps, and Linux container namespaces.
- **Forward compatibility:** Version-specific patches live under `patches/<major.minor>/` so moving to a newer LTS remains mechanical.

## Safety Rules

1. **Build outputs:** All mainline build artifacts go under `out/mainline/`.
2. **A/B slot discipline:**
   - **Slot B (`boot_b`)** stays reserved for the last known-good rescue image.
   - **Slot A (`boot_a`)** is used for mainline iteration. Always verify `fastboot getvar current-slot` before flashing.
3. **Stock `vendor_boot`:** Reuses the stock `vendor_boot` DTB unchanged.

## Directory Layout

```text
mainline/
├── README.md                  # Bring-up overview, rules, and subsystem status
├── config/                    # Kconfig fragments (rgslide-m0.config)
├── dts/                       # Custom device trees / overlays
├── initramfs/                 # Minimal bring-up / switch_root initramfs (busybox + USB gadget + pstore)
├── modules/rgslide_joypad/    # Out-of-tree gamepad + Hall-effect stick + FF_RUMBLE driver
├── overlay/                   # Console UI menus, translations, rgslide-ctl, Droidloom & autoconfig
├── patches/                   # Kernel patches (common/, 6.18/, audio/, modem/)
├── scripts/                   # fetch-sources, build-kernel, build-modules, pack-boot, rootfs & release
└── systemd/                   # Native Stage 2 services (audio, fan, refresh, IMU, sleep, ES-DE, Wi-Fi)
```

## Quick Build

```bash
./mainline/scripts/fetch-sources.sh
./mainline/scripts/build-kernel.sh
./mainline/scripts/build-modules.sh
./mainline/scripts/pack-boot.sh

# Debian 13 (default):
./mainline/scripts/build-rootfs.sh
./mainline/scripts/build-release.sh v1.0.0-rc1

# Arch Linux ARM + PipeWire + persistent labwc Wayland + Droidloom (Android 17 + GApps):
WITH_DROIDLOOM=1 WITH_DROIDLOOM_GAPPS=1 ./mainline/scripts/build-rootfs.sh arch
DISTRO=arch WITH_DROIDLOOM=1 WITH_DROIDLOOM_GAPPS=1 ./mainline/scripts/build-release.sh v1.0.0-rc1
```

## Bring-Up Roadmap & Status

| Milestone | Subsystem / Goal | Status |
| :--- | :--- | :--- |
| **M0 — Minimal Boot** | Linux 6.18 LTS (`6.18.60-rgslide-m0`) + LK stub + stock `vendor_boot` DTB + USB ECM (`10.55.0.2`) & ACM (`/dev/ttyACM0`) + `ramoops`/pstore + 8 CPUs + 8 GiB RAM + `/dev/kvm` | **Done** |
| **M1 — Storage & Net** | UFS (`22000000.ufs`, 128 GB, 73 GPT parts) + Debian 13 / Arch ARM `switch_root` + `systemd` + SSH (`10.55.0.2`) + `/dev/ttyACM0` + Marlin3 SDIO Wi-Fi (`wlan0`) & Bluetooth TTY (`/dev/ttyBT0`) | **Done** |
| **M2 — Display & GPU** | **Mali-G57 Panfrost (`0x9091`, `/dev/dri/renderD128`, OpenGL 3.1 / GLES 3.1)** + **UMS9620 DPU R6P0 KMS (`sprd-drm`, `/dev/dri/card1`, 1280×960 with DPU VAU IOMMU Direct Scanout)** + **PWM backlight (`64030000.pwm` + `pwm_bl`)** | **Done** |
| **M3 — Console Input** | Integrated gamepad (`rgslide_joypad.ko` → `retrogame_joypad` + `/dev/input/js0` + native `FF_RUMBLE`), FT8201P touchscreen (`edt-ft5x06.ko` on `i2c-3` `0x38`), Hall slider & volume/power keys (`gpio-keys`), plus `sc27xx-efuse0` + `sc27xx-adc` + IIO thermal zones | **Done** |
| **M4 — Full Parity** | **Internal speaker audio** (`sprdphone-sc2730` + AGDSP + VBC v4 + UMP9620 codec, ALSA / **PipeWire + WirePlumber**), **CM4 Sensorhub IMU** (50 Hz ICM-42607 over DSU/Cemuhook UDP), **VRR 60 / 90 / 120 Hz** (`rgslide-mainline-refresh` + `wlr-randr`), **PWM fan** (8 presets + standby shutoff), **USB-C Dual-Role OTG (`device` ↔ `host`)**, battery fuel gauge (`sc27xx-fgu`) + charger (`aw32257`), `s2idle` suspend + `/dev/rtc0` wake, and Wi-Fi / Bluetooth 5.0 | **Done** |
| **M5 — Native Wayland Gaming Stack** | **Mali-G57 GPU DVFS @ 680 MHz**, persistent **`labwc` Wayland shell** with **Direct Scanout**, **ES-DE at 120 FPS**, **RetroArch** (147 cores) & **PortMaster**, pure-C translucent **Quick Access Panel (`rgslide-panel`)**, **OSD + Performance HUD (`rgslide-osd`)**, 8 live themes, live 60/90/120 Hz switching, and clean `grim` screenshots | **Done** |
| **M6 — Droidloom (Android 17)** | Native Wayland **Android 17** container on Arch ARM (`WITH_DROIDLOOM=1`, optional `WITH_DROIDLOOM_GAPPS=1` Play Store), **multi-app switching** without leaving Android (`rgslide-wl-focus` + `Launcher3`), live **Mesa Panfrost / ANGLE** games GL driver toggle (Mesa default), and T820 big.LITTLE `dex2oat` CPU tuning | **Done** |
| **Pending / Next** | **Vulkan (Mesa PanVK Valhall)**, **USB-C DisplayPort Alt-Mode (`sprd,dptx`)**, and **VPU stateless video decoding**. | **Pending** |
