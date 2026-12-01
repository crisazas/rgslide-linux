#!/usr/bin/env bash
# Native PortMaster launcher for Anbernic RG Slide on Linux 6.18 LTS + Mesa Panfrost.
# Runs directly on Debian 13 Python 3 + upstream SDL2 KMSDRM + Mesa GLVND (zero libhybris).
set -u

export HOME=/home/console
export USER=console
export LOGNAME=console
[ -f /etc/default/rgslide-audio ] && . /etc/default/rgslide-audio
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}"
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
export SDL_GAMECONTROLLERCONFIG="19009b4d4b4800000111000000010000,retrogame_joypad,a:b0,b:b1,x:b3,y:b4,back:b10,guide:b12,start:b11,leftstick:b13,rightstick:b14,leftshoulder:b6,rightshoulder:b7,dpup:b15,dpdown:b16,dpleft:b17,dpright:b18,leftx:a0,lefty:a1,rightx:a3,righty:a4,lefttrigger:a2,righttrigger:a5,crc:4d9b,platform:Linux,"

if [ -z "${WAYLAND_DISPLAY:-}" ] && [ -r /run/rgslide/wayland.env ] && pgrep -x labwc >/dev/null 2>&1; then
    . /run/rgslide/wayland.env
    export WAYLAND_DISPLAY XDG_RUNTIME_DIR XDG_CURRENT_DESKTOP
    [ -n "${DISPLAY:-}" ] && export DISPLAY
fi

if [ -n "${WAYLAND_DISPLAY:-}" ]; then
    export SDL_VIDEODRIVER=wayland
    export SDL_VIDEO_WAYLAND_ALLOW_LIBDECOR=0
    unset SDL_KMSDRM_DEVICE_INDEX
else
    export SDL_VIDEODRIVER=kmsdrm
    export SDL_KMSDRM_DEVICE_INDEX=1
fi

PORTS_DIR="/home/console/ROMs/ports"
TOOLS_DIR="/opt/tools"
PM_DIR="$TOOLS_DIR/PortMaster"
PM_ZIP_URL="https://github.com/PortsMaster/PortMaster-GUI/releases/latest/download/PortMaster.zip"

if [ ! -x "$PM_DIR/pugwash" ] && [ -d "$PORTS_DIR/PortMaster" ]; then
    sudo -n mkdir -p "$TOOLS_DIR" 2>/dev/null || mkdir -p "$TOOLS_DIR"
    sudo -n mv "$PORTS_DIR/PortMaster" "$PM_DIR" 2>/dev/null || mv "$PORTS_DIR/PortMaster" "$PM_DIR"
    sudo -n chown -R console:console "$PM_DIR" 2>/dev/null || true
fi

if [ ! -x "$PM_DIR/pugwash" ]; then
    sudo -n mkdir -p "$TOOLS_DIR" 2>/dev/null || mkdir -p "$TOOLS_DIR"
    sudo -n chown console:console "$TOOLS_DIR" 2>/dev/null || true
    tmpzip="$(mktemp /tmp/PortMaster.XXXXXX.zip)"
    if ! curl -fsSL "$PM_ZIP_URL" -o "$tmpzip"; then
        # If system clock has not synced yet after Wi-Fi connect, nudge NTP and retry once.
        sudo -n systemctl restart systemd-timesyncd 2>/dev/null || true
        sleep 2
        curl -fsSL "$PM_ZIP_URL" -o "$tmpzip" || true
    fi
    if [ -s "$tmpzip" ]; then
        unzip -q -o "$tmpzip" -d "$TOOLS_DIR"
        chmod +x "$PM_DIR/pugwash" "$PM_DIR/PortMaster.sh" 2>/dev/null || true
    fi
    rm -f "$tmpzip"
fi

if [ ! -x "$PM_DIR/pugwash" ]; then
    echo "PortMaster is not installed and could not be downloaded (check Wi-Fi connection)." >&2
    exit 1
fi

if [ -e "$PM_DIR/utils/pmsplash/stopsplash" ] && [ ! -w "$PM_DIR/utils/pmsplash/stopsplash" ]; then
    sudo -n rm -f "$PM_DIR/utils/pmsplash/stopsplash" 2>/dev/null || true
fi

before_list="$(ls -1 "$PORTS_DIR"/*.sh 2>/dev/null | sort || true)"

cd "$PM_DIR" || exit 1
rm -f "$PM_DIR/.pugwash-reboot"

rc=0
while true; do
    python3 ./pugwash "$@"
    rc=$?
    if [ ! -f "$PM_DIR/.pugwash-reboot" ]; then
        break
    fi
    rm -f "$PM_DIR/.pugwash-reboot"
done

after_list="$(ls -1 "$PORTS_DIR"/*.sh 2>/dev/null | sort || true)"
if [ "$before_list" != "$after_list" ]; then
    mkdir -p /run/rgslide 2>/dev/null || true
    touch /run/rgslide/esde-rescan 2>/dev/null || true
    (sleep 0.8; pkill -TERM -x es-de 2>/dev/null || true) >/dev/null 2>&1 &
fi

exit "$rc"
