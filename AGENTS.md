# rgslide — Linux on the Anbernic RG Slide (T820, ums9620_2h10)

Pure mainline Linux (Linux 6.18 LTS + Debian 13 Trixie arm64 + Mesa Panfrost). No Android fallback remains: recovery requires restoring a Step 0 BROM backup.

## Target Device
- Anbernic RG Slide, Unisoc T820 SoC (`ums9620_2h10`). No microSD slot: all operations run via USB (`fastboot` for iterative dev testing, `spd_dump`/BROM for rescue and release flashing).
- Enter BROM mode: Hold the **Back button on the right side of the screen** while plugging in the USB-C cable.
- Force hard power-off: Hold **Vol-Down + Power** for ~10 seconds.
- A/B slot convention:
  - **Slot A (`boot_a`):** Active development and testing slot (`fastboot`).
  - **Slot B (`boot_b`):** Known-good / release installation (`misc.img` points to Slot B).

## Directory Structure
- `third_party/`: Pinned upstream dependency repositories and sources (see `SOURCES.md`).
- `dump/`: Local partition dumps and FDL binaries (ignored by git, never committed).
- `out/`: Build artifacts (ignored by git, never committed).
- `mainline/`: Kernel configuration, patch sets, out-of-tree modules, and Stage 2 systemd services.

## Operational Rules
- All code, documentation, scripts, and commit messages on `main` MUST be in English.
- Repository hygiene: The project root contains its own `.git`. Never run `git add` from the user's home directory.
- Subagents may edit files but **do not commit directly**: the git index is managed by a single coordinating agent.
- Verification: Run `python3 -m compileall -q scripts tools mainline` when touching Python scripts, and `dtc -I dtb -O dts` on modified device tree blobs.
- Before writing to partitions during iterative dev work, check `fastboot getvar current-slot` and ensure writes target Slot A so Slot B remains a bootable rescue image.
