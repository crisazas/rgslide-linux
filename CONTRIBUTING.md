# Contributing to rgslide-linux

Thank you for helping improve mainline Linux on Anbernic Unisoc T820 (`ums9620_2h10`) handhelds.

## Slot Safety Rules

This project enforces a strict A/B slot convention:

- **Slot B (`boot_b`)** is reserved for the **known-good / release** image.
- **Slot A (`boot_a`)** is used for **development and testing** via `fastboot` or `mainline/scripts/usb-flash-slot-a.py`.

Always verify your target slot before flashing (`./tools/flash-rgslide.sh --mode fastboot --slot a --dry-run` or `fastboot getvar current-slot`). Never overwrite Slot B until an image has been verified across multiple cold boots.

## Repository Rules

- **English only on `main`:** All documentation, code, comments, and commit messages on `main` must be written in English.
- **Never commit proprietary dumps or build outputs.** `dump/`, `out/`, `third_party/`, `*.img`, and `*.pac` are gitignored on purpose.
- **Keep `SOURCES.md`, `MANIFEST.md`, and `THIRD-PARTY.md` up to date** whenever adding or updating a vendored tool, patch, or external build dependency.

## Pre-PR Verification Checklist

Before opening a pull request, run:

```bash
python3 -m compileall -q scripts tools mainline
bash -n tools/flash-rgslide.sh mainline/scripts/*.sh
for s in scripts/*.sh; do sh -n "$s"; done
sh -n mainline/initramfs/init
```

If you modify any kernel patch or out-of-tree module, verify a clean cross-build:

```bash
./mainline/scripts/fetch-sources.sh --mu300-only
./mainline/scripts/build-kernel.sh
./mainline/scripts/build-modules.sh rgslide_joypad
```

If you modify any Device Tree Blob (`.dtb`), verify it decompiles cleanly with `dtc -I dtb -O dts`.
