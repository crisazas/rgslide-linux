#!/usr/bin/env bash
# Multi-distro rootfs build dispatcher for Anbernic Unisoc T820 (Linux 6.18 LTS).
#
# Defaults to Debian 13 (Trixie) so all existing workflows and release scripts
# remain 100% backwards-compatible.
#
# Usage:
#   ./mainline/scripts/build-rootfs.sh [output.ext4]
#   ./mainline/scripts/build-rootfs.sh debian [output.ext4]
#   ./mainline/scripts/build-rootfs.sh arch [output.ext4]
#   ./mainline/scripts/build-rootfs.sh --distro arch [output.ext4]
#   DISTRO=arch DEVICE=rgslide ./mainline/scripts/build-rootfs.sh [output.ext4]

set -euo pipefail

SCRIPTS_DIR="$(cd "$(dirname "$0")" && pwd)"
DISTRO="${DISTRO:-debian}"

usage() {
    cat <<'EOF'
Usage:
  build-rootfs.sh [output.ext4]
  build-rootfs.sh [debian|arch] [output.ext4]
  build-rootfs.sh --distro <debian|arch> [output.ext4]

Environment variables:
  DISTRO=debian|arch   Target Linux distribution (default: debian)
  DEVICE=rgslide       Target device profile under devices/ (default: rgslide)
  SIZE=4096M           Output ext4 image size
  REBUILD_BASE=1       Force rebuilding the cached base rootfs
EOF
}

ARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
        -h|--help)
            usage
            exit 0
            ;;
        --distro)
            [ $# -ge 2 ] || { echo "[build-rootfs] ERROR: --distro requires an argument" >&2; exit 2; }
            DISTRO="$2"
            shift 2
            ;;
        --distro=*)
            DISTRO="${1#--distro=}"
            shift
            ;;
        debian|arch)
            if [ "${#ARGS[@]}" -eq 0 ]; then
                DISTRO="$1"
            else
                ARGS+=("$1")
            fi
            shift
            ;;
        *)
            ARGS+=("$1")
            shift
            ;;
    esac
done

TARGET="$SCRIPTS_DIR/build-rootfs-${DISTRO}.sh"
if [ ! -x "$TARGET" ]; then
    echo "[build-rootfs] ERROR: unsupported or unimplemented distro '$DISTRO' (expected executable: $TARGET)" >&2
    exit 1
fi

exec "$TARGET" "${ARGS[@]}"
