#!/usr/bin/env bash
# Native Mesa Panfrost Westonpack wrapper (westonwrap.sh) for Anbernic RG Slide
# running mainline Linux 6.18 LTS + Debian 13 (zero libhybris).
# Launches Debian's native Weston (DRM + kiosk-shell + XWayland) so PortMaster
# X11/Wayland/Allegro/Godot/AGS ports (e.g. Alice in Clicheland) render cleanly
# fullscreen on /dev/dri/card1 (DSI-1 1280x960).
set -u

UID_TAG="$(id -u)"
RT_DIR="/tmp/rgslide-weston-rt-${UID_TAG}"
PID_FILE="/tmp/rgslide-weston-${UID_TAG}.pid"
INI_FILE="/tmp/rgslide-weston-${UID_TAG}.ini"
LOG_FILE="/tmp/rgslide-weston-${UID_TAG}.log"

stop_weston() {
    if [ -f "$PID_FILE" ]; then
        wpid="$(cat "$PID_FILE" 2>/dev/null || true)"
        if [ -n "$wpid" ] && kill -0 "$wpid" 2>/dev/null; then
            kill -TERM "$wpid" 2>/dev/null || true
            for _ in 1 2 3 4 5 6 7 8 9 10; do
                kill -0 "$wpid" 2>/dev/null || break
                sleep 0.1
            done
            kill -9 "$wpid" 2>/dev/null || true
        fi
        rm -f "$PID_FILE"
    fi
    rm -rf "$RT_DIR" "$INI_FILE"
}

if [ "${1:-}" = "cleanup" ]; then
    stop_weston
    exit 0
fi

# Drop Westonpack's 4 positional args: <backend> <renderer> <shell> <libs>
if [ $# -ge 4 ]; then
    shift 4
fi

# Collect leading KEY=VAL env overrides passed before the game executable
GAME_ENV=()
while [ $# -gt 0 ]; do
    case "$1" in
        SDL_VIDEODRIVER=)
            shift ;;
        [A-Za-z_]*=*)
            GAME_ENV+=("$1")
            shift ;;
        *)
            break ;;
    esac
done

if [ $# -lt 1 ]; then
    echo "rgslide-mainline-westonwrap: missing game command" >&2
    exit 2
fi

# If a persistent Wayland compositor (labwc + XWayland) is already running,
# run directly inside it instead of spawning a second Weston instance.
if [ -z "${WAYLAND_DISPLAY:-}" ] && [ -r /run/rgslide/wayland.env ] && pgrep -x labwc >/dev/null 2>&1; then
    . /run/rgslide/wayland.env
    export WAYLAND_DISPLAY XDG_RUNTIME_DIR XDG_CURRENT_DESKTOP
    [ -n "${DISPLAY:-}" ] && export DISPLAY
fi

if [ -n "${WAYLAND_DISPLAY:-}" ] && [ -S "${XDG_RUNTIME_DIR:-/run/user/${UID_TAG}}/${WAYLAND_DISPLAY}" ]; then
    if [ -z "${DISPLAY:-}" ]; then
        for sock in /tmp/.X11-unix/X*; do
            if [ -S "$sock" ]; then
                export DISPLAY=":${sock##*/X}"
                break
            fi
        done
    fi
    export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
    [ -f /etc/default/rgslide-audio ] && . /etc/default/rgslide-audio
    export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}"
    export ALSOFT_DRIVERS="${ALSOFT_DRIVERS:-alsa}"
    export SDL_GAMECONTROLLERCONFIG_FILE=/home/console/.config/SDL-GameControllerDB/gamecontrollerdb.txt
    if [ -d /usr/lib/aarch64-linux-gnu ]; then
        export LD_LIBRARY_PATH="/usr/lib/aarch64-linux-gnu${WRAPPED_LIBRARY_PATH:+:$WRAPPED_LIBRARY_PATH}"
    else
        export LD_LIBRARY_PATH="/usr/lib${WRAPPED_LIBRARY_PATH:+:$WRAPPED_LIBRARY_PATH}"
    fi
    if [ -x "$1" ] && ldd "$1" 2>/dev/null | grep -qE 'libwayland-client|libSDL2-2\.0'; then
        export SDL_VIDEODRIVER=wayland
        export SDL_VIDEO_WAYLAND_ALLOW_LIBDECOR=0
    else
        export SDL_VIDEODRIVER=x11
    fi
    exec env "${GAME_ENV[@]}" "$@"
fi

trap stop_weston EXIT INT TERM
stop_weston

mkdir -p "$RT_DIR"
chmod 700 "$RT_DIR"

cat > "$INI_FILE" << 'EOF'
[core]
shell=kiosk-shell.so
xwayland=true
idle-time=0

[shell]
locking=false

[output]
name=DSI-1
mode=1280x960@60
EOF

start_weston() {
    local extra_arg="${1:-}"
    local drm_card="card0" c
    for c in /sys/class/drm/card[0-9]; do
        if grep -q 'DRIVER=sprd-drm-drv' "$c/device/uevent" 2>/dev/null; then
            drm_card="$(basename "$c")"
            break
        fi
    done
    env -u LD_PRELOAD -u SDL_VIDEODRIVER \
        XDG_RUNTIME_DIR="$RT_DIR" \
        __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json \
        /usr/bin/weston --config="$INI_FILE" --backend=drm --drm-device="$drm_card" \
        ${extra_arg} --socket=wayland-1 \
        >"$LOG_FILE" 2>&1 &
    WPID=$!
    echo "$WPID" > "$PID_FILE"
    for _ in $(seq 1 40); do
        if [ -S "$RT_DIR/wayland-1" ]; then
            return 0
        fi
        kill -0 "$WPID" 2>/dev/null || return 1
        sleep 0.1
    done
    return 1
}

# Try hardware Panfrost GL/GBM first; fall back to --use-pixman if GBM rejects card1
if [ "${RGSLIDE_WESTON_SW:-0}" = "1" ] || ! start_weston ""; then
    stop_weston
    mkdir -p "$RT_DIR"
    chmod 700 "$RT_DIR"
    cat > "$INI_FILE" << 'EOF'
[core]
shell=kiosk-shell.so
xwayland=true
idle-time=0

[shell]
locking=false

[output]
name=DSI-1
mode=1280x960@60
EOF
    if ! start_weston "--use-pixman"; then
        echo "rgslide-mainline-westonwrap: weston failed to start:" >&2
        cat "$LOG_FILE" >&2 || true
        exit 1
    fi
fi

# Wait briefly for XWayland DISPLAY socket
XDISP=""
for _ in $(seq 1 20); do
    for sock in /tmp/.X11-unix/X*; do
        if [ -S "$sock" ]; then
            XDISP=":${sock##*/X}"
            break 2
        fi
    done
    sleep 0.1
done

export XDG_RUNTIME_DIR="$RT_DIR"
export WAYLAND_DISPLAY="wayland-1"
[ -n "$XDISP" ] && export DISPLAY="$XDISP"
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
[ -f /etc/default/rgslide-audio ] && . /etc/default/rgslide-audio
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}"
export ALSOFT_DRIVERS="${ALSOFT_DRIVERS:-alsa}"
export SDL_GAMECONTROLLERCONFIG_FILE=/home/console/.config/SDL-GameControllerDB/gamecontrollerdb.txt
if [ -d /usr/lib/aarch64-linux-gnu ]; then
    export LD_LIBRARY_PATH="/usr/lib/aarch64-linux-gnu${WRAPPED_LIBRARY_PATH:+:$WRAPPED_LIBRARY_PATH}"
else
    export LD_LIBRARY_PATH="/usr/lib${WRAPPED_LIBRARY_PATH:+:$WRAPPED_LIBRARY_PATH}"
fi

if [ -x "$1" ] && ldd "$1" 2>/dev/null | grep -qE 'libwayland-client|libSDL2-2\.0'; then
    export SDL_VIDEODRIVER=wayland
else
    export SDL_VIDEODRIVER=x11
fi

env "${GAME_ENV[@]}" "$@"
rc=$?
exit "$rc"
