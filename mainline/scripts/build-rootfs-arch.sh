#!/usr/bin/env bash
# Assemble a clean, standalone Linux 6.18 LTS Arch Linux ARM (aarch64) rootfs
# image (zero libhybris, zero /opt/android, zero Stage 1 5.4.233 blobs).
#
# Reuses a cached Arch Linux ARM base rootfs in out/mainline/base-rootfs-arch
# and injects the exact same shared Stage 2 hardware/firmware/systemd layer used
# by Debian via install-hardware-overlay.sh.
#
# Usage:
#   ./mainline/scripts/build-rootfs-arch.sh [output.ext4]
#   ./mainline/scripts/build-rootfs.sh arch [output.ext4]
#   DEVICE=rgslide SIZE=4096M ./mainline/scripts/build-rootfs-arch.sh
#   WITH_DROIDLOOM=1 ./mainline/scripts/build-rootfs-arch.sh
#   WITH_DROIDLOOM=1 WITH_DROIDLOOM_GAPPS=1 ./mainline/scripts/build-rootfs-arch.sh
#   REBUILD_BASE=1 ./mainline/scripts/build-rootfs-arch.sh

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
SCRIPTS_DIR="$ROOT_DIR/mainline/scripts"
OUT_MAIN="$ROOT_DIR/out/mainline"
DEVICE="${DEVICE:-rgslide}"
KV="${KV:-6.18.60}"
KREL="${KREL:-${KV}-rgslide-m0}"
WITH_DROIDLOOM="${WITH_DROIDLOOM:-0}"
WITH_DROIDLOOM_GAPPS="${WITH_DROIDLOOM_GAPPS:-0}"
if [ "$WITH_DROIDLOOM" = "1" ] && [ "$WITH_DROIDLOOM_GAPPS" = "1" ]; then
    DEFAULT_IMG="$OUT_MAIN/rootfs-mainline-arch-droidloom-gapps-${DEVICE}.ext4"
    DEFAULT_BASE="$OUT_MAIN/base-rootfs-arch-droidloom-gapps"
    SIZE="${SIZE:-8192M}"
elif [ "$WITH_DROIDLOOM" = "1" ]; then
    DEFAULT_IMG="$OUT_MAIN/rootfs-mainline-arch-droidloom-${DEVICE}.ext4"
    DEFAULT_BASE="$OUT_MAIN/base-rootfs-arch-droidloom"
    SIZE="${SIZE:-7168M}"
else
    DEFAULT_IMG="$OUT_MAIN/rootfs-mainline-arch-${DEVICE}.ext4"
    DEFAULT_BASE="$OUT_MAIN/base-rootfs-arch"
    SIZE="${SIZE:-4096M}"
fi
IMG="${1:-$DEFAULT_IMG}"

BASE_DIR="${BASE_DIR:-$DEFAULT_BASE}"
DL_DIR="${DL_DIR:-$OUT_MAIN/downloads}"
ALARM_URL="${ALARM_URL:-http://os.archlinuxarm.org/os/ArchLinuxARM-aarch64-latest.tar.gz}"
ALARM_TARBALL="${ALARM_TARBALL:-$DL_DIR/ArchLinuxARM-aarch64-latest.tar.gz}"
DEBIAN_BASE_DIR="${DEBIAN_BASE_DIR:-$OUT_MAIN/base-rootfs}"

ARCH_PKGS="base systemd systemd-sysvcompat sudo openssh e2fsprogs kmod \
  usbutils pciutils iproute2 iputils ca-certificates vim htop curl unzip zip \
  xmlstarlet which wpa_supplicant iw rfkill bluez bluez-utils alsa-utils \
  alsa-lib pipewire pipewire-audio pipewire-alsa pipewire-pulse wireplumber \
  python python-requests python-pillow mesa mesa-utils libdrm \
  libglvnd glu sdl2-compat sdl2_mixer sdl2_image sdl2_ttf sdl2_net sdl2_gfx \
  openal libvorbis libmodplug opusfile libtheora noto-fonts ttf-dejavu \
  libinih ffmpeg freetype2 harfbuzz icu retroarch squashfuse fuse3 weston \
  xorg-xwayland labwc seatd wlr-randr grim"
DROIDLOOM_PKGS="wayland-utils squeekboard thunar adwaita-icon-theme \
  hicolor-icon-theme python-gobject android-tools droidloom-runtime droidloom-image"
if [ "$WITH_DROIDLOOM_GAPPS" = "1" ]; then
    DROIDLOOM_PKGS="$DROIDLOOM_PKGS droidloom-gapps"
fi

# Fail fast if required local kernel/module/UI artifacts are missing
DEVICE="$DEVICE" KV="$KV" KREL="$KREL" \
    "$SCRIPTS_DIR/install-hardware-overlay.sh" --check-artifacts

mkdir -p "$OUT_MAIN" "$DL_DIR"

# 1. Prepare cached Arch Linux ARM (aarch64) base rootfs
umnt_base() {
    for m in dev sys proc; do
        if mountpoint -q "$BASE_DIR/$m" 2>/dev/null; then
            sudo mount --make-rslave "$BASE_DIR/$m" 2>/dev/null || true
            sudo umount -R "$BASE_DIR/$m" 2>/dev/null || sudo umount -lR "$BASE_DIR/$m" 2>/dev/null || true
        fi
    done
}

NEED_BASE=0
if [ "${REBUILD_BASE:-0}" = "1" ] || [ ! -x "$BASE_DIR/usr/bin/retroarch" ] || \
   [ ! -x "$BASE_DIR/usr/bin/amixer" ] || [ ! -x "$BASE_DIR/usr/lib/systemd/systemd-timesyncd" ] || \
   [ ! -x "$BASE_DIR/usr/bin/xmlstarlet" ] || [ ! -x "$BASE_DIR/usr/bin/zip" ] || \
   [ ! -x "$BASE_DIR/usr/bin/Xwayland" ] || [ ! -x "$BASE_DIR/usr/bin/pipewire" ] || \
   [ ! -x "$BASE_DIR/usr/bin/wireplumber" ]; then
    NEED_BASE=1
fi
if [ "$WITH_DROIDLOOM" = "1" ] && { [ ! -x "$BASE_DIR/usr/bin/droidloomd" ] || [ ! -x "$BASE_DIR/usr/bin/labwc" ] || [ ! -x "$BASE_DIR/usr/bin/squeekboard" ] || [ ! -x "$BASE_DIR/usr/bin/thunar" ]; }; then
    NEED_BASE=1
fi
if [ "$WITH_DROIDLOOM" = "1" ] && [ "$WITH_DROIDLOOM_GAPPS" = "1" ] && ! compgen -G "$BASE_DIR/var/lib/pacman/local/droidloom-gapps-*" >/dev/null 2>&1; then
    NEED_BASE=1
fi

if [ "$NEED_BASE" = "1" ]; then
    if [ ! -x /usr/bin/qemu-aarch64-static ]; then
        echo "[build-rootfs-arch] ERROR: /usr/bin/qemu-aarch64-static not found." >&2
        echo "Please install qemu-user-static on the host (e.g. sudo apt-get install qemu-user-static)." >&2
        exit 1
    fi

    trap umnt_base EXIT
    if [ "${REBUILD_BASE:-0}" = "1" ]; then
        sudo rm -rf "$BASE_DIR"
    fi

    if [ ! -x "$BASE_DIR/usr/bin/pacman" ]; then
        if [ "${REDOWNLOAD_TARBALL:-0}" = "1" ] || [ ! -s "$ALARM_TARBALL" ]; then
            echo "[build-rootfs-arch] downloading Arch Linux ARM aarch64 tarball..."
            rm -f "${ALARM_TARBALL}.part"
            if command -v curl >/dev/null 2>&1; then
                curl -fL --retry 3 --retry-delay 2 -o "${ALARM_TARBALL}.part" "$ALARM_URL"
            elif command -v wget >/dev/null 2>&1; then
                wget -O "${ALARM_TARBALL}.part" "$ALARM_URL"
            else
                echo "[build-rootfs-arch] ERROR: neither curl nor wget is installed on the host." >&2
                exit 1
            fi
            mv -f "${ALARM_TARBALL}.part" "$ALARM_TARBALL"
        fi

        echo "[build-rootfs-arch] extracting $ALARM_TARBALL into $BASE_DIR..."
        sudo rm -rf "$BASE_DIR"
        sudo mkdir -p "$BASE_DIR"
        if command -v bsdtar >/dev/null 2>&1; then
            sudo bsdtar -xpf "$ALARM_TARBALL" -C "$BASE_DIR"
        else
            sudo tar --warning=no-unknown-keyword -xpf "$ALARM_TARBALL" -C "$BASE_DIR"
        fi
    fi

    echo "[build-rootfs-arch] configuring pacman and installing native Mesa Panfrost, SDL2, ALSA, RetroArch, Wi-Fi & BT packages..."
    sudo cp /usr/bin/qemu-aarch64-static "$BASE_DIR/usr/bin/"
    # ALARM ships /etc/resolv.conf as a symlink to systemd-resolved's stub; replace temporarily for chroot DNS
    sudo rm -f "$BASE_DIR/etc/resolv.conf"
    sudo cp /etc/resolv.conf "$BASE_DIR/etc/resolv.conf"
    for m in proc sys dev; do
        mountpoint -q "$BASE_DIR/$m" || sudo mount --rbind "/$m" "$BASE_DIR/$m"
    done

    # Configure pacman for QEMU chroot (DisableSandbox + no CheckSpace) and block stock ALARM kernel packages
    sudo cp -a "$BASE_DIR/etc/pacman.conf" "$BASE_DIR/etc/pacman.conf.orig"
    sudo sed -i 's/^CheckSpace/#CheckSpace/' "$BASE_DIR/etc/pacman.conf"
    if grep -q '^#DisableSandbox' "$BASE_DIR/etc/pacman.conf"; then
        sudo sed -i 's/^#DisableSandbox/DisableSandbox/' "$BASE_DIR/etc/pacman.conf"
    elif ! grep -q '^DisableSandbox' "$BASE_DIR/etc/pacman.conf"; then
        sudo sed -i '/^\[options\]/a DisableSandbox' "$BASE_DIR/etc/pacman.conf"
    fi
    if ! grep -q '^IgnorePkg.*linux-aarch64' "$BASE_DIR/etc/pacman.conf"; then
        sudo sed -i '/^\[options\]/a IgnorePkg = linux-aarch64 linux-aarch64-headers linux-firmware linux-firmware-*' "$BASE_DIR/etc/pacman.conf"
    fi

    EXTRA_CHROOT_PKGS=""
    if [ "$WITH_DROIDLOOM" = "1" ]; then
        sudo install -d "$BASE_DIR/etc/pacman.d"
        sudo tee "$BASE_DIR/etc/pacman.d/droidloom.conf" >/dev/null <<'EOF'
[droidloom]
# Droidloom currently publishes unsigned packages over HTTPS.
SigLevel = Never
Server = https://denialwm.github.io/droidloom/aarch64
CacheServer = https://github.com/denialwm/droidloom/releases/download/packages
EOF
        if ! grep -q 'Include = /etc/pacman.d/droidloom.conf' "$BASE_DIR/etc/pacman.conf"; then
            printf '\nInclude = /etc/pacman.d/droidloom.conf\n' | sudo tee -a "$BASE_DIR/etc/pacman.conf" >/dev/null
        fi
        EXTRA_CHROOT_PKGS="$DROIDLOOM_PKGS"
    fi

    sudo chroot "$BASE_DIR" /usr/bin/env LC_ALL=C sh -eu -c "
        pacman-key --init
        pacman-key --populate archlinuxarm
        gpgconf --homedir /etc/pacman.d/gnupg --kill gpg-agent 2>/dev/null || true
        # Drop stock ALARM kernel and split linux-firmware* packages (~1.1 GB of PC/other-SoC blobs).
        # RG Slide boots mainline 6.18 from boot_a/boot_b and installs exact Marlin3 firmware via overlay.
        drop_pkgs=\$(pacman -Qq | grep -E '^(linux-aarch64|linux-firmware)' || true)
        if [ -n \"\$drop_pkgs\" ]; then
            pacman -Rdd --noconfirm \$drop_pkgs || true
        fi
        pacman -Syu --noconfirm
        pacman -S --noconfirm --needed $ARCH_PKGS $EXTRA_CHROOT_PKGS
        rm -rf /var/cache/pacman/pkg/*
    "

    # Restore clean pacman.conf for native ARM64 runtime while keeping kernel/firmware IgnorePkg
    # and DisableSandbox (mainline 6.18 rgslide-m0 kernel supports Landlock, but DisableSandbox
    # keeps QEMU/live pacman updates reliable).
    sudo mv -f "$BASE_DIR/etc/pacman.conf.orig" "$BASE_DIR/etc/pacman.conf"
    if grep -q '^#DisableSandbox' "$BASE_DIR/etc/pacman.conf"; then
        sudo sed -i 's/^#DisableSandbox/DisableSandbox/' "$BASE_DIR/etc/pacman.conf"
    elif ! grep -q '^DisableSandbox' "$BASE_DIR/etc/pacman.conf"; then
        sudo sed -i '/^\[options\]/a DisableSandbox' "$BASE_DIR/etc/pacman.conf"
    fi
    if ! grep -q '^IgnorePkg.*linux-aarch64' "$BASE_DIR/etc/pacman.conf"; then
        sudo sed -i '/^\[options\]/a IgnorePkg = linux-aarch64 linux-aarch64-headers linux-firmware linux-firmware-*' "$BASE_DIR/etc/pacman.conf"
    fi
    if [ "$WITH_DROIDLOOM" = "1" ] && ! grep -q 'Include = /etc/pacman.d/droidloom.conf' "$BASE_DIR/etc/pacman.conf"; then
        printf '\nInclude = /etc/pacman.d/droidloom.conf\n' | sudo tee -a "$BASE_DIR/etc/pacman.conf" >/dev/null
    fi

    # Locale, console user (UID 1000), root credentials, SSH host keys, and base systemd units
    sudo sed -i 's/^# *en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' "$BASE_DIR/etc/locale.gen"
    printf 'LANG=en_US.UTF-8\n' | sudo tee "$BASE_DIR/etc/locale.conf" >/dev/null
    sudo chroot "$BASE_DIR" /usr/bin/env LC_ALL=C sh -eu -c '
        locale-gen >/dev/null 2>&1 || true
        if id alarm >/dev/null 2>&1 && ! id console >/dev/null 2>&1; then
            userdel -r alarm 2>/dev/null || true
        fi
        if ! id console >/dev/null 2>&1; then
            useradd -m -u 1000 -s /bin/bash -G wheel,audio,video,input,render console
        else
            usermod -aG wheel,audio,video,input,render console 2>/dev/null || true
        fi
        if getent group seat >/dev/null 2>&1; then
            usermod -aG seat console 2>/dev/null || true
        fi
        echo "console:console" | chpasswd
        echo "root:root" | chpasswd
        ssh-keygen -A >/dev/null 2>&1 || true
        systemctl enable systemd-networkd systemd-resolved systemd-timesyncd sshd getty@ttyGS0 >/dev/null 2>&1 || true
        if [ -f /usr/lib/systemd/system/seatd.service ]; then
            systemctl enable seatd.service >/dev/null 2>&1 || true
        fi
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
    sudo ln -sf /run/systemd/resolve/stub-resolv.conf "$BASE_DIR/etc/resolv.conf"
    trap - EXIT
fi

# Ensure no stale chroot bind-mounts remain before copying BASE_DIR into STAGE
umnt_base
for m in dev sys proc; do
    if mountpoint -q "$BASE_DIR/$m" 2>/dev/null; then
        echo "[build-rootfs-arch] ERROR: $BASE_DIR/$m is still mounted; refusing to copy." >&2
        exit 1
    fi
done

STAGE="$(mktemp -d "$OUT_MAIN/rootfs-arch-stage.XXXXXX")"
trap 'sudo rm -rf "$STAGE"' EXIT

echo "[build-rootfs-arch] 1/3 copying cached Arch Linux ARM base rootfs..."
sudo cp -a "$BASE_DIR/." "$STAGE/"
# Strip any stock linux-firmware* blobs from cached bases before installing Marlin3 firmware
sudo rm -rf "$STAGE/usr/lib/firmware"
sudo install -d "$STAGE/usr/lib/firmware"
# Ensure IgnorePkg & DisableSandbox are active on cached bases, and disable full sysfs
# udevadm trigger during pacman hooks (prevents an OOT uevent_store oops on live updates).
sudo sed -i 's/^IgnorePkg = linux-aarch64 linux-aarch64-headers$/IgnorePkg = linux-aarch64 linux-aarch64-headers linux-firmware linux-firmware-*/' "$STAGE/etc/pacman.conf" 2>/dev/null || true
if grep -q '^#DisableSandbox' "$STAGE/etc/pacman.conf"; then
    sudo sed -i 's/^#DisableSandbox/DisableSandbox/' "$STAGE/etc/pacman.conf"
elif ! grep -q '^DisableSandbox' "$STAGE/etc/pacman.conf"; then
    sudo sed -i '/^\[options\]/a DisableSandbox' "$STAGE/etc/pacman.conf"
fi
sudo install -d "$STAGE/etc/systemd"
sudo touch "$STAGE/etc/systemd/do-not-udevadm-trigger-on-update"

echo "[build-rootfs-arch] 2/3 applying shared Stage 2 hardware overlay..."
# Compatibility symlinks for Debian font paths expected by rgslide-ui and RetroArch XMB assets
sudo install -d "$STAGE/usr/share/fonts/truetype"
[ -d "$STAGE/usr/share/fonts/TTF" ] && sudo ln -sfn /usr/share/fonts/TTF "$STAGE/usr/share/fonts/truetype/dejavu"
[ -d "$STAGE/usr/share/fonts/noto" ] && sudo ln -sfn /usr/share/fonts/noto "$STAGE/usr/share/fonts/truetype/noto"

DEVICE="$DEVICE" KV="$KV" KREL="$KREL" WPA_GROUP="wheel" SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-pulseaudio}" \
    "$SCRIPTS_DIR/install-hardware-overlay.sh" "$STAGE"

# Configure native PipeWire + WirePlumber audio stack on Arch Linux ARM:
# - Disable WirePlumber raw ALSA/MIDI probers so ACP never probes sprdphone-sc2730 with
#   >128 KiB DMA buffers (which overflows sprd-dmaengine-pcm's 128 KiB IRAM buffer).
# - Expose a dedicated low-latency PipeWire sink on hw:0,1 (FE_ST_NORMAL_AP01) with strict
#   8 KiB DMA bounds (disable-mmap + disable-tsched + 512x4 S16LE 48 kHz), while keeping
#   WirePlumber's Bluetooth A2DP monitor (SBC/AAC/LDAC/aptX) fully enabled.
if [ -x "$STAGE/usr/bin/pipewire" ] && [ -x "$STAGE/usr/bin/wireplumber" ]; then
    echo "[build-rootfs-arch] configuring PipeWire + WirePlumber (hw:0,1 speaker + BT A2DP)..."
    sudo install -d \
        "$STAGE/etc/wireplumber/wireplumber.conf.d" \
        "$STAGE/etc/pipewire/pipewire.conf.d" \
        "$STAGE/etc/default" \
        "$STAGE/etc/security/limits.d" \
        "$STAGE/var/lib/systemd/linger" \
        "$STAGE/etc/systemd/user/sockets.target.wants" \
        "$STAGE/etc/systemd/user/pipewire.service.wants" \
        "$STAGE/etc/systemd/system/user@1000.service.d" \
        "$STAGE/etc/systemd/system/rgslide-mainline-esde.service.d"

    sudo tee "$STAGE/etc/wireplumber/wireplumber.conf.d/50-rgslide-alsa.conf" >/dev/null <<'EOF'
wireplumber.profiles = {
  main = {
    monitor.alsa = disabled
    monitor.alsa-midi = disabled
  }
}
EOF

    sudo tee "$STAGE/etc/pipewire/pipewire.conf.d/10-rgslide-speaker.conf" >/dev/null <<'EOF'
context.objects = [
  {
    factory = adapter
    args = {
      factory.name            = api.alsa.pcm.sink
      node.name               = "rgslide_speaker"
      node.description        = "RG Slide Speaker"
      media.class             = "Audio/Sink"
      api.alsa.path           = "hw:0,1"
      api.alsa.disable-mmap   = true
      api.alsa.disable-tsched = true
      api.alsa.period-size    = 512
      api.alsa.period-num     = 4
      audio.format            = "S16LE"
      audio.rate              = 48000
      audio.channels          = 2
      audio.position          = [ FL FR ]
      priority.session        = 1000
      priority.driver         = 1000
      session.suspend-timeout-seconds = 3
    }
  }
]
EOF

    sudo tee "$STAGE/etc/asound.conf" >/dev/null <<'EOF'
# RG Slide Arch Linux ALSA -> PipeWire bridge
pcm.!default {
    type pipewire
    hint.description "PipeWire Sound Server"
}
pcm.rgslide {
    type pipewire
    hint.description "RG Slide PipeWire Output"
}
ctl.!default {
    type pipewire
}
EOF

    sudo tee "$STAGE/etc/default/rgslide-audio" >/dev/null <<'EOF'
export XDG_RUNTIME_DIR=/run/user/1000
export SDL_AUDIODRIVER=pulseaudio
export ALSOFT_DRIVERS=pulse
EOF

    sudo tee "$STAGE/etc/security/limits.d/99-rgslide-audio.conf" >/dev/null <<'EOF'
@audio - rtprio 95
@audio - memlock unlimited
EOF

    # Enable lingering user session for console (UID 1000) so PipeWire starts at boot
    sudo touch "$STAGE/var/lib/systemd/linger/console"
    sudo ln -sfn /usr/lib/systemd/user/pipewire.socket \
        "$STAGE/etc/systemd/user/sockets.target.wants/pipewire.socket"
    sudo ln -sfn /usr/lib/systemd/user/pipewire-pulse.socket \
        "$STAGE/etc/systemd/user/sockets.target.wants/pipewire-pulse.socket"
    sudo ln -sfn /usr/lib/systemd/user/wireplumber.service \
        "$STAGE/etc/systemd/user/pipewire-session-manager.service"
    sudo ln -sfn /usr/lib/systemd/user/wireplumber.service \
        "$STAGE/etc/systemd/user/pipewire.service.wants/wireplumber.service"

    # Mask legacy FIFO daemon on Arch (PipeWire drives hw:0,1 directly) and order boot units
    sudo rm -f "$STAGE/etc/systemd/system/multi-user.target.wants/rgslide-mainline-audiod.service"
    sudo ln -sfn /dev/null "$STAGE/etc/systemd/system/rgslide-mainline-audiod.service"

    sudo tee "$STAGE/etc/systemd/system/user@1000.service.d/rgslide-audio.conf" >/dev/null <<'EOF'
[Unit]
After=rgslide-mainline-audio.service
Wants=rgslide-mainline-audio.service
EOF

    sudo tee "$STAGE/etc/systemd/system/rgslide-mainline-esde.service.d/pipewire.conf" >/dev/null <<'EOF'
[Unit]
After=rgslide-mainline-audio.service user@1000.service
Wants=rgslide-mainline-audio.service user@1000.service
EOF
fi

# Configure optional Droidloom (Android 17 Wayland runtime) + touch File Manager (Thunar)
if [ "$WITH_DROIDLOOM" = "1" ] || [ -x "$STAGE/usr/bin/droidloomd" ]; then
    echo "[build-rootfs-arch] configuring Droidloom (Android 17) + labwc + Thunar touch File Manager..."
    sudo install -d -m 0755 \
        "$STAGE/etc/polkit-1/rules.d" \
        "$STAGE/etc/systemd/system/droidloomd.service.d" \
        "$STAGE/etc/systemd/user/droidloom.service.d" \
        "$STAGE/etc/systemd/system/multi-user.target.wants" \
        "$STAGE/usr/local/sbin"

    sudo tee "$STAGE/etc/polkit-1/rules.d/50-droidloom-rgslide.rules" >/dev/null <<'EOF'
polkit.addRule(function(action, subject) {
    if (action.id == "org.freedesktop.systemd1.manage-units" &&
        action.lookup("unit") == "droidloomd.service" &&
        subject.isInGroup("wheel")) {
        return polkit.Result.YES;
    }
});
EOF

    sudo tee "$STAGE/etc/systemd/system/droidloomd.service.d/10-rgslide.conf" >/dev/null <<'EOF'
[Service]
ExecStartPre=/usr/local/sbin/rgslide-droidloom-prepare
Environment=DROIDLOOM_BIG_CPUS=4-7
Environment=DROIDLOOM_LITTLE_CPUS=0-3
EOF

    sudo tee "$STAGE/etc/systemd/user/droidloom.service.d/10-rgslide.conf" >/dev/null <<'EOF'
[Service]
Environment=DROIDLOOM_MODE=mobile
Environment=DROIDLOOM_BIG_CPUS=4-7
Environment=DROIDLOOM_LITTLE_CPUS=0-3
EOF

    # First-boot hardware setup: generates /etc/droidloom/cell.json on real RG Slide hardware,
    # switches Panfrost's graphics backend to drm_dma_heap (/dev/dma_heap/system), mounts
    # host /home/console/ROMs and /home/console/Downloads into Android shared storage, and
    # runs rgslide-droidloom-prepare (Mesa GL default, dex2oat CPU cap, Launcher3 re-enable).
    sudo tee "$STAGE/usr/local/sbin/rgslide-droidloom-firstboot" >/dev/null <<'EOF'
#!/bin/sh
set -eu
mkdir -p /home/console/ROMs/android/apks/installed /home/console/ROMs/android/apks/failed /home/console/Downloads
chown -R 1000:1000 /home/console/ROMs /home/console/Downloads
chmod 2775 /home/console/ROMs /home/console/Downloads
if [ ! -f /etc/droidloom/cell.json ] && [ -x /usr/lib/droidloom/droidloom-package-helper ]; then
    /usr/lib/droidloom/droidloom-package-helper setup \
        --uid 1000 \
        --data-home /home/console/.local/share \
        --state-home /home/console/.local/state
fi
if [ -f /etc/droidloom/cell.json ]; then
    python3 - <<'PY'
import json

p = "/etc/droidloom/cell.json"
d = json.load(open(p))
if d.get("graphics_backend") == "drm":
    d["graphics_backend"] = "drm_dma_heap"
d["shared_storage_directories"] = [
    {"source": "/home/console/ROMs", "android_name": "ROMs", "host_gid": 1000},
    {"source": "/home/console/Downloads", "android_name": "LinuxDownloads", "host_gid": 1000},
]
json.dump(d, open(p, "w"), indent=2)
PY
fi
if [ -x /usr/local/sbin/rgslide-droidloom-prepare ]; then
    /usr/local/sbin/rgslide-droidloom-prepare || true
fi
EOF
    sudo chmod 0755 "$STAGE/usr/local/sbin/rgslide-droidloom-firstboot"

    sudo tee "$STAGE/etc/systemd/system/rgslide-droidloom-setup.service" >/dev/null <<'EOF'
[Unit]
Description=RG Slide first-boot Droidloom hardware cell setup
After=rgslide-mainline-modules.service local-fs.target
Wants=rgslide-mainline-modules.service
ConditionPathExists=!/etc/droidloom/cell.json

[Service]
Type=oneshot
ExecStart=/usr/local/sbin/rgslide-droidloom-firstboot
RemainAfterExit=yes

[Install]
WantedBy=multi-user.target
EOF
    sudo ln -sfn /etc/systemd/system/rgslide-droidloom-setup.service \
        "$STAGE/etc/systemd/system/multi-user.target.wants/rgslide-droidloom-setup.service"

    HDIR="$STAGE/home/console"
    sudo install -d \
        "$HDIR/.config/labwc" \
        "$HDIR/.config/droidloom" \
        "$HDIR/.config/gtk-3.0" \
        "$HDIR/.config/xfce4/xfconf/xfce-perchannel-xml" \
        "$HDIR/.config/Thunar" \
        "$HDIR/ROMs/android/apks/installed" \
        "$HDIR/ROMs/android/apks/failed"

    sudo tee "$HDIR/.config/labwc/rc.xml" >/dev/null <<'EOF'
<?xml version="1.0"?>
<labwc_config>
  <core>
    <decoration>client</decoration>
  </core>
  <windowRules>
    <windowRule identifier="*" serverDecoration="no">
      <action name="Maximize"/>
    </windowRule>
  </windowRules>
</labwc_config>
EOF

    sudo tee "$HDIR/.config/droidloom/window-policy-v1.json" >/dev/null <<'EOF'
{
  "schema": 1,
  "default": {
    "mode": "fit_output"
  },
  "applications": {}
}
EOF

    sudo tee "$HDIR/.config/gtk-3.0/settings.ini" >/dev/null <<'EOF'
[Settings]
gtk-application-prefer-dark-theme=1
gtk-font-name=Noto Sans 12
gtk-icon-theme-name=Adwaita
gtk-cursor-theme-size=24
EOF

    sudo tee "$HDIR/.config/gtk-3.0/bookmarks" >/dev/null <<'EOF'
file:///home/console/ROMs/android/apks Android APKs
file:///home/console/ROMs ROMs
file:///home/console/Downloads Downloads
file:///home/console Home
EOF

    sudo tee "$HDIR/.config/xfce4/xfconf/xfce-perchannel-xml/thunar.xml" >/dev/null <<'EOF'
<?xml version="1.1" encoding="UTF-8"?>
<channel name="thunar" version="1.0">
  <property name="last-view" type="string" value="ThunarIconView"/>
  <property name="last-icon-view-zoom-level" type="string" value="THUNAR_ZOOM_LEVEL_150_PERCENT"/>
  <property name="misc-single-click" type="bool" value="true"/>
  <property name="misc-single-click-timeout" type="uint" value="0"/>
  <property name="last-show-hidden" type="bool" value="false"/>
  <property name="last-side-pane" type="string" value="ThunarShortcutsPane"/>
  <property name="last-statusbar-visible" type="bool" value="true"/>
  <property name="last-menubar-visible" type="bool" value="true"/>
  <property name="misc-confirm-close-multiple-tabs" type="bool" value="false"/>
</channel>
EOF

    sudo tee "$HDIR/.config/Thunar/uca.xml" >/dev/null <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<actions>
<action>
	<icon>application-vnd.android.package-archive</icon>
	<name>Install APK in Android (Droidloom)</name>
	<submenu></submenu>
	<unique-id>rgslide-droidloom-install-apk</unique-id>
	<command>/usr/local/bin/rgslide-droidloom install-apk %f</command>
	<description>Install the selected APK into Droidloom Android 17</description>
	<range>*</range>
	<patterns>*.apk;*.APK</patterns>
	<other-files/>
</action>
</actions>
EOF

    sudo tee "$HDIR/ROMs/android/00 Android Launcher.sh" >/dev/null <<'EOF'
#!/bin/sh
exec /usr/local/bin/rgslide-droidloom launch com.android.launcher3 --component com.android.launcher3/com.android.launcher3.uioverrides.QuickstepLauncher
EOF
    sudo tee "$HDIR/ROMs/android/00 Android Settings.sh" >/dev/null <<'EOF'
#!/bin/sh
exec /usr/local/bin/rgslide-droidloom launch com.android.settings --component com.android.settings/com.android.settings.Settings
EOF
    sudo tee "$HDIR/ROMs/android/01 Android Files.sh" >/dev/null <<'EOF'
#!/bin/sh
exec /usr/local/bin/rgslide-droidloom launch com.android.documentsui --component com.android.documentsui/com.android.documentsui.LauncherActivity
EOF
    sudo tee "$HDIR/ROMs/android/02 Install APKs.sh" >/dev/null <<'EOF'
#!/bin/sh
exec /usr/local/bin/rgslide-droidloom install-apks
EOF
    sudo tee "$HDIR/ROMs/android/03 Sync Android Apps.sh" >/dev/null <<'EOF'
#!/bin/sh
exec /usr/local/bin/rgslide-droidloom sync --boot
EOF
    sudo tee "$HDIR/ROMs/settings/07 Gestor de archivos.sh" >/dev/null <<'EOF'
#!/bin/sh
exec /usr/local/bin/rgslide-droidloom filemanager /home/console/ROMs
EOF
    sudo chmod 0755 \
        "$HDIR/ROMs/android/00 Android Launcher.sh" \
        "$HDIR/ROMs/android/00 Android Settings.sh" \
        "$HDIR/ROMs/android/01 Android Files.sh" \
        "$HDIR/ROMs/android/02 Install APKs.sh" \
        "$HDIR/ROMs/android/03 Sync Android Apps.sh" \
        "$HDIR/ROMs/settings/07 Gestor de archivos.sh"
    # Pre-bundle open-source Material Files (GPLv3) APK into /usr/share/rgslide/apks/
    # so rgslide-droidloom auto-installs it on first Android boot without manual steps.
    MF_APK="$DL_DIR/MaterialFiles-v1.7.5.apk"
    if [ ! -s "$MF_APK" ] && command -v curl >/dev/null 2>&1; then
        curl -fL --retry 2 --connect-timeout 10 -o "${MF_APK}.part" \
            https://github.com/zhanghai/MaterialFiles/releases/download/v1.7.5/app-release-fdroid.apk 2>/dev/null \
            && mv -f "${MF_APK}.part" "$MF_APK" || rm -f "${MF_APK}.part"
    fi
    if [ -s "$MF_APK" ]; then
        sudo install -d "$STAGE/usr/share/rgslide/apks"
        sudo install -m 0644 "$MF_APK" "$STAGE/usr/share/rgslide/apks/MaterialFiles-v1.7.5.apk"
        sudo tee "$HDIR/ROMs/android/Material Files.sh" >/dev/null <<'EOF'
#!/bin/sh
# RGSLIDE-DROIDLOOM-AUTO
exec /usr/local/bin/rgslide-droidloom launch me.zhanghai.android.files --component me.zhanghai.android.files/me.zhanghai.android.files.filelist.FileListActivity
EOF
        sudo chmod 0755 "$HDIR/ROMs/android/Material Files.sh"
    fi

    if [ "$WITH_DROIDLOOM_GAPPS" = "1" ]; then
        sudo tee "$HDIR/ROMs/android/Play Store.sh" >/dev/null <<'EOF'
#!/bin/sh
# RGSLIDE-DROIDLOOM-AUTO
exec /usr/local/bin/rgslide-droidloom launch com.android.vending --component com.android.vending/com.android.vending.AssetBrowserActivity
EOF
        sudo chmod 0755 "$HDIR/ROMs/android/Play Store.sh"
    fi

    sudo install -d "$HDIR/Downloads"
    sudo chmod 2775 "$HDIR/ROMs" "$HDIR/Downloads"
    sudo chown -R 1000:1000 \
        "$HDIR/.config/labwc" "$HDIR/.config/droidloom" "$HDIR/.config/gtk-3.0" \
        "$HDIR/.config/xfce4" "$HDIR/.config/Thunar" \
        "$HDIR/ROMs/android" "$HDIR/Downloads" "$HDIR/ROMs/settings/07 Gestor de archivos.sh"
fi

# Isolate native SDL 2.32 for ES-DE & rgslide-ui on KMSDRM: Arch's sdl2-compat (SDL3)
# breaks joystick/trigger input handling in ES-DE on KMSDRM.
if [ -d "$DEBIAN_BASE_DIR/usr/lib/aarch64-linux-gnu" ] && \
   [ -e "$DEBIAN_BASE_DIR/usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0" ]; then
    sudo install -d "$STAGE/opt/es-de/lib/sdl2"
    sudo cp -L "$DEBIAN_BASE_DIR/usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0" "$STAGE/opt/es-de/lib/sdl2/libSDL2-2.0.so.0"
    if [ -e "$DEBIAN_BASE_DIR/usr/lib/aarch64-linux-gnu/libXss.so.1" ]; then
        sudo cp -L "$DEBIAN_BASE_DIR/usr/lib/aarch64-linux-gnu/libXss.so.1" "$STAGE/opt/es-de/lib/sdl2/libXss.so.1"
    fi
    sudo chown -R 0:0 "$STAGE/opt/es-de/lib/sdl2" 2>/dev/null || true
fi

# If bundled Debian-built ES-DE requires versioned SONAMEs that rolled forward on Arch
# (e.g. libicuuc.so.76 or ffmpeg 7 libav*.so), isolate those compat libs (and their
# transitive deps) in /opt/es-de/lib when available in the cached Debian base rootfs.
if [ ! -x "$STAGE/usr/bin/es-de" ] && [ -x "$STAGE/opt/es-de/bin/es-de" ] && \
   [ -d "$DEBIAN_BASE_DIR/usr/lib/aarch64-linux-gnu" ]; then
    DEB_LIB="$DEBIAN_BASE_DIR/usr/lib/aarch64-linux-gnu"
    ES_LIB="$STAGE/opt/es-de/lib"
    sudo install -d "$ES_LIB"
    queue=("$STAGE/opt/es-de/bin/es-de")
    for prelib in "$ES_LIB"/*.so*; do
        [ -f "$prelib" ] && queue+=("$prelib")
    done
    idx=0
    while [ "$idx" -lt "${#queue[@]}" ]; do
        cur="${queue[$idx]}"
        idx=$((idx + 1))
        for soname in $(readelf -d "$cur" 2>/dev/null | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p'); do
            case "$soname" in
                ld-linux-*|libc.so.*|libm.so.*|libpthread.so.*|libdl.so.*|librt.so.*|libresolv.so.*|\
                libstdc++.so.*|libgcc_s.so.*|libGLESv2.so.*|libEGL.so.*|libGL*.so.*|libdrm.so.*|\
                libgbm.so.*|libwayland-*.so.*|libSDL2-*.so.*|libasound.so.*)
                    continue ;;
            esac
            if [ ! -e "$STAGE/usr/lib/$soname" ] && [ ! -e "$ES_LIB/$soname" ]; then
                src=""
                if [ -e "$DEB_LIB/$soname" ]; then
                    src="$DEB_LIB/$soname"
                elif [ -e "$DEB_LIB/blas/$soname" ]; then
                    src="$DEB_LIB/blas/$soname"
                elif [ -e "$DEB_LIB/lapack/$soname" ]; then
                    src="$DEB_LIB/lapack/$soname"
                fi
                if [ -n "$src" ]; then
                    echo "[build-rootfs-arch] bundling ES-DE compat lib: $soname -> /opt/es-de/lib/"
                    sudo cp -L "$src" "$ES_LIB/$soname"
                    queue+=("$ES_LIB/$soname")
                    case "$soname" in
                        libicuuc.so.*)
                            icu_ver="${soname#libicuuc.so.}"
                            if [ ! -e "$STAGE/usr/lib/libicudata.so.$icu_ver" ] && [ ! -e "$ES_LIB/libicudata.so.$icu_ver" ] && [ -e "$DEB_LIB/libicudata.so.$icu_ver" ]; then
                                sudo cp -L "$DEB_LIB/libicudata.so.$icu_ver" "$ES_LIB/libicudata.so.$icu_ver"
                            fi
                            ;;
                    esac
                fi
            fi
        done
    done
    sudo chown -R 0:0 "$ES_LIB" 2>/dev/null || true
fi

echo "[build-rootfs-arch] 3/3 creating ext4 image $IMG ($SIZE)..."
rm -f "$IMG"
truncate -s "$SIZE" "$IMG"
sudo mkfs.ext4 -q -F -L rgslide-arch -d "$STAGE" "$IMG"
sudo chown "$(id -u):$(id -g)" "$IMG"
ls -lh "$IMG"
echo "[build-rootfs-arch] DONE: $IMG"
