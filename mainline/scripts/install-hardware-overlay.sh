#!/usr/bin/env bash
# Distro-agnostic Stage 2 hardware, firmware, systemd, and console UI overlay
# installer for Anbernic Unisoc T820 (Linux 6.18 LTS) rootfs trees.
#
# Injects the shared RG Slide hardware stack into any staged arm64 rootfs
# (Debian, Arch Linux ARM, etc.) without touching distro package management.
#
# Usage:
#   ./mainline/scripts/install-hardware-overlay.sh --check-artifacts
#   ./mainline/scripts/install-hardware-overlay.sh <rootfs-stage-dir>
#
# Optional env overrides:
#   DEVICE=rgslide KV=6.18.60 KREL=6.18.60-rgslide-m0
#   WPA_GROUP=sudo (use wheel on Arch)
#   SDL_AUDIODRIVER=alsa
#   CONSOLE_USER=console CONSOLE_UID=1000 CONSOLE_GID=1000

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
OUT_MAIN="$ROOT_DIR/out/mainline"
DEVICE="${DEVICE:-rgslide}"
DEV_DIR="$ROOT_DIR/devices/$DEVICE"
KV="${KV:-6.18.60}"
KREL="${KREL:-${KV}-rgslide-m0}"

MOD_SRC="${MOD_SRC:-$OUT_MAIN/modules/$KREL/extra}"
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

UI_BIN="${UI_BIN:-$ROOT_DIR/out/rgslide-ui.lang}"
[ -x "$UI_BIN" ] || UI_BIN="$ROOT_DIR/out/rgslide-ui"
OSD_BIN="${OSD_BIN:-$ROOT_DIR/out/rgslide-osd}"
PANEL_BIN="${PANEL_BIN:-$ROOT_DIR/out/rgslide-panel}"
FOCUS_BIN="${FOCUS_BIN:-$ROOT_DIR/out/rgslide-wl-focus}"

ensure_wayland_ui_bins() {
    local stage_sysroot="${1:-}"
    if [ -x "$ROOT_DIR/tools/rgslide-ui/build.sh" ]; then
        SYSROOT="$stage_sysroot" OUT_DIR="$ROOT_DIR/out" \
            "$ROOT_DIR/tools/rgslide-ui/build.sh" --wayland
    fi
}

CONSOLE_USER="${CONSOLE_USER:-console}"
WPA_GROUP="${WPA_GROUP:-sudo}"
SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}"
INSTALL_ESDE="${INSTALL_ESDE:-1}"
INSTALL_RETROARCH_STAGE="${INSTALL_RETROARCH_STAGE:-1}"

check_artifacts() {
    ensure_wayland_ui_bins "${1:-}"
    local reqs=(
        "$MOD_SRC/panfrost.ko"
        "$MOD_SRC/sprd-drm.ko"
        "$MOD_SRC/rgslide_joypad.ko"
        "$MOD_SRC/wcn_bsp.ko"
        "$MOD_SRC/sprd_wlan_combo.ko"
        "$MOD_SRC/sprdbt_tty.ko"
        "$UI_BIN"
        "$OSD_BIN"
        "$PANEL_BIN"
        "$FOCUS_BIN"
    )
    if [ "$INSTALL_ESDE" = "1" ]; then
        reqs+=("$ESDE_SRC/bin/es-de")
    fi
    for req in "${reqs[@]}"; do
        [ -e "$req" ] || { echo "[hardware-overlay] ERROR: missing required artifact: $req" >&2; exit 1; }
    done
}

case "${1:-}" in
    ""|-h|--help)
        echo "Usage:"
        echo "  $0 --check-artifacts           Verify required local kernel/app artifacts"
        echo "  $0 <rootfs-stage-dir>          Install shared Stage 2 hardware stack into stage dir"
        exit 0
        ;;
    --check-artifacts)
        check_artifacts
        exit 0
        ;;
esac

STAGE="$1"
[ -d "$STAGE" ] || { echo "[hardware-overlay] ERROR: stage directory not found: $STAGE" >&2; exit 1; }

check_artifacts "$STAGE"

# Resolve console UID/GID from the target rootfs /etc/passwd when not overridden
if [ -z "${CONSOLE_UID:-}" ] || [ -z "${CONSOLE_GID:-}" ]; then
    if [ -r "$STAGE/etc/passwd" ] && grep -q "^${CONSOLE_USER}:" "$STAGE/etc/passwd"; then
        PASSWD_ENTRY="$(grep "^${CONSOLE_USER}:" "$STAGE/etc/passwd" | head -n1)"
        CONSOLE_UID="${CONSOLE_UID:-$(echo "$PASSWD_ENTRY" | cut -d: -f3)}"
        CONSOLE_GID="${CONSOLE_GID:-$(echo "$PASSWD_ENTRY" | cut -d: -f4)}"
    else
        CONSOLE_UID="${CONSOLE_UID:-1000}"
        CONSOLE_GID="${CONSOLE_GID:-1000}"
    fi
fi

# Resolve /lib/modules safely when /lib is a symlink to usr/lib (Debian usrmerge & Arch)
if [ -L "$STAGE/lib" ]; then
    MOD_BASE="$STAGE/usr/lib/modules/$KREL"
else
    MOD_BASE="$STAGE/lib/modules/$KREL"
fi

echo "[hardware-overlay] 1/4 installing Linux $KREL Stage 2 modules (explicit insmod order, no udev modalias race)..."
sudo install -d "$MOD_BASE/extra"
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
    [ -f "$MOD_SRC/$m" ] && sudo install -m 0644 "$MOD_SRC/$m" "$MOD_BASE/extra/$m"
done
if [ -f "$OUT_MAIN/panfrost-stripped.ko" ] && [ "$OUT_MAIN/panfrost-stripped.ko" -nt "$MOD_BASE/extra/panfrost.ko" ]; then
    sudo install -m 0644 "$OUT_MAIN/panfrost-stripped.ko" "$MOD_BASE/extra/panfrost.ko"
fi
# Do NOT run depmod -a: Stage 2 services load modules in strict dependency order
# with required module parameters (e.g. audio_mem ddr32_base, snd-soc-sprd-card dummy_on_defer=1).
# Generating modules.alias would let systemd-udevd race-autoload them with wrong params.
sudo rm -f "$MOD_BASE"/modules.*

echo "[hardware-overlay] 2/4 installing Marlin3 firmware and rgslide-bt-init..."
if [ -d "$WIFI_FW_DIR" ]; then
    sudo install -d "$STAGE/usr/lib/firmware"
    sudo cp -a "$WIFI_FW_DIR/." "$STAGE/usr/lib/firmware/"
    sudo cp -a "$WIFI_FW_DIR/sprd/"*.ini "$STAGE/usr/lib/firmware/" 2>/dev/null || true
fi
if [ -x "$BT_INIT_BIN" ]; then
    sudo install -d "$STAGE/usr/local/sbin"
    sudo install -m 0755 "$BT_INIT_BIN" "$STAGE/usr/local/sbin/rgslide-bt-init"
fi

echo "[hardware-overlay] 3/4 installing native ES-DE, RetroArch cores/assets, and rgslide-ui..."
sudo install -d "$STAGE/opt" "$STAGE/usr/local/bin" "$STAGE/usr/share/rgslide/sounds"
if [ "$INSTALL_ESDE" = "1" ] && [ -d "$ESDE_SRC" ]; then
    sudo cp -a "$ESDE_SRC" "$STAGE/opt/es-de"
fi

if [ "$INSTALL_RETROARCH_STAGE" = "1" ] && [ -d "$RA_STAGE_SRC" ]; then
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

# Detect system sans-serif font path inside the target rootfs (Debian vs Arch)
XMB_FONT="/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf"
for cand in \
    /usr/share/fonts/truetype/noto/NotoSans-Regular.ttf \
    /usr/share/fonts/noto/NotoSans-Regular.ttf \
    /usr/share/fonts/TTF/DejaVuSans.ttf \
    /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf; do
    if [ -f "$STAGE$cand" ]; then
        XMB_FONT="$cand"
        break
    fi
done

if [ -d "$RA_ASSETS_SRC" ]; then
    sudo install -d "$STAGE/opt/retroarch/share/assets"
    for sub in xmb menu_widgets branding wallpapers pkg; do
        [ -d "$RA_ASSETS_SRC/$sub" ] && sudo cp -a "$RA_ASSETS_SRC/$sub" "$STAGE/opt/retroarch/share/assets/"
    done
    for d in "$STAGE/opt/retroarch/share/assets/xmb"/*; do
        [ -d "$d" ] && sudo ln -sf "$XMB_FONT" "$d/font.ttf" || true
    done
fi
sudo ln -sfn /opt/retroarch/info "$STAGE/opt/retroarch/share/info"
sudo chown -R "${CONSOLE_UID}:${CONSOLE_GID}" "$STAGE/opt/retroarch/saves" "$STAGE/opt/retroarch/states" \
    "$STAGE/opt/retroarch/system" "$STAGE/opt/retroarch/config" "$STAGE/opt/retroarch/info" 2>/dev/null || true
sudo chmod -R u+rwX,go+rX,go-w "$STAGE/opt/retroarch/saves" "$STAGE/opt/retroarch/states" \
    "$STAGE/opt/retroarch/system" "$STAGE/opt/retroarch/config" "$STAGE/opt/retroarch/info" 2>/dev/null || true

# Install rgslide-ui binary + Wayland layer-shell panel/OSD + KMS fallback wrapper
sudo install -m 0755 "$UI_BIN" "$STAGE/usr/local/bin/rgslide-ui.bin"
if [ -x "$OSD_BIN" ]; then
    sudo install -m 0755 "$OSD_BIN" "$STAGE/usr/local/bin/rgslide-osd"
fi
if [ -x "$PANEL_BIN" ]; then
    sudo install -m 0755 "$PANEL_BIN" "$STAGE/usr/local/bin/rgslide-panel"
fi
if [ -x "$FOCUS_BIN" ]; then
    sudo install -m 0755 "$FOCUS_BIN" "$STAGE/usr/local/bin/rgslide-wl-focus"
fi
sudo tee "$STAGE/usr/local/bin/rgslide-ui" >/dev/null <<EOF
#!/bin/sh
[ -f /etc/default/rgslide-audio ] && . /etc/default/rgslide-audio
export SDL_AUDIODRIVER="\${SDL_AUDIODRIVER:-${SDL_AUDIODRIVER}}"
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
if [ -z "\${WAYLAND_DISPLAY:-}" ] && [ -r /run/rgslide/wayland.env ] && pgrep -x labwc >/dev/null 2>&1; then
    . /run/rgslide/wayland.env
    export WAYLAND_DISPLAY XDG_RUNTIME_DIR XDG_CURRENT_DESKTOP
fi
if [ -n "\${WAYLAND_DISPLAY:-}" ]; then
    if [ -x /usr/local/bin/rgslide-panel ] && [ "\${RGSLIDE_UI_LEGACY:-0}" != "1" ]; then
        exec /usr/local/bin/rgslide-panel "\$@"
    fi
    export SDL_VIDEODRIVER=wayland
    export SDL_VIDEO_WAYLAND_ALLOW_LIBDECOR=0
    unset SDL_KMSDRM_DEVICE_INDEX
else
    export SDL_VIDEODRIVER=kmsdrm
    export SDL_KMSDRM_DEVICE_INDEX=1
    [ -d /opt/es-de/lib/sdl2 ] && export LD_LIBRARY_PATH="/opt/es-de/lib/sdl2\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
fi
exec /usr/local/bin/rgslide-ui.bin "\$@"
EOF
sudo chmod 0755 "$STAGE/usr/local/bin/rgslide-ui"

[ -f "$ROOT_DIR/tools/es-sounds/nav.wav" ] && \
    sudo install -m 0644 "$ROOT_DIR/tools/es-sounds/nav.wav" "$STAGE/usr/share/rgslide/sounds/nav.wav"

echo "[hardware-overlay] 4/4 installing Stage 2 systemd units, daemons, and console overlay..."
if [ -d "$OUT_MAIN/ra-autoconfig/udev" ]; then
    sudo install -d "$STAGE/usr/share/rgslide/autoconfig"
    sudo cp -a "$OUT_MAIN/ra-autoconfig/udev/"*.cfg "$STAGE/usr/share/rgslide/autoconfig/" 2>/dev/null || true
fi
sudo "$ROOT_DIR/mainline/systemd/install-userdata.sh" "$STAGE"

# Apply device-specific overrides (e.g. RG406H/RG476H autoconfig or display defaults)
if [ -d "$DEV_DIR/overlay" ]; then
    tar -C "$DEV_DIR/overlay" --exclude='__pycache__' -cf - . \
        | sudo tar -C "$STAGE" --keep-directory-symlink --no-overwrite-dir --no-same-owner -xpf -
fi

# Populate console user directories (ES-DE, settings, RetroArch, SDL GameControllerDB)
HDIR="$STAGE/home/$CONSOLE_USER"
sudo install -d "$HDIR/ROMs/settings" "$HDIR/ROMs/ports" \
    "$HDIR/ROMs/nes" "$HDIR/ROMs/snes" "$HDIR/ROMs/gb" "$HDIR/ROMs/gbc" \
    "$HDIR/ROMs/gba" "$HDIR/ROMs/nds" "$HDIR/ROMs/megadrive" "$HDIR/ROMs/psx" \
    "$HDIR/ROMs/psp" "$HDIR/ROMs/n64" "$HDIR/ROMs/dreamcast" "$HDIR/ROMs/arcade" \
    "$HDIR/ES-DE/custom_systems" "$HDIR/ES-DE/settings" \
    "$HDIR/.config/retroarch" "$HDIR/.config/SDL-GameControllerDB"

# Pre-configure ES-DE so it skips the first-run wizard and lands directly on RG Slide Settings
sudo tee "$HDIR/ES-DE/settings/es_settings.xml" >/dev/null <<XML
<?xml version="1.0"?>
<string name="ApplicationUpdaterFrequency" value="never" />
<string name="ROMDirectory" value="/home/${CONSOLE_USER}/ROMs" />
<string name="StartupSystem" value="settings" />
<bool name="ShowHelpPrompts" value="true" />
<bool name="ScreenSaverControls" value="false" />
XML
sudo cp -a "$STAGE/usr/share/rgslide/settings/"*.sh "$HDIR/ROMs/settings/"
sudo chmod 0755 "$HDIR/ROMs/settings/"*.sh
sudo cp -a "$STAGE/usr/share/rgslide/ports/PortMaster.sh" "$HDIR/ROMs/ports/PortMaster.sh"
sudo chmod 0755 "$HDIR/ROMs/ports/PortMaster.sh"
sudo install -d -o "$CONSOLE_UID" -g "$CONSOLE_GID" "$STAGE/opt/tools"
if [ -f "$PORTMASTER_ZIP" ]; then
    sudo unzip -q -o "$PORTMASTER_ZIP" -d "$STAGE/opt/tools"
    sudo cp -f "$STAGE/usr/share/rgslide/ports/gamecontrollerdb.txt" \
        "$STAGE/opt/tools/PortMaster/gamecontrollerdb.txt"
    sudo install -d "$STAGE/opt/tools/PortMaster/mod_Debian GNU"
    sudo cp -f "$STAGE/usr/share/rgslide/ports/mod_Debian GNU/Linux.txt" \
        "$STAGE/opt/tools/PortMaster/mod_Debian GNU/Linux.txt"
    sudo cp -f "$STAGE/usr/share/rgslide/ports/mod_Debian.txt" \
        "$STAGE/opt/tools/PortMaster/mod_Debian.txt"
    # Also register Arch Linux / Arch Linux ARM CFW module hooks for PortMaster
    sudo cp -f "$STAGE/usr/share/rgslide/ports/mod_Debian GNU/Linux.txt" \
        "$STAGE/opt/tools/PortMaster/mod_Arch Linux.txt"
    sudo cp -f "$STAGE/usr/share/rgslide/ports/mod_Debian GNU/Linux.txt" \
        "$STAGE/opt/tools/PortMaster/mod_Arch Linux ARM.txt"
    sudo chmod +x "$STAGE/opt/tools/PortMaster/pugwash" \
        "$STAGE/opt/tools/PortMaster/PortMaster.sh" \
        "$STAGE/opt/tools/PortMaster/gptokeyb"* \
        "$STAGE/opt/tools/PortMaster/oga_controls" \
        "$STAGE/opt/tools/PortMaster/xdelta3"* \
        "$STAGE/opt/tools/PortMaster/"*.aarch64 \
        "$STAGE/opt/tools/PortMaster/runtimes/"*/*.aarch64 \
        "$STAGE/opt/tools/PortMaster/utils/"*/*.aarch64 2>/dev/null || true
    sudo chown -R "${CONSOLE_UID}:${CONSOLE_GID}" "$STAGE/opt/tools"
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
sudo ln -sfn "/home/${CONSOLE_USER}/ROMs" "$HDIR/roms"
sudo ln -sfn "/home/${CONSOLE_USER}/ROMs" "$STAGE/roms"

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
            <entry>/usr/lib/libretro</entry>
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
    <system>
        <name>android</name>
        <fullname>Android</fullname>
        <path>%ROMPATH%/android</path>
        <extension>.sh .SH</extension>
        <command>/bin/sh %ROM%</command>
        <platform>android</platform>
        <theme>android</theme>
    </system>
</systemList>
XML

sudo chown -R "${CONSOLE_UID}:${CONSOLE_GID}" "$HDIR/ROMs" "$HDIR/ES-DE" "$HDIR/.config" \
    "$STAGE/opt/retroarch/config" "$STAGE/opt/retroarch/saves" \
    "$STAGE/opt/retroarch/states" "$STAGE/opt/retroarch/system" 2>/dev/null || true

# Default wpa_supplicant config for wlan0
sudo install -d -m 0755 "$STAGE/etc/wpa_supplicant"
sudo tee "$STAGE/etc/wpa_supplicant/wpa_supplicant-nl80211-wlan0.conf" >/dev/null <<EOF
ctrl_interface=DIR=/run/wpa_supplicant GROUP=${WPA_GROUP}
update_config=1
EOF
sudo chmod 0600 "$STAGE/etc/wpa_supplicant/wpa_supplicant-nl80211-wlan0.conf"

# Silence verbose pr_info/pr_warn spam on the 115200-baud ttyS1 serial console
# so post-resume WCN/audio logs do not cause multi-second IRQ-off UART stalls.
sudo mkdir -p "$STAGE/etc/sysctl.d"
sudo tee "$STAGE/etc/sysctl.d/99-rgslide-printk.conf" >/dev/null <<'EOF'
# Keep dmesg ring buffer intact while silencing ttyS1 serial console below KERN_ERR.
kernel.printk = 3 4 1 3
EOF

# Ensure system directories are root-owned and zero Stage 1 paths exist
sudo chown -R 0:0 "$MOD_BASE" "$STAGE/usr/local" "$STAGE/usr/share/rgslide" \
    "$STAGE/etc/bluetooth" "$STAGE/etc/udev" "$STAGE/etc/systemd" \
    "$STAGE/etc/sysctl.d/99-rgslide-printk.conf" \
    "$STAGE/etc/pam.d/rgslide-session" \
    "$STAGE/etc/asound.conf" "$STAGE/etc/default/rgslide-display" \
    "$STAGE/etc/rgslide-fan.conf" "$STAGE/etc/retroarch.cfg" \
    "$STAGE/etc/rgslide-mainline-retroarch.cfg" 2>/dev/null || true
if [ -f "$STAGE/usr/sbin/mount.squashfs" ]; then
    sudo chown 0:0 "$STAGE/usr/sbin/mount.squashfs" 2>/dev/null || true
elif [ -f "$STAGE/usr/bin/mount.squashfs" ]; then
    sudo chown 0:0 "$STAGE/usr/bin/mount.squashfs" 2>/dev/null || true
fi

if [ -e "$STAGE/opt/android" ] || [ -e "$STAGE/opt/hybris" ]; then
    echo "[hardware-overlay] ERROR: Stage 1 /opt/android or /opt/hybris found in Stage 2 stage!" >&2
    exit 1
fi

echo "[hardware-overlay] installed shared Stage 2 hardware layer into $STAGE"
