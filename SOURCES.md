# External Build Sources (`third_party/`)

`third_party/` is intentionally gitignored so external repositories and upstream binaries are not duplicated in this Git history. Every external dependency required to build the **Linux 6.18 LTS mainline** stack on `main` is pinned below and fetched automatically by [`mainline/scripts/fetch-sources.sh`](mainline/scripts/fetch-sources.sh).

## Required for Mainline Linux 6.18 LTS Builds

| Local Path | Upstream Source | Pinned Version / Commit | Purpose |
| :--- | :--- | :--- | :--- |
| `third_party/mu300-linux` | `https://github.com/dikeckaan/mu300-linux.git` | `833616a6c03a7c0245300c5946d98ec98b09bb94` | Base `ums9620` mainline kernel port (`upstream/port`, base patches, `wrap-image.py`, `mu300-mainline.config`, out-of-tree WCN/modem modules) |
| `out/mainline/mu300-audio-ref` *(auto-fetched by `build-modules.sh`)* | `https://github.com/dikeckaan/mu300-linux.git` | `b1f59b81ec9d7d7beee4db0a2fec669c07a4d5fb` | Linux 6.18 `sprd_audio` out-of-tree module port |
| `out/mainline/downloads/linux-6.18.60.tar.xz` *(auto-fetched by `build-kernel.sh`)* | `https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.18.60.tar.xz` | `6.18.60` (verified against `kernel.org` GPG `sha256sums.asc` + `.tar.sign`) | Upstream Linux 6.18 LTS kernel source |
| `third_party/busybox-aarch64/busybox` | Debian 13 (Trixie) `busybox-static` (`arm64`) | Static aarch64 binary (fetched by `fetch-sources.sh`) | Minimal userspace inside `mainline/initramfs/` (`initramfs-m0.cpio.lz4`) |

## Quick Fetch (Fresh Clone)

```bash
./mainline/scripts/fetch-sources.sh
```

This populates `third_party/mu300-linux` at its exact pinned commit and downloads a static `arm64` BusyBox binary into `third_party/busybox-aarch64/busybox`.

## Optional / Reference Repositories (Not Required to Build Mainline)

The following repositories were used as hardware or bootloader references during bring-up (and for the archived Stage 1 `5.4.233` build on [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4)):

| Local Path | Upstream URL | Pinned Commit | Notes |
| :--- | :--- | :--- | :--- |
| `third_party/rg-rotate-linux` | `https://github.com/beebono/rg-rotate-linux.git` | `94d2d273c20aeabec2b4c6b160e33e0c2d26dd41` | Origin of `tools/spd_dump` and Unisoc bring-up notes |
| `third_party/base618` | `https://github.com/thwonp/base618.git` | `a000e85cec148a09ff30fdb7c0e4fff458f1b7f1` | Unisoc T618 Linux reference |
| `third_party/UnisocBypass` | `https://github.com/TheGammaSqueeze/UnisocBypass.git` | `1d046241ec2c0e96cf3c55c7e18e88e74acbe2da` | UMS9620 bootloader/BROM reference |
| — *(cherry-picked patches)* | `https://github.com/robbyczgw-cla/pocket-ui-t820-linux.git` | `a309d5ab8185` / `5a3e5a174469` | Anbernic RG556 (`ums9620` / `ump9620`) mainline port by `@robbyczgw-cla`; origin of `mainline/patches/common/0019`–`0020` (PR #1) |
| `third_party/ES-DE` | `https://gitlab.com/es-de/emulationstation-de.git` | `50e4b600ae533d772bae3ff880d11a09b05dbe84` (`v3.5.0`) | ES-DE frontend source |
| `third_party/RetroArch` | `https://github.com/libretro/RetroArch.git` | `ad4e45ca091cdbe5b6d0e3b3b3e6a61fbd6172db` (`v1.22.2`) | RetroArch source |
