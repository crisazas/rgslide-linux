#!/usr/bin/env bash
# Download official Linux aarch64 Libretro cores and core info files from the
# Libretro Buildbot into out/mainline/libretro-cores/ and out/mainline/libretro-info/.
# Covers 100% of ES-DE linuxarm primary systems plus top ARM64 alternatives for
# the Anbernic RG Slide (Unisoc T820 / Mali-G57 Panfrost).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CORES_DIR="${CORES_DIR:-$ROOT/out/mainline/libretro-cores}"
INFO_DIR="${INFO_DIR:-$ROOT/out/mainline/libretro-info}"
AUTOCONFIG_DIR="${AUTOCONFIG_DIR:-$ROOT/out/mainline/ra-autoconfig}"
BASE_URL="${LIBRETRO_BASE_URL:-https://buildbot.libretro.com/nightly/linux/aarch64/latest}"
INFO_URL="${LIBRETRO_INFO_URL:-https://buildbot.libretro.com/assets/frontend/info.zip}"
AUTOCONFIG_URL="${LIBRETRO_AUTOCONFIG_URL:-https://buildbot.libretro.com/assets/frontend/autoconfig.zip}"
JOBS="${JOBS:-8}"

# Curated complete aarch64 core list (all 79 ES-DE primary cores + best ARM64 alts).
CORES=(
    # Nintendo (NES/FDS, SNES, GB/GBC/SGB, GBA, VB, N64, NDS, 3DS, GC/Wii, PokeMini)
    mesen
    mesen2
    nestopia
    fceumm
    quicknes
    snes9x
    snes9x2010
    bsnes
    bsnes_mercury_balanced
    mednafen_supafaust
    mesen-s
    gambatte
    gearboy
    tgbdual
    mgba
    gpsp
    vbam
    vba_next
    mednafen_vb
    pokemini
    parallel_n64
    mupen64plus_next
    melondsds
    melonds
    desmume
    desmume2015
    citra
    citra2018
    dolphin

    # Sega (SG-1000, SMS, GG, MD/Genesis, CD, 32X, Saturn, Dreamcast/Naomi/Atomiswave, Model 3)
    genesis_plus_gx
    genesis_plus_gx_wide
    picodrive
    blastem
    gearsystem
    smsplus
    mednafen_saturn
    yabasanshiro
    kronos
    yabause
    flycast
    supermodel

    # Sony (PS1, PSP, PS2)
    mednafen_psx
    mednafen_psx_hw
    swanstation
    pcsx_rearmed
    ppsspp
    pcee2
    pcsx2
    armsx2

    # Arcade & SNK (MAME, FBNeo, FBA2012, Neo Geo / CD / Pocket, Laserdisc)
    mame
    mame2003_plus
    mame2010
    mame2003
    mame2000
    fbneo
    fbalpha2012
    fbalpha2012_cps1
    fbalpha2012_cps2
    fbalpha2012_cps3
    fbalpha2012_neogeo
    neocd
    geolith
    mednafen_ngp
    race
    cannonball
    dirksimple
    dice

    # NEC / Hudson (PCE/TG-16/CD, SuperGrafx, PC-FX, PC-88, PC-98)
    mednafen_pce
    mednafen_pce_fast
    mednafen_supergrafx
    mednafen_pcfx
    geargrafx
    quasi88
    np2kai
    nekop2

    # Atari (2600, 5200, 7800, 800/XE, ST, Lynx, Jaguar)
    stella
    stella2014
    a5200
    prosystem
    atari800
    hatari
    handy
    mednafen_lynx
    gearlynx
    virtualjaguar

    # Classic Consoles & Handhelds (3DO, Coleco, Intv, Odyssey2, Vectrex, ChannelF, CD-i, WonderSwan, etc.)
    opera
    gearcoleco
    freeintv
    o2em
    vecx
    freechaf
    amiarcadia
    jollycv
    same_cdi
    cdi2015
    mednafen_wswan
    potator
    sameduck
    gw
    arduous
    mu
    skyemu

    # Classic Computers & Fantasy Consoles / Engines
    dosbox_pure
    dosbox_svn
    scummvm
    puae
    puae2021
    amiberry
    vice_x64sc
    vice_x64
    vice_x128
    vice_xplus4
    vice_xvic
    bluemsx
    fmsx
    fuse
    81
    cap32
    crocods
    px68k
    x1
    applewin
    minivmac
    theodore
    retro8
    tic80
    wasm4
    lowresnx
    vircon32
    uzem
    lutro
    chailove
    easyrpg
    prboom
    tyrquake
    vitaquake2
    vitaquake3
    ecwolf
    boom3
    nxengine
    reminiscence
    xrick
    mrboom
    mojozork
    openlara
    superbroswar
    2048
)

mkdir -p "$CORES_DIR" "$INFO_DIR" "$AUTOCONFIG_DIR"

echo "[fetch-cores] fetching core info files -> $INFO_DIR"
if [ ! -f "$INFO_DIR/melondsds_libretro.info" ]; then
    tmpinfo="$(mktemp /tmp/libretro-info.XXXXXX.zip)"
    curl -fsSL --retry 3 "$INFO_URL" -o "$tmpinfo"
    unzip -q -o "$tmpinfo" -d "$INFO_DIR"
    rm -f "$tmpinfo"
fi

echo "[fetch-cores] fetching udev gamepad autoconfigs -> $AUTOCONFIG_DIR"
if [ ! -d "$AUTOCONFIG_DIR/udev" ]; then
    tmpac="$(mktemp /tmp/libretro-autoconfig.XXXXXX.zip)"
    curl -fsSL --retry 3 "$AUTOCONFIG_URL" -o "$tmpac"
    unzip -q -o "$tmpac" "udev/*" -d "$AUTOCONFIG_DIR"
    rm -f "$tmpac"
fi

echo "[fetch-cores] fetching ${#CORES[@]} aarch64 cores -> $CORES_DIR (jobs=$JOBS)"

fetch_one() {
    local name="$1"
    local so="${name}_libretro.so"
    local dst="$CORES_DIR/$so"
    if [ -s "$dst" ]; then
        return 0
    fi
    local tmp
    tmp="$(mktemp "/tmp/core-${name}.XXXXXX.zip")"
    if curl -fsSL --retry 3 --connect-timeout 15 --max-time 300 "$BASE_URL/${so}.zip" -o "$tmp"; then
        if unzip -q -o "$tmp" -d "$CORES_DIR"; then
            chmod 0755 "$dst" 2>/dev/null || true
            rm -f "$tmp"
            echo "  [ok] $so"
            return 0
        fi
    fi
    rm -f "$tmp"
    echo "  [WARN] failed: $so" >&2
    return 1
}
export -f fetch_one
export CORES_DIR BASE_URL

printf '%s\n' "${CORES[@]}" | xargs -P "$JOBS" -I{} bash -c 'fetch_one "$@"' _ {}

count="$(find "$CORES_DIR" -maxdepth 1 -name '*_libretro.so' | wc -l)"
size="$(du -sh "$CORES_DIR" | awk '{print $1}')"
echo "[fetch-cores] done: $count cores in $CORES_DIR ($size)"
