#!/usr/bin/env bash
# Fetch pinned external dependencies into third_party/ so mainline Linux 6.18
# builds are reproducible from a fresh clone.
#
# Usage:
#   ./mainline/scripts/fetch-sources.sh [--mu300-only]

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
THIRD_PARTY="$ROOT_DIR/third_party"

MU300_URL="https://github.com/dikeckaan/mu300-linux.git"
MU300_SHA="833616a6c03a7c0245300c5946d98ec98b09bb94"
MU300_DIR="$THIRD_PARTY/mu300-linux"

BUSYBOX_DIR="$THIRD_PARTY/busybox-aarch64"
BUSYBOX_BIN="$BUSYBOX_DIR/busybox"
DEBIAN_MIRROR="${DEBIAN_MIRROR:-http://deb.debian.org/debian}"

MU300_ONLY=0
if [ "${1:-}" = "--mu300-only" ]; then
    MU300_ONLY=1
fi

mkdir -p "$THIRD_PARTY"

# 1. Fetch pinned mu300-linux (ums9620 mainline base ports & modules)
if [ -d "$MU300_DIR/.git" ]; then
    CUR_SHA="$(git -C "$MU300_DIR" rev-parse HEAD 2>/dev/null || true)"
    if [ "$CUR_SHA" = "$MU300_SHA" ]; then
        echo "[fetch-sources] third_party/mu300-linux already at $MU300_SHA"
    else
        echo "[fetch-sources] updating third_party/mu300-linux to $MU300_SHA (was ${CUR_SHA:-unknown})"
        git -C "$MU300_DIR" fetch --depth=1 origin "$MU300_SHA"
        git -C "$MU300_DIR" checkout -q --detach "$MU300_SHA"
    fi
else
    echo "[fetch-sources] cloning mu300-linux @ $MU300_SHA..."
    rm -rf "$MU300_DIR"
    mkdir -p "$MU300_DIR"
    git -C "$MU300_DIR" init -q
    git -C "$MU300_DIR" remote add origin "$MU300_URL"
    git -C "$MU300_DIR" fetch --depth=1 origin "$MU300_SHA"
    git -C "$MU300_DIR" checkout -q --detach "$MU300_SHA"
fi

if [ "$MU300_ONLY" -eq 1 ]; then
    exit 0
fi

# 2. Fetch static arm64 busybox from Debian Trixie busybox-static
if [ -x "$BUSYBOX_BIN" ]; then
    echo "[fetch-sources] third_party/busybox-aarch64/busybox already present"
else
    echo "[fetch-sources] downloading Debian Trixie busybox-static (arm64)..."
    TMP="$(mktemp -d)"
    trap 'rm -rf "$TMP"' EXIT
    curl -fsSL -o "$TMP/Packages.xz" "$DEBIAN_MIRROR/dists/trixie/main/binary-arm64/Packages.xz"
    PKG_REL="$(xz -dc "$TMP/Packages.xz" \
        | awk '/^Package: busybox-static$/{f=1; next} /^Package: /{f=0} f && /^Filename:/{r=$2} END{print r}')"
    if [ -z "$PKG_REL" ]; then
        echo "[fetch-sources] ERROR: could not locate busybox-static arm64 in Debian Trixie Packages.xz" >&2
        exit 1
    fi
    curl -fsSL -o "$TMP/busybox-static.deb" "$DEBIAN_MIRROR/$PKG_REL"
    dpkg-deb -x "$TMP/busybox-static.deb" "$TMP/extract"
    BIN_PATH=""
    for p in "$TMP/extract/bin/busybox" "$TMP/extract/usr/bin/busybox"; do
        if [ -f "$p" ]; then
            BIN_PATH="$p"
            break
        fi
    done
    if [ -z "$BIN_PATH" ]; then
        echo "[fetch-sources] ERROR: busybox binary not found inside $PKG_REL" >&2
        exit 1
    fi
    mkdir -p "$BUSYBOX_DIR"
    install -m 0755 "$BIN_PATH" "$BUSYBOX_BIN"
    echo "[fetch-sources] installed $BUSYBOX_BIN ($(sha256sum "$BUSYBOX_BIN" | cut -d' ' -f1))"
fi
