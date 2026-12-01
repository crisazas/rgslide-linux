#!/usr/bin/env bash
# Assemble a clean, standalone Linux 6.18 LTS Debian 13 (Trixie) arm64 rootfs
# image (zero libhybris, zero /opt/android, zero Stage 1 5.4.233 blobs).
#
# Reuses a cached base Debian rootfs in out/mainline/base-rootfs so repeated
# rebuilds after kernel/module/daemon/menu edits finish in seconds.
#
# Usage:
#   ./mainline/scripts/build-rootfs-debian.sh [output.ext4]
#   DEVICE=rgslide SIZE=2600M ./mainline/scripts/build-rootfs-debian.sh
#   REBUILD_BASE=1 ./mainline/scripts/build-rootfs-debian.sh

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
SCRIPTS_DIR="$ROOT_DIR/mainline/scripts"
OUT_MAIN="$ROOT_DIR/out/mainline"
DEVICE="${DEVICE:-rgslide}"
KV="${KV:-6.18.60}"
KREL="${KREL:-${KV}-rgslide-m0}"
IMG="${1:-$OUT_MAIN/rootfs-mainline-${DEVICE}.ext4}"
SIZE="${SIZE:-4096M}"
MIRROR="${MIRROR:-https://deb.debian.org/debian}"

BASE_DIR="${BASE_DIR:-$OUT_MAIN/base-rootfs}"

MAINLINE_PKGS="systemd systemd-sysv init systemd-resolved systemd-timesyncd \
  openssh-server wpasupplicant iw rfkill bluez alsa-utils kmod udev dbus \
  usbutils pciutils iproute2 iputils-ping ca-certificates locales sudo \
  vim-tiny htop curl unzip zip xmlstarlet e2fsprogs python3 python3-requests \
  python3-pil libegl1 libgles2 libgl1-mesa-dri libgbm1 libdrm2 mesa-utils \
  kmscube libsdl2-2.0-0 libsdl2-mixer-2.0-0 libsdl2-image-2.0-0 \
  libsdl2-ttf-2.0-0 libsdl2-net-2.0-0 libsdl2-gfx-1.0-0 libopenal1 \
  libvorbisfile3 libmodplug1 libopusfile0 libtheora0 fonts-noto-core \
  fonts-dejavu-core libinih1 libavcodec61 libavfilter10 libavformat61 \
  libavutil59 libfreetype6 libharfbuzz0b libicu76 retroarch squashfuse fuse3 \
  weston xwayland labwc wlr-randr"

# Fail fast if required local kernel/module/UI artifacts are missing
DEVICE="$DEVICE" KV="$KV" KREL="$KREL" \
    "$SCRIPTS_DIR/install-hardware-overlay.sh" --check-artifacts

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
        echo "[build-rootfs-debian] ERROR: /usr/bin/qemu-aarch64-static not found." >&2
        echo "Please install qemu-user-static on the host (e.g. sudo apt-get install qemu-user-static)." >&2
        exit 1
    fi
    if [ ! -x "$BASE_DIR/usr/bin/dpkg" ] && [ -z "${SEED_ROOTFS:-}" ] && ! command -v debootstrap >/dev/null 2>&1; then
        echo "[build-rootfs-debian] ERROR: debootstrap command not found." >&2
        echo "Please install debootstrap on the host (e.g. sudo apt-get install debootstrap)." >&2
        exit 1
    fi
    trap umnt_base EXIT
    if [ "${REBUILD_BASE:-0}" = "1" ]; then
        sudo rm -rf "$BASE_DIR"
    fi
    if [ ! -x "$BASE_DIR/usr/bin/dpkg" ]; then
        if [ -n "${SEED_ROOTFS:-}" ] && [ -x "$SEED_ROOTFS/usr/bin/dpkg" ] && [ "${REBUILD_BASE:-0}" != "1" ]; then
            echo "[build-rootfs-debian] seeding $BASE_DIR from $SEED_ROOTFS..."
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
            echo "[build-rootfs-debian] bootstrapping fresh Debian 13 (Trixie) arm64 into $BASE_DIR..."
            sudo rm -rf "$BASE_DIR"
            sudo debootstrap --arch=arm64 --variant=minbase --include=systemd-sysv,init \
                trixie "$BASE_DIR" "$MIRROR"
        fi
    fi

    echo "[build-rootfs-debian] ensuring native Mesa Panfrost, SDL2, ALSA, RetroArch, Wi-Fi & BT packages..."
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

echo "[build-rootfs-debian] 1/3 copying cached Debian 13 base rootfs..."
sudo cp -a "$BASE_DIR/." "$STAGE/"

echo "[build-rootfs-debian] 2/3 applying shared Stage 2 hardware overlay..."
DEVICE="$DEVICE" KV="$KV" KREL="$KREL" WPA_GROUP="sudo" SDL_AUDIODRIVER="alsa" \
    "$SCRIPTS_DIR/install-hardware-overlay.sh" "$STAGE"

echo "[build-rootfs-debian] 3/3 creating ext4 image $IMG ($SIZE)..."
rm -f "$IMG"
truncate -s "$SIZE" "$IMG"
sudo mkfs.ext4 -q -F -L rgslide-root -d "$STAGE" "$IMG"
sudo chown "$(id -u):$(id -g)" "$IMG"
ls -lh "$IMG"
echo "[build-rootfs-debian] DONE: $IMG"
