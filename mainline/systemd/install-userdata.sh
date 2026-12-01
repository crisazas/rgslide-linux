#!/usr/bin/env bash
# Install all Stage 2 (Linux 6.18 LTS) systemd units, daemons, control helpers,
# and console UI overlay into either:
#   1) A local rootfs directory (e.g. ./mainline/systemd/install-userdata.sh /mnt/rootfs)
#   2) A live console over SSH   (e.g. ./mainline/systemd/install-userdata.sh --ssh console@10.55.0.2)
#
# Stage 1 units (if present on a shared userdata) are guarded with
# ConditionKernelVersion=<6.0 via stage1-only.conf drop-ins.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
MAINLINE_DIR="$(cd "$HERE/.." && pwd)"
OVERLAY_DIR="$MAINLINE_DIR/overlay"

STAGE1_UNITS=(
    esde audiod cm4 ch imu sleep dp mdev input hotkeyd es brightness
    fan fgu gpu sensorhub audio bt wifi wpa android vpu bootmenu
)

install_into_dir() {
    local ROOT="$1"
    local SBIN="$ROOT/usr/local/sbin"
    local BIN="$ROOT/usr/local/bin"
    local SYS="$ROOT/etc/systemd/system"
    local WANTS="$SYS/multi-user.target.wants"
    local NET="$ROOT/etc/systemd/network"

    install -d "$SBIN" "$BIN" "$SYS" "$WANTS" "$NET" "$ROOT/etc" \
        "$SYS/bluetooth.service.d" \
        "$SYS/sysinit.target.wants" \
        "$SYS/timers.target.wants" \
        "$ROOT/usr/share/rgslide/ui" \
        "$ROOT/usr/share/rgslide/settings" \
        "$ROOT/usr/share/rgslide/lang" \
        "$ROOT/usr/share/rgslide/autoconfig" \
        "$ROOT/usr/share/rgslide/ports"

    # Stage 2 sbin daemons & controllers
    for f in \
        rgslide-mainline-audio \
        rgslide-mainline-audiod \
        rgslide-mainline-brightness \
        rgslide-mainline-bt \
        rgslide-mainline-fan \
        rgslide-mainline-hotkeyd \
        rgslide-mainline-imu \
        rgslide-mainline-power \
        rgslide-mainline-refresh \
        rgslide-mainline-sleepd \
        rgslide-mainline-usb \
        rgslide-mainline-volume; do
        install -m 0755 "$HERE/$f" "$SBIN/$f"
    done

    # Stage 2 bin wrappers
    for f in rgslide-mainline-session rgslide-mainline-esde rgslide-mainline-retroarch; do
        install -m 0755 "$HERE/$f" "$BIN/$f"
    done
    install -m 0644 "$HERE/rgslide-mainline-retroarch.cfg" "$ROOT/etc/rgslide-mainline-retroarch.cfg"

    # Preserve PipeWire audio bridge when deploying onto a PipeWire rootfs (Arch ARM)
    local HAS_PIPEWIRE=0
    if [ -x "$ROOT/usr/bin/pipewire" ] || grep -q 'type pipewire' "$ROOT/etc/asound.conf" 2>/dev/null; then
        HAS_PIPEWIRE=1
    fi

    # Stage 2 systemd units
    for u in \
        rgslide-mainline-modules.service \
        rgslide-mainline-wpa.service \
        rgslide-mainline-bt.service \
        rgslide-mainline-audio.service \
        rgslide-mainline-audiod.service \
        rgslide-mainline-brightness.service \
        rgslide-mainline-fan.service \
        rgslide-mainline-hotkeyd.service \
        rgslide-mainline-imu.service \
        rgslide-mainline-sleep.service \
        rgslide-mainline-esde.service \
        rgslide-resize.service; do
        if [ "$u" = "rgslide-mainline-audiod.service" ] && [ "$HAS_PIPEWIRE" = "1" ]; then
            rm -f "$WANTS/$u"
            ln -sfn /dev/null "$SYS/$u"
            continue
        fi
        install -m 0644 "$HERE/$u" "$SYS/$u"
        ln -sf "/etc/systemd/system/$u" "$WANTS/$u"
    done

    # Wall-clock persistence (restores clock offline on boot; saves every 5 min + shutdown)
    install -m 0644 "$HERE/rgslide-clock.service" "$SYS/rgslide-clock.service"
    install -m 0644 "$HERE/rgslide-clock-save.service" "$SYS/rgslide-clock-save.service"
    install -m 0644 "$HERE/rgslide-clock-save.timer" "$SYS/rgslide-clock-save.timer"
    ln -sf "/etc/systemd/system/rgslide-clock.service" "$SYS/sysinit.target.wants/rgslide-clock.service"
    ln -sf "/etc/systemd/system/rgslide-clock-save.timer" "$SYS/timers.target.wants/rgslide-clock-save.timer"

    # Mask kernel deep-sleep/hibernate targets (instant standby is handled by rgslide-mainline-sleepd)
    # and binfmt_misc (kernel 6.18 does not enable CONFIG_BINFMT_MISC).
    for unit in \
        sleep.target suspend.target hibernate.target hybrid-sleep.target \
        systemd-suspend.service systemd-hibernate.service \
        systemd-hybrid-sleep.service systemd-suspend-then-hibernate.service \
        proc-sys-fs-binfmt_misc.mount systemd-binfmt.service; do
        ln -sfn /dev/null "$SYS/$unit"
    done

    # Default symlinks for rgslide-ctl on pure Stage 2 images (without Stage 1 scripts)
    for helper in brightness volume fan; do
        if [ ! -e "$SBIN/rgslide-$helper" ]; then
            ln -sf "/usr/local/sbin/rgslide-mainline-$helper" "$SBIN/rgslide-$helper"
        fi
    done

    # Bluetooth drop-in (start only when hci0 is present, independent of Stage 1)
    cat > "$SYS/bluetooth.service.d/rgslide.conf" <<'EOF'
[Unit]
ConditionPathExists=/sys/class/bluetooth/hci0
EOF

    # Disable Debian's default D-Bus wpa_supplicant.service so it does not fight
    # rgslide-mainline-wpa.service over wlan0 (cycling MARLIN_WIFI while BT is active).
    rm -f "$WANTS/wpa_supplicant.service" "$SYS/dbus-fi.w1.wpa_supplicant1.service"

    # USB gadget network & Wi-Fi DHCP
    install -m 0644 "$HERE/20-usb0.network" "$NET/20-usb0.network"

    # Console UI overlay (rgslide-ctl, ctl.py, PortMaster, menus, settings launchers, translations, autoconfig)
    if [ -d "$OVERLAY_DIR" ]; then
        # Use tar --keep-directory-symlink so distro layouts where /usr/sbin -> bin (e.g. Arch)
        # merge cleanly instead of failing on directory-over-symlink copies.
        tar -C "$OVERLAY_DIR" --exclude='__pycache__' \
            $( [ "$HAS_PIPEWIRE" = "1" ] && printf '%s' '--exclude=./etc/asound.conf' ) \
            -cf - . \
            | tar -C "$ROOT" --keep-directory-symlink --no-overwrite-dir --no-same-owner -xpf -
        chmod 0755 "$ROOT/etc/bluetooth" 2>/dev/null || true
        chmod 0755 "$BIN/rgslide-ctl" "$BIN/rgslide-bt-pair" "$BIN/rgslide-esde-retroarch" \
            "$BIN/rgslide-mainline-port-launch" "$BIN/rgslide-mainline-westonwrap.sh" \
            "$BIN/rgslide-droidloom" "$BIN/rgslide-wayland-shell" \
            "$BIN/rgslide-wayland-phase1" \
            "$SBIN/rgslide-resize" \
            "$SBIN/rgslide-rumble" "$SBIN/rgslide-clock" \
            "$ROOT/usr/sbin/mount.squashfs" \
            "$ROOT/usr/local/lib/rgslide/ctl.py" \
            "$ROOT/usr/local/lib/rgslide/hotkey-launch.py" \
            "$ROOT/usr/local/lib/rgslide/droidloom-splash.py" \
            "$ROOT/usr/share/rgslide/ports/PortMaster.sh" 2>/dev/null || true
        chmod 0644 "$ROOT/etc/pam.d/rgslide-session" 2>/dev/null || true
        ln -sf /usr/local/bin/rgslide-esde-retroarch "$BIN/retroarch"
    fi

    # Stage 1 isolation drop-ins (safe no-op on clean Stage 2 images)
    for s in "${STAGE1_UNITS[@]}"; do
        install -d "$SYS/rgslide-$s.service.d"
        install -m 0644 "$HERE/stage1-only.conf" "$SYS/rgslide-$s.service.d/stage1-only.conf"
    done

    echo "[install-userdata] installed Stage 2 mainline stack into $ROOT"
}

case "${1:-}" in
    ""|-h|--help)
        echo "Usage:"
        echo "  $0 <rootfs-dir>             Install directly into a mounted rootfs directory"
        echo "  $0 --ssh <user@host>        Stage and install onto a live RG Slide over SSH"
        exit 0
        ;;
    --ssh)
        TARGET="${2:?missing user@host}"
        STAGE="$(mktemp -d)"
        trap 'rm -rf "$STAGE"' EXIT
        install_into_dir "$STAGE"
        tar -C "$STAGE" --owner=0 --group=0 -cf - . | ssh "$TARGET" 'sudo tar --keep-directory-symlink --no-overwrite-dir -C / -xf - && sudo systemctl daemon-reload'
        echo "[install-userdata] deployed to $TARGET and reloaded systemd"
        ;;
    *)
        [ -d "$1" ] || { echo "Error: directory not found: $1" >&2; exit 1; }
        install_into_dir "$1"
        ;;
esac
