#!/usr/bin/env bash
# Package a standalone Linux 6.18 LTS BROM release archive (.tar.zst) for
# Anbernic Unisoc T820 handhelds (writes boot_b, misc -> Slot B, and userdata).
#
# Mechanical workflow after any patch or config change:
#   ./mainline/scripts/build-kernel.sh
#   ./mainline/scripts/build-modules.sh
#   ./mainline/scripts/pack-boot.sh
#   ./mainline/scripts/build-rootfs.sh
#   ./mainline/scripts/build-release.sh v1.0.0-rc1
#
# Or pass --all to run pack-boot + build-rootfs automatically before packaging:
#   ./mainline/scripts/build-release.sh --all v1.0.0-rc1

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
OUT_MAIN="$ROOT_DIR/out/mainline"
DEVICE="${DEVICE:-rgslide}"
DISTRO="${DISTRO:-debian}"
WITH_DROIDLOOM="${WITH_DROIDLOOM:-0}"
WITH_DROIDLOOM_GAPPS="${WITH_DROIDLOOM_GAPPS:-0}"
MISC_SLOT="${MISC_SLOT:-b}"
ZSTD_LEVEL="${ZSTD_LEVEL:-9}"

RUN_ALL=0
VERSION=""
for arg in "$@"; do
    case "$arg" in
        --all) RUN_ALL=1 ;;
        -h|--help)
            echo "Usage: $0 [--all] [version]"
            echo "Env: DEVICE=rgslide DISTRO=debian|arch WITH_DROIDLOOM=0|1 WITH_DROIDLOOM_GAPPS=0|1 MISC_SLOT=b ZSTD_LEVEL=9"
            exit 0
            ;;
        *) VERSION="$arg" ;;
    esac
done
VERSION="${VERSION:-v1.0.0-rc1}"

BOOT_IMG="$OUT_MAIN/boot-mainline-m0.img"
case "$DISTRO" in
    debian)
        ROOTFS_IMG="${ROOTFS_IMG:-$OUT_MAIN/rootfs-mainline-${DEVICE}.ext4}"
        DISTRO_TAG=""
        ROOTFS_DESC="Debian 13 arm64 + Mesa Panfrost + ES-DE + RetroArch"
        ;;
    arch)
        if [ "$WITH_DROIDLOOM" = "1" ] && [ "$WITH_DROIDLOOM_GAPPS" = "1" ]; then
            ROOTFS_IMG="${ROOTFS_IMG:-$OUT_MAIN/rootfs-mainline-arch-droidloom-gapps-${DEVICE}.ext4}"
            DISTRO_TAG="-arch-droidloom-gapps"
            ROOTFS_DESC="Arch Linux ARM aarch64 + Mesa Panfrost + PipeWire + Droidloom (Android 17 + GApps) + ES-DE + RetroArch"
        elif [ "$WITH_DROIDLOOM" = "1" ]; then
            ROOTFS_IMG="${ROOTFS_IMG:-$OUT_MAIN/rootfs-mainline-arch-droidloom-${DEVICE}.ext4}"
            DISTRO_TAG="-arch-droidloom"
            ROOTFS_DESC="Arch Linux ARM aarch64 + Mesa Panfrost + PipeWire + Droidloom (Android 17) + ES-DE + RetroArch"
        else
            ROOTFS_IMG="${ROOTFS_IMG:-$OUT_MAIN/rootfs-mainline-arch-${DEVICE}.ext4}"
            DISTRO_TAG="-arch"
            ROOTFS_DESC="Arch Linux ARM aarch64 + Mesa Panfrost + PipeWire + ES-DE + RetroArch"
        fi
        ;;
    *)
        echo "[build-release] ERROR: unsupported DISTRO='$DISTRO' (expected debian or arch)" >&2
        exit 2
        ;;
esac
FDL1="$ROOT_DIR/dump/fdl/fdl1-dl.bin"
FDL2="$ROOT_DIR/dump/fdl/fdl2-dl.bin"
MISC_BASE="$ROOT_DIR/dump/min/misc.img"
SPD_DUMP="$ROOT_DIR/tools/spd_dump"
FLASHER="$ROOT_DIR/tools/flash-rgslide.sh"

if [ "$RUN_ALL" -eq 1 ]; then
    echo "[build-release] running pack-boot.sh + build-rootfs.sh ($DISTRO)..."
    "$ROOT_DIR/mainline/scripts/pack-boot.sh" "$BOOT_IMG"
    DEVICE="$DEVICE" WITH_DROIDLOOM="$WITH_DROIDLOOM" WITH_DROIDLOOM_GAPPS="$WITH_DROIDLOOM_GAPPS" \
        "$ROOT_DIR/mainline/scripts/build-rootfs.sh" "$DISTRO" "$ROOTFS_IMG"
fi

for req in "$BOOT_IMG" "$ROOTFS_IMG" "$FDL1" "$FDL2" "$MISC_BASE" "$SPD_DUMP" "$FLASHER"; do
    [ -s "$req" ] || { echo "[build-release] ERROR: missing required file: $req" >&2; exit 1; }
done

REL_ROOT="$OUT_MAIN/release"
PKG_NAME="${DEVICE}-linux-6.18${DISTRO_TAG}-${VERSION}"
PKG_DIR="$REL_ROOT/${PKG_NAME}-brom"
ARCHIVE="$REL_ROOT/${PKG_NAME}-brom.tar.zst"

rm -rf "$PKG_DIR" "$ARCHIVE" "$ARCHIVE.sha256"
mkdir -p "$PKG_DIR"

echo "[build-release] assembling $PKG_DIR (slot $MISC_SLOT)..."
cp -f "$BOOT_IMG" "$PKG_DIR/boot.img"
cp -f "$ROOTFS_IMG" "$PKG_DIR/userdata.ext4"
cp -f "$FDL1" "$PKG_DIR/fdl1-dl.bin"
cp -f "$FDL2" "$PKG_DIR/fdl2-dl.bin"
install -m 0755 "$SPD_DUMP" "$PKG_DIR/spd_dump"
install -m 0755 "$FLASHER" "$PKG_DIR/flash-rgslide.sh"
install -m 0755 "$FLASHER" "$PKG_DIR/flash.sh"

# Generate deterministic misc.img pointing to MISC_SLOT (Slot B for releases)
python3 - "$MISC_BASE" "$PKG_DIR/misc.img" "$MISC_SLOT" <<'PY'
import struct, sys, zlib
src, dst, slot = sys.argv[1], sys.argv[2], sys.argv[3].lower()
assert slot in ("a", "b"), f"invalid slot {slot}"
data = bytearray(open(src, "rb").read())
off = 2048  # Android bootloader_control (BCAB) offset in misc
assert data[off + 4:off + 8] == b"BCAB", "unexpected misc.img BCB magic"
if slot == "b":
    # _b active, priority 15, tries 7, successful=1; _a inactive priority 14
    data[off:off + 4] = b"_b\x00\x00"
    data[off + 12:off + 16] = bytes([0x9e, 0x00, 0xbf, 0x00])
else:
    data[off:off + 4] = b"_a\x00\x00"
    data[off + 12:off + 16] = bytes([0xbf, 0x00, 0x9e, 0x00])
crc = zlib.crc32(bytes(data[off:off + 28])) & 0xffffffff
struct.pack_into("<I", data, off + 28, crc)
open(dst, "wb").write(data)
print(f"[build-release] generated misc.img for slot _{slot} (crc32=0x{crc:08x})")
PY

cat > "$PKG_DIR/README.txt" <<EOF
${PKG_NAME} — Mainline Linux 6.18 LTS BROM Release Package
==========================================================

WARNING — STEP 0 MANDATORY BACKUP
Flashing this package overwrites userdata and replaces Android completely.
There is NO dual-boot fallback. Make sure you have a BROM backup of your
stock partitions or Anbernic's official factory firmware before flashing.

What gets flashed (Slot ${MISC_SLOT^^}):
  - boot_${MISC_SLOT}  <- boot.img (Linux 6.18.60-rgslide-m0 + minimal initramfs)
  - misc               <- misc.img (selects Slot ${MISC_SLOT^^})
  - userdata           <- userdata.ext4 (${ROOTFS_DESC})

Quick Flash Instructions (Linux x86_64 host):
  1. Verify checksums:
       sha256sum -c SHA256SUMS
  2. Preview the flash command without touching the device:
       ./flash.sh --dry-run
  3. Power off your console completely (hold Vol-Down + Power if needed).
  4. Hold the Back button (right side of screen) and plug in USB-C.
  5. Flash (prompts for FLASH confirmation):
       sudo ./flash.sh

Default Credentials:
  - User: console / console (sudo)
  - Root: root / root
  - USB Gadget SSH: ssh console@10.55.0.2 (host 10.55.0.1/24)
EOF

(
    cd "$PKG_DIR"
    sha256sum boot.img misc.img userdata.ext4 fdl1-dl.bin fdl2-dl.bin spd_dump flash-rgslide.sh flash.sh README.txt > SHA256SUMS
)

echo "[build-release] verifying flash.sh --dry-run..."
bash "$PKG_DIR/flash.sh" --dir "$PKG_DIR" --dry-run >/dev/null

echo "[build-release] compressing $ARCHIVE (zstd -$ZSTD_LEVEL)..."
tar -C "$REL_ROOT" -cf - "$(basename "$PKG_DIR")" | zstd -T0 "-${ZSTD_LEVEL}" -f -q -o "$ARCHIVE"
(
    cd "$REL_ROOT"
    sha256sum "$(basename "$ARCHIVE")" > "$(basename "$ARCHIVE").sha256"
)

ls -lh "$ARCHIVE" "$ARCHIVE.sha256"
cat "$ARCHIVE.sha256"
echo "[build-release] DONE: $ARCHIVE"
