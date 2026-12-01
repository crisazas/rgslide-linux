#!/usr/bin/env bash
# Cross-compile (or natively build on arm64) RG Slide Wayland UI binaries:
#   - out/rgslide-panel  (zwlr_layer_shell_v1 translucent Quick Access Panel)
#   - out/rgslide-osd    (zwlr_layer_shell_v1 OSD daemon)
#   - out/rgslide-ui     (optional legacy SDL2/GLES2 fallback)
#
# Usage:
#   ./tools/rgslide-ui/build.sh [--force] [--all|--wayland|--panel|--osd|--ui]
#
# Optional env overrides:
#   CC=aarch64-linux-gnu-gcc
#   INC_DIR=/path/to/usr/include
#   LIB_DIR=/path/to/usr/lib/aarch64-linux-gnu
#   SYSROOT=/path/to/staged/rootfs
#   OUT_DIR=/path/to/out
set -euo pipefail

UI_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$UI_DIR/../.." && pwd)"
OUT_DIR="${OUT_DIR:-$ROOT_DIR/out}"

FORCE=0
BUILD_PANEL=0
BUILD_OSD=0
BUILD_UI=0

for arg in "$@"; do
    case "$arg" in
        --force) FORCE=1 ;;
        --panel) BUILD_PANEL=1 ;;
        --osd) BUILD_OSD=1 ;;
        --ui) BUILD_UI=1 ;;
        --wayland) BUILD_PANEL=1; BUILD_OSD=1 ;;
        --all) BUILD_PANEL=1; BUILD_OSD=1; BUILD_UI=1 ;;
        -h|--help)
            sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "Unknown option: $arg" >&2
            exit 2
            ;;
    esac
done

if [ "$BUILD_PANEL" -eq 0 ] && [ "$BUILD_OSD" -eq 0 ] && [ "$BUILD_UI" -eq 0 ]; then
    BUILD_PANEL=1
    BUILD_OSD=1
fi

if [ -z "${CC:-}" ]; then
    if [ "$(uname -m)" = "aarch64" ]; then
        CC="gcc"
    else
        CC="aarch64-linux-gnu-gcc"
    fi
fi
command -v "$CC" >/dev/null 2>&1 || {
    echo "[rgslide-ui/build] ERROR: compiler not found: $CC" >&2
    exit 1
}

# Locate wayland-client headers (prefer staged Arch/Debian headers or SYSROOT)
if [ -z "${INC_DIR:-}" ]; then
    for cand in \
        "${SYSROOT:+${SYSROOT}/usr/include}" \
        "$ROOT_DIR/out/mainline/base-rootfs-arch-droidloom-gapps/usr/include" \
        "$ROOT_DIR/out/mainline/base-rootfs-arch-droidloom/usr/include" \
        "$ROOT_DIR/out/mainline/base-rootfs-arch/usr/include" \
        "$ROOT_DIR/out/mainline/base-rootfs/usr/include" \
        "/usr/aarch64-linux-gnu/include" \
        "/usr/include"; do
        if [ -n "$cand" ] && [ -f "$cand/wayland-client.h" ]; then
            INC_DIR="$cand"
            break
        fi
    done
fi

# Locate arm64 libwayland-client.so.0 (prefer Debian 13 glibc 2.41 so binaries
# run on both Debian 13 and newer Arch Linux ARM rootfses)
if [ -z "${LIB_DIR:-}" ]; then
    for cand in \
        "$ROOT_DIR/out/mainline/base-rootfs/usr/lib/aarch64-linux-gnu" \
        "${SYSROOT:+${SYSROOT}/usr/lib/aarch64-linux-gnu}" \
        "${SYSROOT:+${SYSROOT}/usr/lib}" \
        "$ROOT_DIR/out/mainline/base-rootfs-arch-droidloom-gapps/usr/lib" \
        "$ROOT_DIR/out/mainline/base-rootfs-arch-droidloom/usr/lib" \
        "$ROOT_DIR/out/mainline/base-rootfs-arch/usr/lib" \
        "/usr/lib/aarch64-linux-gnu" \
        "/usr/lib"; do
        if [ -n "$cand" ] && [ -e "$cand/libwayland-client.so.0" ]; then
            LIB_DIR="$cand"
            break
        fi
    done
fi

mkdir -p "$OUT_DIR"

needs_rebuild() {
    local target="$1"
    shift
    [ "$FORCE" -eq 1 ] && return 0
    [ -x "$target" ] || return 0
    for dep in "$@"; do
        [ "$dep" -nt "$target" ] && return 0
    done
    return 1
}

build_wl_bin() {
    local name="$1"
    local src="$UI_DIR/${name}.c"
    local out="$OUT_DIR/${name}"
    if ! needs_rebuild "$out" "$src" "$UI_DIR/lang.h" "$UI_DIR/theme.h" "$UI_DIR/stb_truetype.h"; then
        echo "[rgslide-ui/build] up-to-date: $out"
        return 0
    fi
    if [ -z "${INC_DIR:-}" ] || [ ! -f "$INC_DIR/wayland-client.h" ]; then
        echo "[rgslide-ui/build] ERROR: wayland-client.h not found (set INC_DIR or SYSROOT)" >&2
        exit 1
    fi
    if [ -z "${LIB_DIR:-}" ] || [ ! -e "$LIB_DIR/libwayland-client.so.0" ]; then
        echo "[rgslide-ui/build] ERROR: libwayland-client.so.0 not found (set LIB_DIR or SYSROOT)" >&2
        exit 1
    fi
    echo "[rgslide-ui/build] building $out (CC=$CC)"
    "$CC" -O2 -Wall -Wextra \
        -idirafter "$INC_DIR" -I"$UI_DIR" \
        "$src" "$LIB_DIR/libwayland-client.so.0" -lm \
        -Wl,-rpath-link,"$LIB_DIR" -Wl,--allow-shlib-undefined \
        -o "$out"
}

if [ "$BUILD_PANEL" -eq 1 ]; then
    build_wl_bin "rgslide-panel"
fi

if [ "$BUILD_OSD" -eq 1 ]; then
    build_wl_bin "rgslide-osd"
fi

if [ "$BUILD_PANEL" -eq 1 ]; then
    build_wl_bin "rgslide-wl-focus"
fi

if [ "$BUILD_UI" -eq 1 ]; then
    out="$OUT_DIR/rgslide-ui"
    if needs_rebuild "$out" "$UI_DIR/rgslide-ui.c" "$UI_DIR/lang.h" "$UI_DIR/stb_truetype.h"; then
        if [ -z "${INC_DIR:-}" ] || [ ! -f "$INC_DIR/SDL2/SDL.h" ]; then
            echo "[rgslide-ui/build] ERROR: SDL2/SDL.h not found (set INC_DIR)" >&2
            exit 1
        fi
        if [ -z "${LIB_DIR:-}" ] || [ ! -e "$LIB_DIR/libSDL2-2.0.so.0" ] || [ ! -e "$LIB_DIR/libGLESv2.so.2" ]; then
            echo "[rgslide-ui/build] ERROR: libSDL2-2.0.so.0 or libGLESv2.so.2 not found (set LIB_DIR)" >&2
            exit 1
        fi
        echo "[rgslide-ui/build] building $out (CC=$CC)"
        "$CC" -O2 -Wall -Wextra \
            -idirafter "$INC_DIR" -I"$INC_DIR/SDL2" -I"$UI_DIR" \
            "$UI_DIR/rgslide-ui.c" \
            "$LIB_DIR/libSDL2-2.0.so.0" "$LIB_DIR/libGLESv2.so.2" -lm \
            -Wl,-rpath-link,"$LIB_DIR" -Wl,--allow-shlib-undefined \
            -o "$out"
    else
        echo "[rgslide-ui/build] up-to-date: $out"
    fi
fi
