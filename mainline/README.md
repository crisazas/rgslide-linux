# rgslide-linux — Mainline Linux 6.18 LTS (`main`)

This directory contains the **mainline Linux 6.18 LTS** kernel and native userspace stack for Anbernic Unisoc T820 (`ums9620_2h10`) handhelds (**RG Slide**, **RG406H**, **RG476H**), now promoted as the primary architecture on `main`.

Stage 1 (stock kernel `5.4.233` + `libhybris` + PanVK, `v0.9.2`) remains preserved on the `legacy-5.4` branch (and in the root Stage 1 directories) so existing Slot B rescue images stay reproducible.

## Target Kernel

- **Primary target:** **Linux 6.18 LTS** (supported upstream through December 2027), starting from the validated `ums9620` patchset in `third_party/mu300-linux/upstream/`.
- **Why 6.18 LTS:** Stable internal kernel APIs during out-of-tree driver bring-up (UFS, DSI, Panfrost, input, audio), proven `ums9620` boot path (stock `vendor_boot` DTB + LK load-offset stub), and full support for modern DRM/Panfrost, `drm_syncobj`, `binderfs`, and Linux container namespaces (`PID_NS`/`USER_NS`).
- **Forward compatibility:** Version-specific patches live under `patches/<major.minor>/` so moving to a newer LTS (e.g., `7.x`) remains mechanical once hardware parity is reached.

## Isolation & Safety Rules

1. **Build outputs:** All mainline build artifacts must be written under `out/mainline/` (never overwriting Stage 1 artifacts in `out/`).
2. **A/B slot discipline:**
   - **Slot B** stays reserved for the last known-good Stage 1 (`v0.9.2`) release.
   - **Slot A (`boot_a`)** is used exclusively for mainline bring-up tests. Always confirm `fastboot getvar current-slot` before flashing.
3. **Stock `vendor_boot` first:** Milestone 0 reuses the stock `vendor_boot` DTB unchanged. Do not modify `vendor_boot_a` until custom DT nodes/overlays are required.
4. **Protect `userdata`:** Milestone 0 runs entirely from initramfs (no `userdata` mount). Early UFS bring-up must mount `userdata` read-only (`ro`) first to avoid corrupting the Debian 13 rootfs shared with Slot B.

## Directory Layout

```text
mainline/
├── README.md          # Bring-up overview, rules, and subsystem status
├── config/            # Kconfig fragments (ums9620 base + rgslide overrides)
├── dts/               # Custom device trees / overlays (post-Milestone 0)
├── initramfs/         # Minimal bring-up initramfs (busybox + USB gadget + pstore)
├── modules/           # Temporary out-of-tree modules during bring-up
├── patches/           # Kernel patches (common/ and <major.minor>/)
├── scripts/           # Build, boot-image packing, and Slot A flash helpers
└── systemd/           # Stage 2 module autoload, usb0 IP, and Stage 1 drop-in isolation
```

## Bring-Up Roadmap & Status

| Milestone | Subsystem / Goal | Status |
| :--- | :--- | :--- |
| **M0 — Minimal Boot** | Linux 6.18 LTS (`6.18.60-rgslide-m0`) + LK stub + stock `vendor_boot` DTB + USB ECM (`10.55.0.2`) & ACM (`/dev/ttyACM0`) + `ramoops`/pstore + 8 CPUs + 8 GiB RAM + `/dev/kvm` | **Done** |
| **M1 — Storage & Net** | UFS (`22000000.ufs`, 128 GB, 73 GPT parts) + Debian 13 Trixie `switch_root` + `systemd` + SSH (`10.55.0.2`) + `/dev/ttyACM0` + Marlin3 SDIO Wi-Fi (`wlan0` via `wcn_bsp` + `sprd_wlan_combo`) & Bluetooth (`/dev/ttyBT0` via `sprdbt_tty`) | **Done** |
| **M2 — Display & GPU** | **Mali-G57 Panfrost (`0x9091`, `/dev/dri/renderD128`, Mesa 25.0.7 OpenGL 3.1 / GLES 3.1)** + **UMS9620 DPU R6P0 KMS (`sprd-drm`, `/dev/dri/card1`, 1280×960 handoff)** + **PWM backlight (`64030000.pwm` + `pwm_bl`)** — verified live with `kmscube` spinning on screen at ~58.5–60 FPS | **Done** |
| **M3 — Console Input** | Integrated gamepad (`rgslide_joypad.ko` -> `retrogame_joypad` + `/dev/input/js0`: 21-button Stage 1 ABI + 6 SPI MCU analog axes on `spi0.0` with Hall-effect stick power rails `adc-power-ctl1/3` + `amux-en` and auto-calibrated Hall triggers), FT8201P touchscreen (`edt-ft5x06.ko` on `i2c-3` `0x38`), Hall slider & volume/power keys (`gpio-keys`), rumble (`sc27xx:vibrator`), plus `sc27xx-efuse0` + `sc27xx-adc` + IIO thermal zones | **Done** |
| **M4 — Full Parity** | **Internal speaker audio** (`sprdphone-sc2730` + AGDSP `l_agdsp_a` + VBC v4 + UMP9620 codec + AGCP DMA + SIPC/mailbox, ~42 ms low-latency `rgslide-mainline-audiod`), **CM4 Sensorhub IMU** (pure-Python `rgslide-mainline-imu.service` booting `ch_sys_a` on `/dev/chsys`, 50 Hz ICM-42607 accel & gyro via DSU/Cemuhook UDP `127.0.0.1:26760`), **VRR 60 / 120 Hz** (native DRM/KMS `rgslide-mainline-refresh` with 60 Hz cold-boot DPU prime), **PWM fan** (`pwm-sprd` `regs_shift=14` patch + active-low PWM + `GPIO_121` power enable + 8 presets + standby shutoff), battery fuel gauge (`sc27xx-fgu`) + charger (`aw32257`), `s2idle` suspend + `/dev/rtc0` wake, Stage 1/2 systemd isolation (`ConditionKernelVersion=<6.0`), persistent `usb0` `10.55.0.2/24`, and Wi-Fi auto-connect (`rgslide-mainline-wpa.service`). *(Note: VPU has no upstream V4L2 driver; libretro decodes in SW.)* | **Done** |
| **M5 — Native Gaming Stack** | **Mali-G57 GPU DVFS @ 680 MHz** (`0004-drm-panfrost-add-sprd-ums9620-mali-g57.patch`), **ES-DE at 120 FPS** on native Mesa Panfrost, **RetroArch** launching libretro cores natively on Panfrost, **on-screen control panel (`rgslide-ui`)** with live 60/120 Hz switching, 8 fan speeds, brightness, volume, and Wi-Fi, plus slider-close standby (`rgslide-mainline-sleepd`). **Remaining:** safe Bluetooth `hci0` bring-up on `/dev/ttyBT0` and standalone rootfs/BROM release packaging. | **In Progress** |
