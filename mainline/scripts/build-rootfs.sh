#!/usr/bin/env bash
# Assemble a clean, standalone Linux 6.18 LTS Debian 13 (Trixie) arm64 rootfs
# image (zero libhybris, zero /opt/android, zero Stage 1 5.4.233 blobs).
#
# Reuses a cached base Debian rootfs in out/mainline/base-rootfs so repeated
# rebuilds after kernel/module/daemon/menu edits finish in seconds.
#
# Usage:
#   ./mainline/scripts/build-rootfs.sh [output.ext4]
#   DEVICE=rgslide SIZE=2600M ./mainline/scripts/build-rootfs.sh
#   REBUILD_BASE=1 ./mainline/scripts/build-rootfs.sh

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
OUT_MAIN="$ROOT_DIR/out/mainline"
DEVICE="${DEVICE:-rgslide}"
DEV_DIR="$ROOT_DIR/devices/$DEVICE"
KV="${KV:-6.18.60}"
KREL="${KREL:-${KV}-rgslide-m0}"
IMG="${1:-$OUT_MAIN/rootfs-mainline-${DEVICE}.ext4}"
SIZE="${SIZE:-4096M}"
MIRROR="${MIRROR:-https://deb.debian.org/debian}"

BASE_DIR="$OUT_MAIN/base-rootfs"
MOD_SRC="$OUT_MAIN/modules/$KREL/extra"
WIFI_FW_DIR="${WIFI_FW_DIR:-$ROOT_DIR/out/wifi-fw}"
BT_INIT_BIN="${BT_INIT_BIN:-$ROOT_DIR/out/bt/bt-init}"
ESDE_SRC="${ESDE_SRC:-$ROOT_DIR/out/esde-root/opt/es-de}"
RA_STAGE_SRC="${RA_STAGE_SRC:-$ROOT_DIR/out/retroarch-stage/opt/retroarch}"
LIBRETRO_CORES_DIR="${LIBRETRO_CORES_DIR:-$OUT_MAIN/libretro-cores}"
LIBRETRO_INFO_DIR="${LIBRETRO_INFO_DIR:-$OUT_MAIN/libretro-info}"
EXTRA_CORES_DIR="${EXTRA_CORES_DIR:-$ROOT_DIR/out/extra-cores}"
EXTRA_CORES_INFO_DIR="${EXTRA_CORES_INFO_DIR:-$ROOT_DIR/out/extra-cores-info}"
PORTMASTER_ZIP="${PORTMASTER_ZIP:-$OUT_MAIN/downloads/PortMaster.zip}"
RA_EXTRA_LIBS="${RA_EXTRA_LIBS:-$ROOT_DIR/out/ra-extra-libs/usr/lib/aarch64-linux-gnu}"
RA_ASSETS_SRC="${RA_ASSETS_SRC:-$ROOT_DIR/out/ra-assets-x/usr/share/libretro/assets}"

UI_BIN="$ROOT_DIR/out/rgslide-ui.lang"
[ -x "$UI_BIN" ] || UI_BIN="$ROOT_DIR/out/rgslide-ui"

MAINLINE_PKGS="systemd systemd-sysv init systemd-resolved systemd-timesyncd \
  openssh-server wpasupplicant iw rfkill bluez alsa-utils kmod udev dbus \
  usbutils pciutils iproute2 iputils-ping ca-certificates locales sudo \
  vim-tiny htop curl unzip zip xmlstarlet e2fsprogs python3 python3-requests \
  python3-pil libegl1 libgles2 libgl1-mesa-dri libgbm1 libdrm2 mesa-utils \
  kmscube libsdl2-2.0-0 libsdl2-mixer-2.0-0 libsdl2-image-2.0-0 \
  libsdl2-ttf-2.0-0 libsdl2-net-2.0-0 libsdl2-gfx-1.0-0 libopenal1 \
  libvorbisfile3 libmodplug1 libopusfile0 libtheora0 fonts-noto-core \
  fonts-dejavu-core libinih1 libavcodec61 libavfilter10 libavformat61 \
  libavutil59 libfreetype6 libharfbuzz0b libicu76 retroarch squashfuse fuse3 weston xwayland"

# Check required local artifacts
for req in "$MOD_SRC/panfrost.ko" "$MOD_SRC/sprd-drm.ko" "$MOD_SRC/rgslide_joypad.ko" \
           "$MOD_SRC/wcn_bsp.ko" "$MOD_SRC/sprd_wlan_combo.ko" "$MOD_SRC/sprdbt_tty.ko" \
           "$ESDE_SRC/bin/es-de" "$UI_BIN"; do
    [ -e "$req" ] || { echo "[build-rootfs] ERROR: missing required artifact: $req" >&2; exit 1; }
done

mkdir -p "$OUT_MAIN"

# 1. Prepare cached Debian 13 (Trixie) arm64 base rootfs
umnt_base() {
    for m in dev sys proc; do
        if mountpoint -q "$BASE_DIR/$m" 2>/dev/null; then
            sudo mount --make-rslave "$BASE_DIR/$m" 2>/dev/null || true
            sudo umount -R "$BASE_DIR/$m" 2>/dev/null || true
        fi
    done
}

if [ "${REBUILD_BASE:-0}" = "1" ] || [ ! -x "$BASE_DIR/usr/bin/retroarch" ] || \
   [ ! -x "$BASE_DIR/usr/bin/amixer" ] || [ ! -x "$BASE_DIR/usr/lib/systemd/systemd-timesyncd" ] || \
   [ ! -x "$BASE_DIR/usr/bin/xmlstarlet" ] || [ ! -x "$BASE_DIR/usr/bin/zip" ] || \
   [ ! -x "$BASE_DIR/usr/bin/Xwayland" ]; then
    if [ ! -x /usr/bin/qemu-aarch64-static ]; then
        echo "[build-rootfs] ERROR: /usr/bin/qemu-aarch64-static not found." >&2
        echo "Please install qemu-user-static on the host (e.g. sudo apt-get install qemu-user-static)." >&2
        exit 1
    fi
    if [ ! -x "$BASE_DIR/usr/bin/dpkg" ] && [ -z "${SEED_ROOTFS:-}" ] && ! command -v debootstrap >/dev/null 2>&1; then
        echo "[build-rootfs] ERROR: debootstrap command not found." >&2
        echo "Please install debootstrap on the host (e.g. sudo apt-get install debootstrap)." >&2
        exit 1
    fi
    trap umnt_base EXIT
    if [ "${REBUILD_BASE:-0}" = "1" ]; then
        sudo rm -rf "$BASE_DIR"
    fi
    if [ ! -x "$BASE_DIR/usr/bin/dpkg" ]; then
        if [ -n "${SEED_ROOTFS:-}" ] && [ -x "$SEED_ROOTFS/usr/bin/dpkg" ] && [ "${REBUILD_BASE:-0}" != "1" ]; then
            echo "[build-rootfs] seeding $BASE_DIR from $SEED_ROOTFS..."
            sudo rm -rf "$BASE_DIR"
            sudo cp -a "$SEED_ROOTFS" "$BASE_DIR"
            sudo rm -rf "$BASE_DIR/opt/android" "$BASE_DIR/opt/android-link" \
                "$BASE_DIR/opt/hybris" "$BASE_DIR/opt/hybris-glvnd" \
                "$BASE_DIR/opt/emulationstation" "$BASE_DIR/opt/rgslide" \
                "$BASE_DIR/system" "$BASE_DIR/vendor" "$BASE_DIR/apex" \
                "$BASE_DIR/lib/modules/5.4.233" \
                "$BASE_DIR/usr/share/glvnd/egl_vendor.d/10_libhybris.json" \
                "$BASE_DIR/etc/ld.so.conf.d/rgslide-hybris.conf" \
                "$BASE_DIR/etc/ld.so.conf.d/es.conf" \
                "$BASE_DIR/etc/profile.d/rgslide-hybris.sh" \
                "$BASE_DIR/etc/environment.d/60-rgslide-hybris.conf" \
                "$BASE_DIR/etc/modules-load.d/00-rgslide-dvfs.conf" \
                "$BASE_DIR/etc/modules-load.d/rgslide-"*.conf \
                "$BASE_DIR/etc/modprobe.d/rgslide-"*.conf \
                "$BASE_DIR/etc/systemd/network/10-sipa-usb0.network" \
                "$BASE_DIR/etc/systemd/system/systemd-udev-trigger.service.d" \
                "$BASE_DIR/usr/local/lib/aarch64-linux-gnu"
        else
            echo "[build-rootfs] bootstrapping fresh Debian 13 (Trixie) arm64 into $BASE_DIR..."
            sudo rm -rf "$BASE_DIR"
            sudo debootstrap --arch=arm64 --variant=minbase --include=systemd-sysv,init \
                trixie "$BASE_DIR" "$MIRROR"
        fi
    fi

    echo "[build-rootfs] ensuring native Mesa Panfrost, SDL2, ALSA, RetroArch, Wi-Fi & BT packages..."
    sudo cp /usr/bin/qemu-aarch64-static "$BASE_DIR/usr/bin/"
    sudo cp /etc/resolv.conf "$BASE_DIR/etc/resolv.conf"
    for m in proc sys dev; do
        mountpoint -q "$BASE_DIR/$m" || sudo mount --rbind "/$m" "$BASE_DIR/$m"
    done
    printf '#!/bin/sh\nexit 101\n' | sudo tee "$BASE_DIR/usr/sbin/policy-rc.d" >/dev/null
    sudo chmod 755 "$BASE_DIR/usr/sbin/policy-rc.d"
    sudo chroot "$BASE_DIR" /usr/bin/env DEBIAN_FRONTEND=noninteractive LC_ALL=C \
        sh -c "apt-get update -qq && apt-get install -y --no-install-recommends -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold $MAINLINE_PKGS && apt-get clean && rm -rf /var/lib/apt/lists/* /var/cache/apt/*.bin"
    sudo rm -f "$BASE_DIR/usr/sbin/policy-rc.d"

    # Locale, default user/root credentials, SSH host keys
    sudo sed -i 's/^# *en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' "$BASE_DIR/etc/locale.gen"
    sudo chroot "$BASE_DIR" /usr/bin/env LC_ALL=C sh -c '
        locale-gen >/dev/null 2>&1 || true
        update-locale LANG=en_US.UTF-8 >/dev/null 2>&1 || true
        id console >/dev/null 2>&1 || useradd -m -s /bin/bash -G sudo,audio,video,input,render,plugdev,netdev,bluetooth console
        usermod -aG sudo,audio,video,input,render,plugdev,netdev,bluetooth console 2>/dev/null || true
        echo "console:console" | chpasswd
        echo "root:root" | chpasswd
        ssh-keygen -A >/dev/null 2>&1 || true
        systemctl enable systemd-networkd systemd-timesyncd ssh getty@ttyGS0 >/dev/null 2>&1 || true
    '
    printf 'console ALL=(ALL) NOPASSWD:ALL\n' | sudo tee "$BASE_DIR/etc/sudoers.d/console" >/dev/null
    sudo chmod 440 "$BASE_DIR/etc/sudoers.d/console"
    sudo sed -i 's/^#*PermitRootLogin.*/PermitRootLogin prohibit-password/' "$BASE_DIR/etc/ssh/sshd_config"
    printf '#!/bin/sh\nexec /sbin/init "$@"\n' | sudo tee "$BASE_DIR/init" >/dev/null
    sudo chmod 755 "$BASE_DIR/init"
    printf '%s\n' "$DEVICE" | sudo tee "$BASE_DIR/etc/hostname" >/dev/null
    printf '127.0.0.1 localhost\n127.0.1.1 %s\n10.55.0.1 host\n' "$DEVICE" | sudo tee "$BASE_DIR/etc/hosts" >/dev/null

    umnt_base
    sudo rm -f "$BASE_DIR/usr/bin/qemu-aarch64-static" "$BASE_DIR/etc/resolv.conf"
    trap - EXIT
fi

STAGE="$(mktemp -d "$OUT_MAIN/rootfs-stage.XXXXXX")"
trap 'sudo rm -rf "$STAGE"' EXIT

echo "[build-rootfs] 1/6 copying cached Debian 13 base rootfs..."
sudo cp -a "$BASE_DIR/." "$STAGE/"

echo "[build-rootfs] 2/6 installing Linux $KREL Stage 2 modules (explicit insmod order, no udev modalias race)..."
sudo install -d "$STAGE/lib/modules/$KREL/extra"
STAGE2_MODS=(
    # Wireless / Bluetooth (Marlin3 SDIO)
    wcn_bsp.ko sprd_wlan_combo.ko sprdbt_tty.ko hidp.ko
    # Display & Mali-G57 GPU (Panfrost + DPU R6P0)
    drm_kms_helper.ko drm_dma_helper.ko sprd-drm.ko
    drm_shmem_helper.ko gpu-sched.ko panfrost.ko
    # Input, Touch, BT/USB Gamepads & FUSE
    edt-ft5x06.ko rgslide_joypad.ko uhid.ko uinput.ko fuse.ko
    led-class-multicolor.ko hid-playstation.ko hid-sony.ko hid-nintendo.ko xpad.ko
    # Mailbox, SIPC & CM4 Sensorhub IMU
    unisoc-mailbox.ko sprd-sipc-virt-bus.ko sprd_power_manager.ko
    sipc-core.ko spipe.ko sprd_modem_loader.ko
    # Internal AGDSP / VBC v4 / UMP9620 Audio
    sprd-dma.ko audio_mem.ko agdsp_access.ko audio_sipc.ko
    sprd_audcp_boot.ko sprd_audcp_dvfs.ko audio-dsp-dump.ko
    audio-pipe.ko sprd_apipe.ko mcdt_hw_r2p0.ko
    sprd-dmaengine-pcm.ko sprd-platform-pcm-routing.ko sprd-compr-2stage-dma.ko
    snd-soc-sprd-vbc-v4.ko snd-soc-sprd-vbc-fe.ko
    snd-soc-sprd-codec-ump9620-power.ko snd-soc-sprd-codec-ump9620-power-dev.ko
    snd-soc-sprd-codec-ump9620.ko snd-soc-sprd-dummy-codec.ko
    snd-soc-sprd-card.ko
)
for m in "${STAGE2_MODS[@]}"; do
    [ -f "$MOD_SRC/$m" ] && sudo install -m 0644 "$MOD_SRC/$m" "$STAGE/lib/modules/$KREL/extra/$m"
done
if [ -f "$OUT_MAIN/panfrost-stripped.ko" ] && [ "$OUT_MAIN/panfrost-stripped.ko" -nt "$STAGE/lib/modules/$KREL/extra/panfrost.ko" ]; then
    sudo install -m 0644 "$OUT_MAIN/panfrost-stripped.ko" "$STAGE/lib/modules/$KREL/extra/panfrost.ko"
fi
# Do NOT run depmod -a: Stage 2 services load modules in strict dependency order
# with required module parameters (e.g. audio_mem ddr32_base, snd-soc-sprd-card dummy_on_defer=1).
# Generating modules.alias would let systemd-udevd race-autoload them with wrong params.
sudo rm -f "$STAGE/lib/modules/$KREL"/modules.*

echo "[build-rootfs] 3/6 installing Marlin3 firmware and rgslide-bt-init..."
if [ -d "$WIFI_FW_DIR" ]; then
    sudo install -d "$STAGE/usr/lib/firmware"
    sudo cp -a "$WIFI_FW_DIR/." "$STAGE/usr/lib/firmware/"
    sudo cp -a "$WIFI_FW_DIR/sprd/"*.ini "$STAGE/usr/lib/firmware/" 2>/dev/null || true
fi
if [ -x "$BT_INIT_BIN" ]; then
    sudo install -d "$STAGE/usr/local/sbin"
    sudo install -m 0755 "$BT_INIT_BIN" "$STAGE/usr/local/sbin/rgslide-bt-init"
fi

echo "[build-rootfs] 4/6 installing native ES-DE, RetroArch cores/assets, and rgslide-ui..."
sudo install -d "$STAGE/opt" "$STAGE/usr/local/bin" "$STAGE/usr/share/rgslide/sounds"
sudo cp -a "$ESDE_SRC" "$STAGE/opt/es-de"

if [ -d "$RA_STAGE_SRC" ]; then
    sudo cp -a "$RA_STAGE_SRC" "$STAGE/opt/retroarch"
else
    sudo install -d "$STAGE/opt/retroarch/lib/libretro" "$STAGE/opt/retroarch/info" \
        "$STAGE/opt/retroarch/saves" "$STAGE/opt/retroarch/states" \
        "$STAGE/opt/retroarch/system" "$STAGE/opt/retroarch/config"
fi
[ -d "$EXTRA_CORES_DIR" ] && sudo cp -a "$EXTRA_CORES_DIR/"*.so "$STAGE/opt/retroarch/lib/libretro/" 2>/dev/null || true
[ -d "$EXTRA_CORES_INFO_DIR" ] && sudo cp -a "$EXTRA_CORES_INFO_DIR/"*.info "$STAGE/opt/retroarch/info/" 2>/dev/null || true
[ -d "$LIBRETRO_CORES_DIR" ] && sudo cp -a "$LIBRETRO_CORES_DIR/"*_libretro.so "$STAGE/opt/retroarch/lib/libretro/" 2>/dev/null || true
[ -d "$LIBRETRO_INFO_DIR" ] && sudo cp -a "$LIBRETRO_INFO_DIR/"*.info "$STAGE/opt/retroarch/info/" 2>/dev/null || true
if [ -d "$RA_EXTRA_LIBS" ]; then
    sudo install -d "$STAGE/opt/retroarch/lib"
    sudo cp -a "$RA_EXTRA_LIBS/." "$STAGE/opt/retroarch/lib/"
fi
if [ -d "$RA_ASSETS_SRC" ]; then
    sudo install -d "$STAGE/opt/retroarch/share/assets"
    for sub in xmb menu_widgets branding wallpapers pkg; do
        [ -d "$RA_ASSETS_SRC/$sub" ] && sudo cp -a "$RA_ASSETS_SRC/$sub" "$STAGE/opt/retroarch/share/assets/"
    done
    for d in "$STAGE/opt/retroarch/share/assets/xmb"/*; do
        [ -d "$d" ] && sudo ln -sf /usr/share/fonts/truetype/noto/NotoSans-Regular.ttf "$d/font.ttf" || true
    done
fi
sudo ln -sfn /opt/retroarch/info "$STAGE/opt/retroarch/share/info"
sudo chown -R 1000:1000 "$STAGE/opt/retroarch/saves" "$STAGE/opt/retroarch/states" \
    "$STAGE/opt/retroarch/system" "$STAGE/opt/retroarch/config" "$STAGE/opt/retroarch/info" 2>/dev/null || true
sudo chmod -R u+rwX,go+rX,go-w "$STAGE/opt/retroarch/saves" "$STAGE/opt/retroarch/states" \
    "$STAGE/opt/retroarch/system" "$STAGE/opt/retroarch/config" "$STAGE/opt/retroarch/info" 2>/dev/null || true

# Install rgslide-ui binary + native Mesa Panfrost KMS wrapper
sudo install -m 0755 "$UI_BIN" "$STAGE/usr/local/bin/rgslide-ui.bin"
sudo tee "$STAGE/usr/local/bin/rgslide-ui" >/dev/null <<'EOF'
#!/bin/sh
export SDL_VIDEODRIVER=kmsdrm
export SDL_KMSDRM_DEVICE_INDEX=1
export SDL_AUDIODRIVER=alsa
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
exec /usr/local/bin/rgslide-ui.bin "$@"
EOF
sudo chmod 0755 "$STAGE/usr/local/bin/rgslide-ui"

[ -f "$ROOT_DIR/tools/es-sounds/nav.wav" ] && \
    sudo install -m 0644 "$ROOT_DIR/tools/es-sounds/nav.wav" "$STAGE/usr/share/rgslide/sounds/nav.wav"

echo "[build-rootfs] 5/6 installing Stage 2 systemd units, daemons, and console overlay..."
if [ -d "$OUT_MAIN/ra-autoconfig/udev" ]; then
    sudo install -d "$STAGE/usr/share/rgslide/autoconfig"
    sudo cp -a "$OUT_MAIN/ra-autoconfig/udev/"*.cfg "$STAGE/usr/share/rgslide/autoconfig/" 2>/dev/null || true
fi
sudo "$ROOT_DIR/mainline/systemd/install-userdata.sh" "$STAGE"

# Apply device-specific overrides (e.g. RG406H/RG476H autoconfig or display defaults)
if [ -d "$DEV_DIR/overlay" ]; then
    sudo cp -a "$DEV_DIR/overlay/." "$STAGE/"
fi

# Populate console user directories (ES-DE, settings, RetroArch, SDL GameControllerDB)
HDIR="$STAGE/home/console"
sudo install -d "$HDIR/ROMs/settings" "$HDIR/ROMs/ports" \
    "$HDIR/ROMs/nes" "$HDIR/ROMs/snes" "$HDIR/ROMs/gb" "$HDIR/ROMs/gbc" \
    "$HDIR/ROMs/gba" "$HDIR/ROMs/nds" "$HDIR/ROMs/megadrive" "$HDIR/ROMs/psx" \
    "$HDIR/ROMs/psp" "$HDIR/ROMs/n64" "$HDIR/ROMs/dreamcast" "$HDIR/ROMs/arcade" \
    "$HDIR/ES-DE/custom_systems" "$HDIR/ES-DE/settings" \
    "$HDIR/.config/retroarch" "$HDIR/.config/SDL-GameControllerDB"

# Pre-configure ES-DE so it skips the first-run wizard and lands directly on RG Slide Settings
sudo tee "$HDIR/ES-DE/settings/es_settings.xml" >/dev/null <<'XML'
<?xml version="1.0"?>
<string name="ApplicationUpdaterFrequency" value="never" />
<string name="ROMDirectory" value="/home/console/ROMs" />
<string name="StartupSystem" value="settings" />
<bool name="ShowHelpPrompts" value="true" />
<bool name="ScreenSaverControls" value="false" />
XML
sudo cp -a "$STAGE/usr/share/rgslide/settings/"*.sh "$HDIR/ROMs/settings/"
sudo chmod 0755 "$HDIR/ROMs/settings/"*.sh
sudo cp -a "$STAGE/usr/share/rgslide/ports/PortMaster.sh" "$HDIR/ROMs/ports/PortMaster.sh"
sudo chmod 0755 "$HDIR/ROMs/ports/PortMaster.sh"
sudo install -d -o 1000 -g 1000 "$STAGE/opt/tools"
if [ -f "$PORTMASTER_ZIP" ]; then
    sudo unzip -q -o "$PORTMASTER_ZIP" -d "$STAGE/opt/tools"
    sudo cp -f "$STAGE/usr/share/rgslide/ports/gamecontrollerdb.txt" \
        "$STAGE/opt/tools/PortMaster/gamecontrollerdb.txt"
    sudo install -d "$STAGE/opt/tools/PortMaster/mod_Debian GNU"
    sudo cp -f "$STAGE/usr/share/rgslide/ports/mod_Debian GNU/Linux.txt" \
        "$STAGE/opt/tools/PortMaster/mod_Debian GNU/Linux.txt"
    sudo cp -f "$STAGE/usr/share/rgslide/ports/mod_Debian.txt" \
        "$STAGE/opt/tools/PortMaster/mod_Debian.txt"
    sudo chmod +x "$STAGE/opt/tools/PortMaster/pugwash" \
        "$STAGE/opt/tools/PortMaster/PortMaster.sh" \
        "$STAGE/opt/tools/PortMaster/gptokeyb"* \
        "$STAGE/opt/tools/PortMaster/oga_controls" \
        "$STAGE/opt/tools/PortMaster/xdelta3"* \
        "$STAGE/opt/tools/PortMaster/"*.aarch64 \
        "$STAGE/opt/tools/PortMaster/runtimes/"*/*.aarch64 \
        "$STAGE/opt/tools/PortMaster/utils/"*/*.aarch64 2>/dev/null || true
    sudo chown -R 1000:1000 "$STAGE/opt/tools"
fi
if [ -d "$ROOT_DIR/out/roms-libres" ]; then
    sudo cp -a "$ROOT_DIR/out/roms-libres/." "$HDIR/ROMs/"
fi
if [ -d "$STAGE/usr/share/rgslide/gamelists" ]; then
    sudo install -d "$HDIR/ES-DE/gamelists"
    sudo cp -a "$STAGE/usr/share/rgslide/gamelists/." "$HDIR/ES-DE/gamelists/"
fi
sudo cp -a "$STAGE/usr/share/rgslide/ports/gamecontrollerdb.txt" \
    "$HDIR/.config/SDL-GameControllerDB/gamecontrollerdb.txt"
sudo chmod 0644 "$HDIR/.config/SDL-GameControllerDB/gamecontrollerdb.txt"
if [ -d "$STAGE/opt/es-de/share/es-de/resources/controllers" ]; then
    sudo cp -a "$STAGE/usr/share/rgslide/ports/gamecontrollerdb.txt" \
        "$STAGE/opt/es-de/share/es-de/resources/controllers/es_controller_mappings.cfg"
fi
[ -d "$STAGE/opt/retroarch/share/assets" ] && \
    sudo ln -sfn /opt/retroarch/share/assets "$HDIR/.config/retroarch/assets"
sudo ln -sfn /opt/retroarch/config "$HDIR/.config/retroarch/config"
sudo ln -sfn /home/console/ROMs "$HDIR/roms"
sudo ln -sfn /home/console/ROMs "$STAGE/roms"

sudo tee "$HDIR/ES-DE/custom_systems/es_find_rules.xml" >/dev/null <<'XML'
<?xml version="1.0"?>
<ruleList>
    <emulator name="RETROARCH">
        <rule type="staticpath">
            <entry>/usr/local/bin/rgslide-mainline-retroarch</entry>
            <entry>/usr/local/bin/rgslide-esde-retroarch</entry>
        </rule>
        <rule type="systempath">
            <entry>retroarch</entry>
        </rule>
    </emulator>
    <core name="RETROARCH">
        <rule type="corepath">
            <entry>/opt/retroarch/lib/libretro</entry>
            <entry>/usr/lib/aarch64-linux-gnu/libretro</entry>
            <entry>~/.config/retroarch/cores</entry>
        </rule>
    </core>
</ruleList>
XML

sudo tee "$HDIR/ES-DE/custom_systems/es_systems.xml" >/dev/null <<'XML'
<?xml version="1.0"?>
<systemList>
    <system>
        <name>settings</name>
        <fullname>RG Slide Settings</fullname>
        <path>%ROMPATH%/settings</path>
        <extension>.sh .SH</extension>
        <command>/bin/sh %ROM%</command>
        <platform>pc</platform>
        <theme>tools</theme>
    </system>
    <system>
        <name>ports</name>
        <fullname>Ports</fullname>
        <path>%ROMPATH%/ports</path>
        <extension>.sh .SH</extension>
        <command>/usr/local/bin/rgslide-mainline-port-launch %ROM%</command>
        <platform>pc</platform>
        <theme>ports</theme>
    </system>
</systemList>
XML

sudo chown -R 1000:1000 "$HDIR/ROMs" "$HDIR/ES-DE" "$HDIR/.config" \
    "$STAGE/opt/retroarch/config" "$STAGE/opt/retroarch/saves" \
    "$STAGE/opt/retroarch/states" "$STAGE/opt/retroarch/system" 2>/dev/null || true

# Default wpa_supplicant config for wlan0
sudo install -d -m 0755 "$STAGE/etc/wpa_supplicant"
sudo tee "$STAGE/etc/wpa_supplicant/wpa_supplicant-nl80211-wlan0.conf" >/dev/null <<'EOF'
ctrl_interface=DIR=/run/wpa_supplicant GROUP=sudo
update_config=1
EOF
sudo chmod 0600 "$STAGE/etc/wpa_supplicant/wpa_supplicant-nl80211-wlan0.conf"

# Ensure system directories are root-owned and zero Stage 1 paths exist
sudo chown -R 0:0 "$STAGE/lib/modules/$KREL" "$STAGE/usr/local" "$STAGE/usr/share/rgslide" \
    "$STAGE/etc/bluetooth" "$STAGE/etc/udev" "$STAGE/etc/systemd" \
    "$STAGE/usr/sbin/mount.squashfs" \
    "$STAGE/etc/asound.conf" "$STAGE/etc/default/rgslide-display" \
    "$STAGE/etc/rgslide-fan.conf" "$STAGE/etc/retroarch.cfg" \
    "$STAGE/etc/rgslide-mainline-retroarch.cfg" 2>/dev/null || true

if [ -e "$STAGE/opt/android" ] || [ -e "$STAGE/opt/hybris" ]; then
    echo "[build-rootfs] ERROR: Stage 1 /opt/android or /opt/hybris found in Stage 2 stage!" >&2
    exit 1
fi

echo "[build-rootfs] 6/6 creating ext4 image $IMG ($SIZE)..."
rm -f "$IMG"
truncate -s "$SIZE" "$IMG"
sudo mkfs.ext4 -q -F -L rgslide-root -d "$STAGE" "$IMG"
sudo chown "$(id -u):$(id -g)" "$IMG"
ls -lh "$IMG"
echo "[build-rootfs] DONE: $IMG"
