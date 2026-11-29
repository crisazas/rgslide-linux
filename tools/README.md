# tools — Boot Image, Flashing & On-Screen UI Utilities

Utilities invoked from the repository root (`tools/...`), writing artifacts to `out/`.

## Vendored Flashing & Image Tools

Exact SHA-256 checksums and pinned upstream commits are tracked in [`MANIFEST.md`](../MANIFEST.md).

| Tool | Purpose |
| :--- | :--- |
| `flash-rgslide.sh` | Safe BROM/fastboot flasher with `--dry-run`, device/slot checks, and confirmation |
| `mkbootimg` / `mkbootimg.py` + `gki/` | Android boot image v4 packer (used by `mainline/scripts/pack-boot.sh`) |
| `unpack_bootimg` / `unpack_bootimg.py` | Android boot image unpacker |
| `avbtool.py` | Android Verified Boot inspection/signing utility (`avbtool 1.3.0`) |
| `lpunpack` | Dynamic partition (`super.img`) extractor |
| `spd_dump` | Static x86_64 Unisoc BROM flasher (used by `mainline/scripts/brom-flash-slot-a.sh` and `flash-rgslide.sh`) |

## Native Console Utilities

| Path | Purpose |
| :--- | :--- |
| `rgslide-ui/` | Native SDL2 on-screen control panel and quick settings overlay (`rgslide-ui.c`, `lang.h`, `stb_truetype.h`) |
| `es-sounds/nav.wav` | UI navigation sound effect |
| `udev/` | Host udev rule and NetworkManager profile for the `10.55.0.2` USB gadget link |
