# rgslide-linux: Mainline Linux 6.18 LTS for Anbernic Unisoc T820 Handhelds

> **Branch Policy:** `main` runs **Linux 6.18 LTS (`6.18.60`) + native Mesa Panfrost + DRM/KMS** with two supported `aarch64` userlands sharing the exact same mainline kernel and hardware layer: **Debian 13 (Trixie)** and **Arch Linux ARM** (with native **PipeWire + WirePlumber** audio and optional **Droidloom** Android 17 Wayland app support — zero `libhybris`).
> The archived Stage 1 (`v0.9.2`, stock `5.4.233` kernel + `libhybris` + PanVK) tree and prebuilt BROM release instructions are preserved on the [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4) branch.

Native Linux distribution for **Anbernic Unisoc T820 (`ums9620_2h10`)** handheld gaming consoles, replacing stock Android with a **mainline Linux 6.18 LTS kernel**, open-source **Mesa Panfrost** GPU acceleration (Mali-G57 at 680 MHz), native DRM/KMS 60/120 Hz display switching, EmulationStation Desktop Edition (ES-DE), RetroArch (147 official Libretro cores), PortMaster (native KMS & Weston/XWayland Panfrost), low-latency ALSA / **PipeWire + WirePlumber** audio (internal speaker + Bluetooth A2DP), optional **Droidloom (Android 17)** native Wayland windows over Mali-G57 Panfrost at 120 Hz, active-cooling PWM fan control, Wi-Fi, Bluetooth 5.0 (including external BT/USB gamepads), USB-C OTG Host mode, touchscreen, IMU, native `FF_RUMBLE` vibration, and physical Hall-effect controls.

---

## Supported Devices

| Device | Display | Refresh Rate | Mainline 6.18 Status | Profile |
| :--- | :--- | :--- | :--- | :--- |
| **Anbernic RG Slide** | 4.7" 1280×960 | 60 / 120 Hz | **Primary bring-up target — verified on hardware** | `devices/rgslide` |
| **Anbernic RG406H** | 4.0" 960×720 | 60 Hz | Profile carried from `legacy-5.4` — **untested on 6.18** | `devices/rg406h` |
| **Anbernic RG476H** | 4.7" 1280×960 | 60 / 120 Hz | Profile carried from `legacy-5.4` — **untested on 6.18** | `devices/rg476h` |

---

## Architecture Overview

```text
+-------------------------------------------------------------------+
| ES-DE (120 FPS) | RetroArch (147 cores) | PortMaster | Droidloom  |
+-------------------------------------------------------------------+
| Debian 13 arm64 (Mesa 25 / ALSA)  OR  Arch Linux ARM (Mesa 26 /   |
| PipeWire + WirePlumber / labwc Wayland / optional Android 17)     |
+-------------------------------------------------------------------+
|               Mainline Linux 6.18 LTS (6.18.60)                   |
|  sprd-drm (DPU R6P0) | panfrost (Mali-G57 680 MHz) | ufs-sprd     |
|  rgslide_joypad (+FF_RUMBLE) | edt-ft5x06 | dwc3 OTG | sprd_audio |
+-------------------------------------------------------------------+
|           Anbernic RG Slide Hardware (Unisoc T820 / ums9620)      |
+-------------------------------------------------------------------+
```

No `libhybris`, no `libGLES_mali.so`, no `libtlspad.so`, and no stock vendor `linker64` blobs are used anywhere in this stack.

---

## Hardware Status (Verified on RG Slide)

### Working on Linux 6.18.60

* **Kernel & Storage:**
  - Official upstream **Linux 6.18.60** tarball from `cdn.kernel.org` (GPG-verified during build via `sha256sums.asc`), built with the `ums9620` base port from pinned [`mu300-linux`](SOURCES.md) plus `mainline/patches/`.
  - Boots via stock `vendor_boot` DTB + LK load-offset stub (`Image.lk`), 8 CPUs, 8 GiB RAM, `/dev/kvm`, `ramoops`/`pstore`, and full 128 GB UFS storage (`ufs-sprd`).
* **Display & 3D GPU (Mali-G57 + DPU R6P0):**
  - Open-source **Mesa 25.0.7 Panfrost** (stock Debian 13 Trixie arm64 package) exposing OpenGL 3.1 / GLES 3.1 on `/dev/dri/renderD128` (Mali-G57 Valhall v9, GPU ID `0x9091`).
  - Mali-G57 DVFS scaled from boot default 26 MHz to **680 MHz** via [`0004-drm-panfrost-add-sprd-ums9620-mali-g57.patch`](mainline/patches/common/0004-drm-panfrost-add-sprd-ums9620-mali-g57.patch) (`panfrost.sprd_dvfs_index=5`).
  - Native DRM/KMS (`sprd-drm`, `/dev/dri/card1`) with live **60 ↔ 120 Hz** refresh switching (`rgslide-mainline-refresh`, default `auto`: **120 Hz** in ES-DE, **60 Hz** in RetroArch) plus PWM backlight (`64030000.pwm` + `pwm_bl`).
  - **ES-DE** (auto-restarting service), **RetroArch** (147 official `linux/aarch64` Libretro core shared libraries bundled, with clean dynamic linker dependencies verified; melonDS DS runs at 60 FPS when microphone capture is set to silence (`melonds_mic_input = "silence"`) to avoid ALSA capture thread stalls with ARM64 JIT enabled), and **PortMaster** (native KMS + native Weston 14 / XWayland Panfrost wrapper `rgslide-mainline-westonwrap.sh` + FUSE/SquashFS support).
* **Controls, Touch, Native Rumble, External Gamepads & IMU:**
  - Out-of-tree [`rgslide_joypad.ko`](mainline/modules/rgslide_joypad/rgslide_joypad.c) powers the Hall-effect stick rails (`adc-power-ctl1`, `adc-power-ctl3`, `amux-en`), exposes the full 21-button + 6-axis gamepad (`retrogame_joypad`, auto-calibrated Hall triggers), and bridges Linux input **`FF_RUMBLE`** directly to the UMP9620/SC2730 PMIC vibrator via `input_ff_create_memless()`. Note: the physical hardware vibrator is an ERM motor on an LDO regulator (binary on/off state); the memless layer exposes standard rumble effect slots so stock RetroArch, SDL2, and PortMaster games trigger vibration without custom forks.
  - External **Bluetooth & USB gamepads** out of the box (`uhid`, `uinput`, `hid-playstation`, `hid-sony`, `hid-nintendo`, `xpad`, `led-class-multicolor`) with 441 official RetroArch `udev` autoconfig profiles and a 757-controller SDL `gamecontrollerdb.txt` synced across ES-DE, SDL2, and PortMaster (`mod_Debian GNU/Linux.txt`).
  - Global hotkeys across ES-DE, RetroArch, and PortMaster (`rgslide-mainline-hotkeyd` + `hotkey-launch.py`): `Select + Home` opens the Control Panel (auto-saving state in RetroArch), `Start + Back` exits cleanly to ES-DE (auto-saving state, plus 1.5 s global hold recovery).
  - FT8201P touchscreen (`edt-ft5x06` with `1280×960` DT display-coords calibration and `ID_INPUT_MOUSE=1` for RetroArch DS touch), Hall slider & volume/power keys (`gpio-keys`).
  - Pure-Python CM4 sensorhub loader (`rgslide-mainline-imu`) streaming 50 Hz ICM-42607 accelerometer + gyroscope data over DSU/Cemuhook UDP (`127.0.0.1:26760`).
* **Audio, Cooling, Power, USB-C OTG & Standby:**
  - Internal stereo speaker audio via AGDSP + VBC v4 + UMP9620 codec (`sprd_audio`, `rgslide-mainline-audio`) and low-latency (~42 ms) `rgslide-mainline-audiod`.
  - Active-cooling PWM fan ([`0008-pwm-sprd-qogirn6pro-regs-shift.patch`](mainline/patches/common/0008-pwm-sprd-qogirn6pro-regs-shift.patch) fixing `regs_shift=14` channel stride + active-low duty + `GPIO_121` power enable) with stall-free 0.5 s kick-start pulse, 8 presets (`auto`, `off`, `silent`, `low`, `medium`, `high`, `turbo`, `max`) in the on-screen panel (`rgslide-ui`), and instant shutoff on slider close (`rgslide-mainline-sleepd`).
  - **USB-C Dual-Role OTG (`device` ↔ `host`):** Switch between USB gadget SSH (`10.55.0.2`) and xHCI **USB-C Host OTG** (wired gamepads, USB hubs, keyboards, USB storage) from the Control Panel (`rgslide-mainline-usb`), with safe AW32257 5V OTG boost control and automatic reset to `device` / boost-off on every boot.
  - Battery fuel gauge (`sc27xx-fgu`), charger (`aw32257`), offline/NTP clock persistence (`rgslide-clock` + `systemd-timesyncd`), and `s2idle` suspend + `/dev/rtc0` wake.
* **Networking & Bluetooth:**
  - Marlin3 SDIO Wi-Fi 2.4 / 5 GHz (`wcn_bsp` + `sprd_wlan_combo`, managed by `rgslide-mainline-wpa.service`).
  - **Bluetooth 5.0 (`hci0` + `hidp` + `uhid` + `bluetoothd`):** Patched SDIO `sprdbt_tty` (`0001-sprdbt-tty-sdio-transport.patch`, SDIO channels 3/17 + 4-byte `bus_puh_t` header) + `rgslide-bt-init` + native `btattach -P h4` via `rgslide-mainline-bt.service` + `UserspaceHID=true` / `ClassicBondedOnly=false` for seamless controller pairing.
  - USB Gadget ECM (`10.55.0.2/24` + SSH) and ACM serial console (`/dev/ttyACM0`).

* **Arch Linux ARM (`aarch64`), PipeWire & Droidloom (Android 17 Wayland):**
  - Modular multi-distro rootfs support ([`install-hardware-overlay.sh`](mainline/scripts/install-hardware-overlay.sh), [`build-rootfs-arch.sh`](mainline/scripts/build-rootfs-arch.sh)) sharing the exact same Linux 6.18.60 kernel, Stage 2 modules, firmware, ES-DE, RetroArch (Mesa 26 Panfrost), `rgslide-ui`, and PortMaster overlay as Debian 13.
  - Native **PipeWire + WirePlumber** audio on Arch Linux ARM with a static low-latency 8 KiB DMA sink on `hw:0,1` (avoiding `sprd-dmaengine-pcm`'s 128 KiB IRAM limit) and Bluetooth A2DP sink routing (`rgslide-mainline-volume` drives `wpctl`).
  - Optional **Droidloom (Android 17)** native Wayland container (`WITH_DROIDLOOM=1`, no GApps by default) running over Mali-G57 Panfrost (`drm_dma_heap` + [`0011-drm-panfrost-enable-syncobj-timeline.patch`](mainline/patches/common/0011-drm-panfrost-enable-syncobj-timeline.patch) + `CONFIG_EROFS_FS` + `CONFIG_DMABUF_HEAPS_SYSTEM`), borderless fullscreen `labwc` at **120 Hz** (`wlr-randr`), native **280 DPI**, PipeWire audio, `retrogame_joypad` input, shared `/sdcard/ROMs` + `/sdcard/LinuxDownloads` storage, dedicated ES-DE **Android** section (`rgslide-droidloom`), Wayland loading splash (`droidloom-splash.py`), in-app **`Select + Home`** Control Panel & **`Start + Back`** clean shutdown (0 residual Android processes when returning to ES-DE), and automatic APK staging (`~/ROMs/android/apks/`).

### Known Limitations & Pending Roadmap

* **Vulkan Support via PanVK (Pending):** Graphics acceleration currently provides OpenGL 3.1 and OpenGL ES 3.1 via Mesa Panfrost. Vulkan support on Mali-G57 (Valhall v9) depends on upstream Mesa's `panvk` Valhall backend, which is under active upstream development and not yet enabled in stock Debian 13 Mesa packages. Tracking, testing, and integrating upstream PanVK Valhall developments is planned to enable native Vulkan.
* **USB-C DisplayPort / HDMI Alt-Mode (Pending):** Port the proprietary Unisoc 5.4 **DPTX (`sprd,dptx`) + USB31-DP PHY** stack to Linux 6.18 DRM/bridge for external USB-C video output (USB-C Host OTG data/peripherals already work).
* **90 Hz Control Panel Preset (Pending):** `rgslide-mainline-refresh` and `rgslide-droidloom` already support 60/90/120 Hz; exposing the 90 Hz option directly in `panel.menu` is queued next.
* **Hardware Video Decoder (VPU) (Pending):** Hardware decode worked on [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4) (stock `vpu.ko`/`jpg.ko` + vendor OMX decoders via `libhybris`) but was lost when moving to mainline. No upstream V4L2 driver exists for the Unisoc T820 VSP, so video playback and libretro cores currently decode in software. Restoring it means either porting the vendor VSP driver to 6.18 with a V4L2 stateless frontend, or reintroducing `libhybris` for the decoder only (which this project avoids).
* **RG406H / RG476H Profiles:** Carried over from `legacy-5.4` and untested on Linux 6.18.

---

## Building from Source (Reproducible Fresh Clone)

All external dependencies are pinned in [`SOURCES.md`](SOURCES.md) and fetched automatically — no hidden local paths are required to compile the kernel, out-of-tree modules, or boot image.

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

# Arch Linux ARM aarch64 + PipeWire:
./mainline/scripts/build-rootfs.sh arch
DISTRO=arch ./mainline/scripts/build-release.sh v1.0.0-rc1

# Arch Linux ARM aarch64 + PipeWire + Droidloom (Android 17, no GApps):
WITH_DROIDLOOM=1 ./mainline/scripts/build-rootfs.sh arch
DISTRO=arch WITH_DROIDLOOM=1 ./mainline/scripts/build-release.sh v1.0.0-rc1
```

Or rebuild the boot image, rootfs, and BROM `.tar.zst` archive (Slot B `boot.img`, `misc.img`, `userdata.ext4`, FDL loaders, `flash.sh`, and `SHA256SUMS`) in a single command after any kernel, module, or daemon change:

```bash
./mainline/scripts/build-release.sh --all v1.0.0-rc1
DISTRO=arch WITH_DROIDLOOM=1 ./mainline/scripts/build-release.sh --all v1.0.0-rc1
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
├── devices/                   # Device profiles (rgslide, rg406h, rg476h)
├── mainline/                  # Primary Linux 6.18 LTS kernel, patches, modules, initramfs & systemd
│   ├── config/                # Kernel Kconfig fragments (rgslide-m0.config)
│   ├── dts/                   # Device tree notes / future overlays
│   ├── initramfs/             # Minimal LZ4-legacy bring-up/switch_root initramfs
│   ├── modules/rgslide_joypad/# Out-of-tree Hall-effect gamepad driver
│   ├── overlay/               # Native console UI menus, translations, rgslide-ctl & autoconfig
│   ├── patches/               # Kernel (common/), audio/, and modem/ patches
│   ├── scripts/               # fetch-sources, build-kernel, build-modules, pack-boot, flash helpers
│   └── systemd/               # Native Stage 2 services (audio, fan, refresh, IMU, sleep, ES-DE, Wi-Fi)
├── scripts/                   # Rootfs builder, Step 0 backup, BROM misc rescue & host USB net helpers
└── tools/                     # mkbootimg, avbtool, lpunpack, spd_dump, flash-rgslide.sh, rgslide-ui
```

---

## Licensing & Proprietary Firmware Disclosure

- **Original code:** MIT License — see [`LICENSE`](LICENSE).
- **Third-party attributions & GPL source offer:** See [`NOTICE`](NOTICE) and [`THIRD-PARTY.md`](THIRD-PARTY.md).
- **No proprietary blobs in Git:** `dump/`, `out/`, and `third_party/` are gitignored. Hardware firmware blobs (Marlin3 Wi-Fi/BT, AGDSP, CM4 sensorhub) are extracted from the user's own device partitions on-device or from their Step 0 backup.
