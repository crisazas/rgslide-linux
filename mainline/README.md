# rgslide-linux — Mainline Linux 6.18 LTS (`main`)

This directory contains the **mainline Linux 6.18 LTS** kernel, patches, out-of-tree drivers, initramfs, build scripts, and native Debian 13 userspace services for Anbernic Unisoc T820 (`ums9620_2h10`) handhelds.

The previous stock-kernel `5.4.233` (`v0.9.2`, `libhybris` + PanVK) stack is archived on the [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4) branch.

## Target Kernel

- **Primary target:** **Linux 6.18 LTS** (`6.18.60`, supported upstream through December 2027), built on top of the validated `ums9620` patchset from pinned [`mu300-linux`](../SOURCES.md).
- **Why 6.18 LTS:** Stable internal kernel APIs during out-of-tree driver bring-up (UFS, DSI, Panfrost, input, audio), proven `ums9620` boot path (stock `vendor_boot` DTB + LK load-offset stub), and full support for modern DRM/Panfrost, `drm_syncobj`, and Linux container namespaces.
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
├── modules/rgslide_joypad/    # Out-of-tree gamepad + Hall-effect stick driver
├── overlay/                   # Console UI menus, translations, rgslide-ctl, and RetroArch autoconfig
├── patches/                   # Kernel patches (common/, 6.18/, audio/, modem/)
├── scripts/                   # fetch-sources, build-kernel, build-modules, pack-boot, and Slot A flash helpers
└── systemd/                   # Native Stage 2 services (audio, audiod, fan, refresh, IMU, sleep, ES-DE, Wi-Fi)
```

## Quick Build

```bash
./mainline/scripts/fetch-sources.sh
./mainline/scripts/build-kernel.sh
./mainline/scripts/build-modules.sh
./mainline/scripts/pack-boot.sh
./mainline/scripts/build-rootfs.sh
./mainline/scripts/build-release.sh v1.0.0-rc1
```

## Bring-Up Roadmap & Status

| Milestone | Subsystem / Goal | Status |
| :--- | :--- | :--- |
| **M0 — Minimal Boot** | Linux 6.18 LTS (`6.18.60-rgslide-m0`) + LK stub + stock `vendor_boot` DTB + USB ECM (`10.55.0.2`) & ACM (`/dev/ttyACM0`) + `ramoops`/pstore + 8 CPUs + 8 GiB RAM + `/dev/kvm` | **Done** |
| **M1 — Storage & Net** | UFS (`22000000.ufs`, 128 GB, 73 GPT parts) + Debian 13 Trixie `switch_root` + `systemd` + SSH (`10.55.0.2`) + `/dev/ttyACM0` + Marlin3 SDIO Wi-Fi (`wlan0` via `wcn_bsp` + `sprd_wlan_combo`) & Bluetooth TTY (`/dev/ttyBT0` via `sprdbt_tty`) | **Done** |
| **M2 — Display & GPU** | **Mali-G57 Panfrost (`0x9091`, `/dev/dri/renderD128`, Debian 13 Mesa 25.0.7 OpenGL 3.1 / GLES 3.1)** + **UMS9620 DPU R6P0 KMS (`sprd-drm`, `/dev/dri/card1`, 1280×960 handoff)** + **PWM backlight (`64030000.pwm` + `pwm_bl`)** | **Done** |
| **M3 — Console Input** | Integrated gamepad (`rgslide_joypad.ko` → `retrogame_joypad` + `/dev/input/js0`: 21-button ABI + 6 SPI MCU analog axes on `spi0.0` with Hall-effect stick power rails `adc-power-ctl1/3` + `amux-en` and auto-calibrated Hall triggers), FT8201P touchscreen (`edt-ft5x06.ko` on `i2c-3` `0x38`), Hall slider & volume/power keys (`gpio-keys`), rumble (`sc27xx:vibrator`), plus `sc27xx-efuse0` + `sc27xx-adc` + IIO thermal zones | **Done** |
| **M4 — Full Parity** | **Internal speaker audio** (`sprdphone-sc2730` + AGDSP `l_agdsp_a` + VBC v4 + UMP9620 codec + AGCP DMA + SIPC/mailbox, ~42 ms low-latency `rgslide-mainline-audiod`), **CM4 Sensorhub IMU** (pure-Python `rgslide-mainline-imu.service` booting `ch_sys_a` on `/dev/chsys`, 50 Hz ICM-42607 accel & gyro via DSU/Cemuhook UDP `127.0.0.1:26760`), **VRR 60 / 120 Hz** (native DRM/KMS `rgslide-mainline-refresh` with 60 Hz cold-boot DPU prime), **PWM fan** (`pwm-sprd` `regs_shift=14` patch + active-low PWM + `GPIO_121` power enable + 8 presets + standby shutoff), battery fuel gauge (`sc27xx-fgu`) + charger (`aw32257`), `s2idle` suspend + `/dev/rtc0` wake, persistent `usb0` `10.55.0.2/24`, and Wi-Fi auto-connect (`rgslide-mainline-wpa.service`). *(Note: VPU hardware decode existed on `legacy-5.4` but is not ported to mainline; no upstream V4L2 driver, so libretro decodes in SW. Tracked as pending in the root README.)* | **Done** |
| **M5 — Native Gaming Stack** | **Mali-G57 GPU DVFS @ 680 MHz** (`0004-drm-panfrost-add-sprd-ums9620-mali-g57.patch`), **ES-DE at 120 FPS** on native Mesa Panfrost, **RetroArch** launching libretro cores natively on Panfrost, **Bluetooth 5.0 (`hci0` + `hidp`)** over SDIO (`0001-sprdbt-tty-sdio-transport.patch` + `rgslide-mainline-bt.service`), **on-screen control panel (`rgslide-ui`)** with live 60/120 Hz switching, 8 fan speeds, brightness, volume, Wi-Fi, and Bluetooth, plus slider-close standby (`rgslide-mainline-sleepd`). **Next:** standalone Linux 6.18 BROM release image packaging. | **Done** |
| **Pending / Next** | **Vulkan (Mesa PanVK Valhall)**, **USB-C DisplayPort Alt-Mode (`sprd,dptx`)**, **PipeWire audio stack**, and **VPU stateless video decoding**. | **Pending** |
