# rgslide-linux: Mainline Linux 6.18 LTS for Anbernic Unisoc T820 Handhelds

> **Branch Policy:** `main` runs **Linux 6.18 LTS (`6.18.60`) + native Mesa Panfrost + DRM/KMS & Wayland Direct Scanout** with two supported `aarch64` userlands sharing the exact same mainline kernel and hardware layer: **Debian 13 (Trixie)** and **Arch Linux ARM** (persistent `labwc` Wayland shell, **PipeWire + WirePlumber** audio, translucent Quick Access Panel + Performance HUD, and optional **Droidloom** Android 17 + GApps — zero `libhybris`).
> The archived Stage 1 (`v0.9.2`, stock `5.4.233` kernel + `libhybris` + PanVK) tree and prebuilt BROM release instructions are preserved on the [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4) branch.

Native Linux distribution for **Anbernic Unisoc T820 (`ums9620_2h10`)** handheld gaming consoles, replacing stock Android with a **mainline Linux 6.18 LTS kernel**, open-source **Mesa Panfrost** GPU acceleration (Mali-G57 at 680 MHz), native **60 / 90 / 120 Hz** display switching with hardware Direct Scanout, EmulationStation Desktop Edition (ES-DE), RetroArch (147 official Libretro cores), PortMaster (Wayland/KMS & XWayland Panfrost), low-latency ALSA / **PipeWire + WirePlumber** audio (internal speaker + Bluetooth A2DP), a native Wayland **Quick Access Panel, OSD, and Performance HUD**, optional **Droidloom (Android 17)** multi-app Wayland windows with **Mesa Panfrost GL** and optional Google Play Store, active-cooling PWM fan control, Wi-Fi, Bluetooth 5.0 (including external BT/USB gamepads), USB-C OTG Host mode, touchscreen, IMU, native `FF_RUMBLE` vibration, and physical Hall-effect controls.

---

## Screenshots (Captured on RG Slide Hardware)

| ES-DE at 120 FPS (Mali-G57 Panfrost) | Quick Access Panel, OSD & Performance HUD |
| :---: | :---: |
| ![ES-DE 120 FPS carousel on RG Slide](docs/images/esde-carousel-120fps.png) | ![Translucent Quick Access Panel with Performance HUD and Volume OSD](docs/images/quick-access-panel-hud.png) |
| **Quick Access Panel over Android 17 (Droidloom)** | **Android 17 on Mainline Linux 6.18.60** |
| ![Quick Access Panel floating over Android 17 Settings](docs/images/android17-panel-overlay.png) | ![Android 17 About screen showing 6.18.60-rgslide-m0 kernel](docs/images/android17-version-618.png) |

---

## Supported Devices

| Device | Display | Refresh Rate | Mainline 6.18 Status | Profile |
| :--- | :--- | :--- | :--- | :--- |
| **Anbernic RG Slide** | 4.7" 1280×960 | 60 / 90 / 120 Hz | **Primary bring-up target — verified on hardware** | `devices/rgslide` |
| **Anbernic RG406H** | 4.0" 960×720 | 60 Hz | Profile carried from `legacy-5.4` — **untested on 6.18** | `devices/rg406h` |
| **Anbernic RG476H** | 4.7" 1280×960 | 60 / 90 / 120 Hz | Profile carried from `legacy-5.4` — **untested on 6.18** | `devices/rg476h` |

---

## Architecture Overview

```text
+-------------------------------------------------------------------------+
|  ES-DE (120 FPS) | RetroArch (147 cores) | PortMaster | Android 17 Apps |
|  Quick Access Panel (rgslide-panel) | OSD & Perf HUD (rgslide-osd)      |
+-------------------------------------------------------------------------+
|  Persistent labwc Wayland Shell (Direct Scanout, 60/90/120 Hz, grim)    |
|  Debian 13 arm64 (Mesa 25 / ALSA)  OR  Arch Linux ARM (Mesa 26 /        |
|  PipeWire + WirePlumber / Droidloom Android 17 + optional GApps)        |
+-------------------------------------------------------------------------+
|                    Mainline Linux 6.18 LTS (6.18.60)                    |
|  sprd-drm (DPU R6P0 + VAU IOMMU) | panfrost (Mali-G57 680 MHz) | ufs    |
|  rgslide_joypad (+FF_RUMBLE) | edt-ft5x06 | dwc3 OTG | sprd_audio       |
+-------------------------------------------------------------------------+
|              Anbernic RG Slide Hardware (Unisoc T820 / ums9620)         |
+-------------------------------------------------------------------------+
```

No `libhybris`, no `libGLES_mali.so`, no `libtlspad.so`, and no stock vendor `linker64` blobs are used anywhere in this stack.

---

## Hardware & Software Status (Verified on RG Slide)

### Working on Linux 6.18.60

* **Kernel & Storage:**
  - Official upstream **Linux 6.18.60** tarball from `cdn.kernel.org` (GPG-verified during build via `sha256sums.asc`), built with the `ums9620` base port from pinned [`mu300-linux`](SOURCES.md) plus `mainline/patches/`.
  - Boots via stock `vendor_boot` DTB + LK load-offset stub (`Image.lk`), 8 CPUs, 8 GiB RAM, `/dev/kvm`, `ramoops`/`pstore`, and full 128 GB UFS storage (`ufs-sprd`).
* **Display, Wayland Direct Scanout & 3D GPU (Mali-G57 + DPU R6P0):**
  - Open-source **Mesa Panfrost** (Mesa 25 on Debian 13, Mesa 26 on Arch Linux ARM) exposing OpenGL 3.1 / GLES 3.1 on `/dev/dri/renderD128` (Mali-G57 Valhall v9, GPU ID `0x9091`).
  - Mali-G57 DVFS scaled from boot default 26 MHz to **680 MHz** via [`0004-drm-panfrost-add-sprd-ums9620-mali-g57.patch`](mainline/patches/common/0004-drm-panfrost-add-sprd-ums9620-mali-g57.patch) (`panfrost.sprd_dvfs_index=5`).
  - Native DRM/KMS (`sprd-drm`, `/dev/dri/card1`) + persistent `labwc` Wayland compositor with hardware **Direct Scanout** (DPU VAU IOMMU) and live **60 / 90 / 120 Hz / auto** switching (`rgslide-mainline-refresh` + `wlr-randr`), plus PWM backlight (`64030000.pwm` + `pwm_bl`).
  - **ES-DE** (120 FPS auto-restarting session with automatic rescan after Play Store or PortMaster installs), **RetroArch** (147 official `linux/aarch64` Libretro cores bundled; `melonDS DS` runs at 60 FPS with `melonds_mic_input = "silence"`), and **PortMaster** (native Wayland/KMS + Weston/XWayland Panfrost + FUSE/SquashFS support).
* **Wayland Quick Access Panel, OSD & Performance HUD (`tools/rgslide-ui/`):**
  - Pure-C `zwlr_layer_shell_v1` translucent side drawer ([`rgslide-panel`](tools/rgslide-ui/rgslide-panel.c)), OSD & HUD daemon ([`rgslide-osd`](tools/rgslide-ui/rgslide-osd.c)), and foreign-toplevel window switcher ([`rgslide-wl-focus`](tools/rgslide-ui/rgslide-wl-focus.c)), reproducibly cross-compiled by [`tools/rgslide-ui/build.sh`](tools/rgslide-ui/build.sh).
  - Features pinned Brightness & Volume sliders (synced live with hardware buttons), `L/R` category tabs (`Game`, `Network`, `System`, `Power`), **8 live-switchable color themes** (default `Mono`), left-docked non-overlapping OSD pills, optional top-left **Performance HUD** (`off` / `compact` / `full`: CPU %, GHz, SoC temp, real RAM, battery % & wattage), live 60/90/120/auto Hz switching, and clean `grim` screenshots saved to `~/Screenshots/`.
* **Controls, Touch, Native Rumble, External Gamepads & IMU:**
  - Out-of-tree [`rgslide_joypad.ko`](mainline/modules/rgslide_joypad/rgslide_joypad.c) powers the Hall-effect stick rails (`adc-power-ctl1`, `adc-power-ctl3`, `amux-en`), exposes the full 21-button + 6-axis gamepad (`retrogame_joypad`, auto-calibrated Hall triggers), and bridges Linux input **`FF_RUMBLE`** directly to the UMP9620/SC2730 PMIC vibrator via `input_ff_create_memless()`.
  - External **Bluetooth & USB gamepads** out of the box (`uhid`, `uinput`, `hid-playstation`, `hid-sony`, `hid-nintendo`, `xpad`, `led-class-multicolor`) with 441 official RetroArch `udev` autoconfig profiles and a 757-controller SDL `gamecontrollerdb.txt` synced across ES-DE, SDL2, and PortMaster.
  - Global hotkeys across ES-DE, RetroArch, PortMaster, and Android (`rgslide-mainline-hotkeyd`): `Select + Home` opens the translucent Quick Access Panel (auto-saving state in RetroArch), `Start + Back` exits cleanly to ES-DE (auto-saving state, plus 1.5 s global hold recovery).
  - FT8201P touchscreen (`edt-ft5x06` with `1280×960` DT display-coords calibration and `ID_INPUT_MOUSE=1` for RetroArch DS touch), Hall slider & volume/power keys (`gpio-keys`).
  - Pure-Python CM4 sensorhub loader (`rgslide-mainline-imu`) streaming 50 Hz ICM-42607 accelerometer + gyroscope data over DSU/Cemuhook UDP (`127.0.0.1:26760`).
* **Audio, Cooling, Power, USB-C OTG & Standby:**
  - Internal stereo speaker audio via AGDSP + VBC v4 + UMP9620 codec (`sprd_audio`, `rgslide-mainline-audio`), with low-latency `rgslide-mainline-audiod` on Debian and native **PipeWire + WirePlumber** (8 KiB DMA sink on `hw:0,1` + Bluetooth A2DP sink routing) on Arch Linux ARM.
  - Active-cooling PWM fan ([`0008-pwm-sprd-qogirn6pro-regs-shift.patch`](mainline/patches/common/0008-pwm-sprd-qogirn6pro-regs-shift.patch)) with stall-free 0.5 s kick-start pulse, 8 presets (`auto`, `off`, `silent`, `low`, `medium`, `high`, `turbo`, `max`) in the Quick Access Panel, and instant shutoff on slider close (`rgslide-mainline-sleepd`).
  - **USB-C Dual-Role OTG (`device` ↔ `host`):** Switch between USB gadget SSH (`10.55.0.2`) and xHCI **USB-C Host OTG** (wired gamepads, USB hubs, keyboards, USB storage) from the Quick Access Panel (`rgslide-mainline-usb`), with safe AW32257 5V OTG boost control and automatic reset to `device` on boot.
  - Battery fuel gauge (`sc27xx-fgu`), charger (`aw32257`), offline/NTP clock persistence (`rgslide-clock` + `systemd-timesyncd`), and `s2idle` suspend + `/dev/rtc0` wake.
* **Networking & Bluetooth:**
  - Marlin3 SDIO Wi-Fi 2.4 / 5 GHz (`wcn_bsp` + `sprd_wlan_combo`, managed by `rgslide-mainline-wpa.service`).
  - **Bluetooth 5.0 (`hci0` + `hidp` + `uhid` + `bluetoothd`):** Patched SDIO `sprdbt_tty` + `rgslide-bt-init` + `btattach -P h4` (`rgslide-mainline-bt.service`).
  - USB Gadget ECM (`10.55.0.2/24` + SSH) and ACM serial console (`/dev/ttyACM0`).
* **Arch Linux ARM (`aarch64`) & Droidloom (Android 17 Wayland + Optional GApps):**
  - Modular multi-distro rootfs support ([`install-hardware-overlay.sh`](mainline/scripts/install-hardware-overlay.sh), [`build-rootfs-arch.sh`](mainline/scripts/build-rootfs-arch.sh)) sharing the exact same Linux 6.18.60 kernel, modules, firmware, ES-DE, RetroArch, Wayland UI, and PortMaster overlay.
  - Optional **Droidloom (Android 17)** native Wayland runtime (`WITH_DROIDLOOM=1`, plus optional `WITH_DROIDLOOM_GAPPS=1` for Google Play Store) running over Mali-G57 Panfrost (`drm_dma_heap` + [`0011-drm-panfrost-enable-syncobj-timeline.patch`](mainline/patches/common/0011-drm-panfrost-enable-syncobj-timeline.patch) + `CONFIG_EROFS_FS` + `CONFIG_DMABUF_HEAPS_SYSTEM`), native **280 DPI**, PipeWire audio, `retrogame_joypad` input, shared `/sdcard/ROMs` + `/sdcard/LinuxDownloads` storage, pre-bundled Material Files, and automatic APK staging (`~/ROMs/android/apks/`).
  - **Multi-app Android workflow without returning to ES-DE:** Open `00 Android Launcher` (`Launcher3QuickStep`) directly or press `Select + Home` → **`Android: switch or open app`** (`rgslide-wl-focus` + `droidloomctl`) to jump between running or installed Android apps instantly in the same session.
  - **Android GL driver toggle (`Mesa` default vs `ANGLE`):** Live-switchable from the Quick Access Panel (`rgslide-ctl android-gl`), defaulting games to native **Mesa Panfrost GLES** so games incompatible with ANGLE-over-panvk launch cleanly.
  - **Upgrade-safe T820 CPU tuning:** [`rgslide-droidloom-prepare`](mainline/overlay/usr/local/sbin/rgslide-droidloom-prepare) + [`rgslide-android.rc`](mainline/overlay/usr/share/rgslide/droidloom/rgslide-android.rc) + `DROIDLOOM_BIG_CPUS=4-7` / `DROIDLOOM_LITTLE_CPUS=0-3` pin background `dex2oat64` to 2 threads on the 4 LITTLE Cortex-A55 cores (`cpu0-3`) with `speed-profile`, keeping idle Android CPU load under ~10%.

### Known Limitations & Pending Roadmap

* **Vulkan Support via PanVK (Pending):** Graphics acceleration currently provides OpenGL 3.1 and OpenGL ES 3.1 via Mesa Panfrost. Full Vulkan support on Mali-G57 (Valhall v9) depends on upstream Mesa's `panvk` Valhall backend.
* **USB-C DisplayPort / HDMI Alt-Mode (Pending):** Port the proprietary Unisoc 5.4 **DPTX (`sprd,dptx`) + USB31-DP PHY** stack to Linux 6.18 DRM/bridge for external USB-C video output (USB-C Host OTG data/peripherals already work).
* **Hardware Video Decoder (VPU) (Pending):** Hardware decode worked on [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4) via `libhybris` but has no upstream mainline V4L2 stateless driver for the Unisoc T820 VSP, so video playback currently decodes in software.
* **RG406H / RG476H Profiles:** Carried over from `legacy-5.4` and untested on Linux 6.18.

---

## Building from Source (Reproducible Fresh Clone)

All external dependencies are pinned in [`SOURCES.md`](SOURCES.md) and fetched automatically — no hidden local paths are required to compile the kernel, out-of-tree modules, Wayland UI binaries (`rgslide-panel`, `rgslide-osd`, `rgslide-wl-focus`), or boot/rootfs images.

### Host Prerequisites (Debian / Ubuntu x86_64)

```bash
sudo apt-get install -y \
  build-essential gcc-aarch64-linux-gnu bc bison flex \
  libssl-dev libelf-dev device-tree-compiler \
  lz4 cpio xz-utils zstd gpgv curl git patch python3 \
  qemu-user-static debootstrap
```

### 1. Fetch Pinned External Sources

```bash
./mainline/scripts/fetch-sources.sh
```

Downloads pinned `third_party/mu300-linux` (`833616a6c03a7c0245300c5946d98ec98b09bb94`) and static `arm64` BusyBox (`third_party/busybox-aarch64/busybox`).

### 2. Cross-Compile Linux 6.18.60 (`Image` + `Image.lk`)

```bash
./mainline/scripts/build-kernel.sh
```

Fetches `linux-6.18.60.tar.xz` from `cdn.kernel.org`, verifies its GPG signature against `sha256sums.asc`, applies the `ums9620` base port + `mainline/patches/`, and builds `out/mainline/Image` and `out/mainline/Image.lk`.

### 3. Build Out-of-Tree Modules (`rgslide_joypad`, Wi-Fi/BT, Modem, Audio)

```bash
./mainline/scripts/build-modules.sh
```

Compiles `rgslide_joypad.ko`, `wcn_bsp`, `sprd_wlan_combo`, `sprdbt_tty`, `sprd_modem`, and `sprd_audio` into `out/mainline/modules/<kernel-release>/extra/`.

### 4. Pack the Android Boot v4 Image

```bash
./mainline/scripts/pack-boot.sh
```

Produces `out/mainline/boot-mainline-m0.img` with the minimal `mainline/initramfs/` LZ4-legacy ramdisk.

### 5. Build Standalone Rootfs & BROM Release Archive (Debian 13 or Arch Linux ARM)

```bash
# Debian 13 (Trixie) arm64 (default):
./mainline/scripts/build-rootfs.sh
./mainline/scripts/build-release.sh v1.0.0-rc1

# Arch Linux ARM aarch64 + PipeWire + persistent labwc Wayland:
./mainline/scripts/build-rootfs.sh arch
DISTRO=arch ./mainline/scripts/build-release.sh v1.0.0-rc1

# Arch Linux ARM aarch64 + PipeWire + Droidloom (Android 17, no GApps):
WITH_DROIDLOOM=1 ./mainline/scripts/build-rootfs.sh arch
DISTRO=arch WITH_DROIDLOOM=1 ./mainline/scripts/build-release.sh v1.0.0-rc1

# Arch Linux ARM aarch64 + PipeWire + Droidloom (Android 17 + Google Play Store):
WITH_DROIDLOOM=1 WITH_DROIDLOOM_GAPPS=1 ./mainline/scripts/build-rootfs.sh arch
DISTRO=arch WITH_DROIDLOOM=1 WITH_DROIDLOOM_GAPPS=1 ./mainline/scripts/build-release.sh v1.0.0-rc1
```

Or rebuild the boot image, Wayland UI binaries, rootfs, and BROM `.tar.zst` archive (Slot B `boot.img`, `misc.img`, `userdata.ext4`, FDL loaders, `flash.sh`, and `SHA256SUMS`) in a single command after any change:

```bash
./mainline/scripts/build-release.sh --all v1.0.0-rc1
DISTRO=arch WITH_DROIDLOOM=1 WITH_DROIDLOOM_GAPPS=1 ./mainline/scripts/build-release.sh --all v1.0.0-rc1
```

---

## Flashing & A/B Slot Safety

### Step 0 — Mandatory Stock Backup

**Flashing replaces Android completely; there is no dual-boot.** Before modifying a stock console, dump your stock partitions (using [`scripts/dump-min.sh`](scripts/dump-min.sh) or `tools/spd_dump`) or obtain Anbernic's official factory firmware package to restore via BROM.

### A/B Slot Convention

- **Slot B (`boot_b`):** Known-good / rescue installation.
- **Slot A (`boot_a`):** Mainline development & testing slot.

Always check the active slot before flashing:

```bash
fastboot getvar current-slot
./mainline/scripts/flash-slot-a.sh out/mainline/boot-mainline-m0.img
```

See [`mainline/README.md`](mainline/README.md) for BROM single-try Slot A flashing (`brom-flash-slot-a.sh`), live USB flashing (`usb-flash-slot-a.py`), and the full milestone history.

---

## Default Credentials & Network Surface

Development images default to:
- **User:** `console` (password `console`, passwordless `sudo`)
- **Root:** password `root` (`PermitRootLogin prohibit-password`)
- **USB Gadget Network:** `usb0` at `10.55.0.2/24` (host `10.55.0.1/24` via [`scripts/pc-usb-net.sh`](scripts/pc-usb-net.sh)) + `sshd`.

Change default passwords (`passwd` / `sudo passwd root`) and configure SSH keys before connecting to untrusted networks.

---

## Repository Layout

```text
.
├── .github/workflows/ci.yml   # Lint + real arm64 Linux 6.18.60 + rgslide_joypad.ko CI build
├── SOURCES.md                 # Pinned third_party/ upstream URLs and commit SHAs
├── MANIFEST.md                # SHA-256 checksums for vendored tools
├── CONTRIBUTING.md            # Contribution rules & pre-PR verification checklist
├── docs/images/               # Hardware-captured screenshots for documentation
├── devices/                   # Device profiles (rgslide, rg406h, rg476h)
├── mainline/                  # Primary Linux 6.18 LTS kernel, patches, modules, initramfs & systemd
│   ├── config/                # Kernel Kconfig fragments (rgslide-m0.config)
│   ├── dts/                   # Custom device trees / overlays
│   ├── initramfs/             # Minimal LZ4-legacy bring-up/switch_root initramfs
│   ├── modules/rgslide_joypad/# Out-of-tree Hall-effect gamepad driver
│   ├── overlay/               # Console UI menus, translations, rgslide-ctl, Droidloom & autoconfig
│   ├── patches/               # Kernel (common/), audio/, and modem/ patches
│   ├── scripts/               # fetch-sources, build-kernel, build-modules, pack-boot, rootfs & release
│   └── systemd/               # Native Stage 2 services (audio, fan, refresh, IMU, sleep, ES-DE, Wi-Fi)
├── scripts/                   # Legacy helpers, Step 0 backup, BROM misc rescue & host USB net
└── tools/                     # mkbootimg, avbtool, lpunpack, spd_dump, flash-rgslide.sh, rgslide-ui
```

---

## Credits & Acknowledgments

`rgslide-linux` stands on the shoulders of awesome open-source projects:

- **[Droidloom](https://github.com/denialwm/droidloom)** (by [`denialwm`](https://github.com/denialwm)) — Native Wayland Android 17 application runtime (`droidloom-runtime`, `droidloom-image`, and optional `droidloom-gapps`) powering hardware-accelerated Android apps and games on Mali-G57 Panfrost.
- **[`mu300-linux`](SOURCES.md)** — Base mainline Linux `ums9620` SoC bring-up port.
- **[Mesa Panfrost](https://mesa3d.org/)**, **[`labwc`](https://labwc.github.io/)**, and **[PipeWire](https://pipewire.org/)** — Open-source Mali-G57 graphics, Wayland compositor with Direct Scanout, and low-latency audio stack.
- **[EmulationStation Desktop Edition (ES-DE)](https://es-de.org/)**, **[RetroArch / Libretro](https://www.retroarch.com/)**, and **[PortMaster](https://portmaster.games/)** — Gaming frontend, emulators, and Linux port ecosystem.
- **[Material Files](https://github.com/zhanghai/MaterialFiles)** (GPLv3) — Pre-bundled open-source Android file manager.

---

## Licensing & Proprietary Firmware Disclosure

- **Original code:** MIT License — see [`LICENSE`](LICENSE).
- **Third-party attributions & GPL source offer:** See [`NOTICE`](NOTICE) and [`THIRD-PARTY.md`](THIRD-PARTY.md).
- **No proprietary blobs in Git:** `dump/`, `out/`, and `third_party/` are gitignored. Hardware firmware blobs (Marlin3 Wi-Fi/BT, AGDSP, CM4 sensorhub) are extracted from the user's own device partitions on-device or from their Step 0 backup.
