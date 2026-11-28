# rgslide-linux: Linux nativo en consolas Anbernic Unisoc T820 (RG Slide, RG406H, RG476H)

> **Idioma:** [English (README.md)](README.md) | Español
> *(Las notas técnicas en `docs/` y el historial de commits se mantienen en español.)*

> **Estado: Linux 6.18 LTS Mainline (`main`)** — Mesa Panfrost + DRM/KMS nativo (sin `libhybris`).
> El árbol anterior basado en el kernel stock `5.4.233` (`v0.9.2`, `libhybris` + PanVK) se conserva intacto en la rama [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4).

Distribución Linux nativa (Debian 13 Trixie arm64) para consolas portátiles con procesador **Unisoc T820 (`ums9620_2h10`)** de Anbernic (**RG Slide**, **RG406H** y **RG476H**), reemplazando Android por completo con un **kernel Linux 6.18 LTS mainline**, aceleración 3D libre con **Mesa Panfrost** (Mali-G57 a 680 MHz, sin `libhybris`), cambio de refresco 60/120 Hz nativo por DRM/KMS, EmulationStation Desktop Edition (ES-DE), RetroArch, audio ALSA de baja latencia, control de ventilador PWM, Wi-Fi, pantalla táctil, IMU y controles físicos con sensores Hall.

---

## Linux 6.18 LTS Mainline (`mainline/`) — Rama principal actual

Todo el desarrollo activo en `main` apunta a **Linux 6.18 LTS** (`mainline/`, ver [`mainline/README.md`](mainline/README.md) para los parches de kernel, scripts de compilación y registro completo de hitos):

* **Sin `libhybris` ni servicios de espacio de usuario de Android:** Sin `libGLES_mali.so`, sin `libtlspad.so` y sin demonios `binder`/`linker64`. Todo corre directamente sobre Debian 13 + Mesa Panfrost + DRM/KMS + ALSA.
* **Pantalla y GPU (Mali-G57 + UMS9620 DPU R6P0):**
  - Driver libre **Mesa Panfrost** (OpenGL 3.1 / GLES 3.1 en `/dev/dri/renderD128`) con DVFS de la Mali-G57 escalado a **680 MHz** (configurable vía `panfrost.sprd_dvfs_index`).
  - DRM/KMS nativo (`sprd-drm`, `/dev/dri/card1`) con cambio en caliente **60 / 120 Hz** (`rgslide-mainline-refresh`) aplicado al instante al salir del panel de control, más retroiluminación PWM (`64030000.pwm` + `pwm_bl`).
  - **ES-DE** fluido a **120 FPS** y **RetroArch** nativo lanzando núcleos libretro directamente sobre Mesa Panfrost.
* **Controles, táctil, vibración y movimiento:**
  - Módulo [`rgslide_joypad.ko`](mainline/modules/rgslide_joypad/rgslide_joypad.c) que alimenta las líneas de las palancas Hall (`adc-power-ctl1/3`, `amux-en`) y expone el ABI completo de 21 botones + 6 ejes (`retrogame_joypad`), junto con pantalla táctil FT8201P (`edt-ft5x06`), sensor del deslizador / volumen / encendido (`gpio-keys`) y vibración (`sc27xx:vibrator`).
  - Cargador del sensorhub CM4 en Python puro (`rgslide-mainline-imu`) sirviendo acelerómetro + giroscopio a 50 Hz por DSU/Cemuhook UDP (`127.0.0.1:26760`).
* **Audio, ventilación, energía y reposo:**
  - Audio por altavoces internos vía AGDSP + VBC v4 + códec UMP9620 (`rgslide-mainline-audio` + `rgslide-mainline-audiod` de baja latencia ~42 ms).
  - Ventilador PWM activo-bajo (`pwm-sprd` con `regs_shift=14` + habilitación `GPIO_121`) con 8 niveles (`auto`, `off`, `silent`, `low`, `medium`, `high`, `turbo`, `max`) desde el panel de control (`rgslide-ui`) y apagado inmediato al cerrar la consola (`rgslide-mainline-sleepd`).
  - Medidor de batería (`sc27xx-fgu`), cargador (`aw32257`) y soporte `s2idle` + despertar por `/dev/rtc0`.
* **Almacenamiento y conectividad:**
  - UFS nativo (`ufs-sprd`, 128 GB), Wi-Fi SDIO Marlin3 2.4/5 GHz (`wlan0` vía `rgslide-mainline-wpa.service`) y red/consola USB Gadget ECM (`10.55.0.2`) + ACM (`/dev/ttyACM0`).
  - **En progreso en 6.18:** Integración de Bluetooth `hci0` sobre `/dev/ttyBT0` (`sprdbt_tty` carga limpio; falta el servicio seguro de `rgslide-bt-init` / `rgslide-bt-proxy`). El VPU por hardware no tiene driver V4L2 upstream (libretro decodifica por software).

> **Nota sobre Stage 1 (`5.4.233`):** Las secciones inferiores y los directorios raíz (`scripts/`, `patches/`, `rootfs/`) corresponden a la línea heredada **Stage 1 (`5.4.233` + `libhybris` + PanVK)**, que se conserva en el repositorio (y archivada en [`legacy-5.4`](https://github.com/crisazas/rgslide-linux/tree/legacy-5.4)) para mantener reproducibles las imágenes de rescate `v0.9.x` en Slot B mientras se completa el empaquetado final de mainline.

---

## Dispositivos soportados

| Dispositivo | Pantalla | Refresco | Formato y Controles | Perfil |
| :--- | :--- | :--- | :--- | :--- |
| **Anbernic RG Slide** | 4.7" 1280x960 | Hasta 120 Hz | Deslizador con sensor Hall (`KEY_WAKEUP`), `retrogame_joypad` | `devices/rgslide` |
| **Anbernic RG406H** | 4.0" 960x720 | 60 Hz | Horizontal, sticks/gatillos Hall, LEDs RGB en sticks (`rg406h-leds`) | `devices/rg406h` |
| **Anbernic RG476H** | 4.7" 1280x960 | Hasta 120 Hz | Horizontal, sticks/gatillos Hall, multiplexor AMUX | `devices/rg476h` |

---

## Estado del proyecto: qué funciona y limitaciones conocidas

### Funcionando

* **Pantalla y aceleración 3D (GPU Mali-G57):**
  - Panel nativo (1280x960 o 960x720) con orientación correcta y hasta 120 Hz.
  - **Vulkan 1.3 (Linux nativo):** Driver libre **Mesa PanVK 26.3** (`libvulkan_panfrost.so`) comunicándose directo con `/dev/mali0` (`mali_kbase` JM v9) con presentación `VK_KHR_display` zero-copy sobre `/dev/dri/card0` (60/90/120 Hz, fijado al plano DRM `plane-0` / `zpos=0` para compartir el plano principal sin tapar ES-DE ni `rgslide-ui`) y WSI Wayland/X11 (`VK_KHR_wayland_surface`, `VK_KHR_xcb_surface`), sin `libhybris`, sin `tlspad` y sin blobs de Android. Al eliminar la espera heredada de 2 s por apertura JM en `kbase`, RetroArch con Vulkan arranca en ~0.75 s.
  - **OpenGL ES 2.0 / 3.x:** Aceleración mediante `libhybris` + blob Mali de fábrica + `libtlspad.so`, con reintento automático de `mali_kbase` en arranque en frío dentro de `gpu-prep`.
  - **ES-DE 3.5.0** y **RetroArch 1.22.2** corriendo nativos (RetroArch usa Vulkan + shaders `.slang` por `khr_display`, enrutado vía `rgslide-esde-retroarch` y `hotkey-launch.py`).
* **PortMaster e integración de Ports nativos:**
  - **PortMaster** integrado directamente en el sistema **Ports** de ES-DE (`/opt/tools/PortMaster`, `/roms -> /home/console/ROMs`, recarga automática de ES-DE al instalar/desinstalar juegos y autodescarga en imágenes limpias).
  - **`rgslide-python3` (`tools/pytls/`):** Lanzador mínimo de Python 3.13 que reserva los primeros 512 bytes del TLS estático del ejecutable principal y carga `libpython3.13.so.1.0` dinámicamente, resolviendo la colisión entre `_Py_tss_tstate` y `TLS_SLOT_OPENGL` (`TPIDR_EL0 + 0x18`) de Mali.
  - **`SDL2-hybris` + `gptokeyb`/`gptokeyb2`:** Compilado con `libudev` (`HAVE_LIBUDEV_H=1`) para detección automática en caliente de teclados/ratones virtuales `uinput` y periféricos USB/Bluetooth, junto con el mapeo exacto de doble GUID para `retrogame_joypad` (`rgslide-gamecontrollerdb.txt`).
  - **Runtimes SquashFS y Westonpack con aceleración GPU:** Montaje transparente de `.squashfs` vía `squashfuse` (`/usr/sbin/mount.squashfs`) y reemplazo nativo de **Westonpack** (`rgslide-westonwrap.sh`) usando Weston 14 de Debian (`drm` + `pixman`, `WESTON_DISABLE_ATOMIC=1`, `kiosk-shell`, `XWayland`, `scale=2` y `seatd` con `SEATD_VTBOUND=0`) con **aceleración GPU Mali-G57 para juegos X11/OpenGL** vía Mesa Zink + PanVK (`PANVK_KBASE_DRI3=0`, `LIBGL_KOPPER_DRI2=1`, OpenGL 4.2 Core/Compat y GLES 3.1 sobre X11 MIT-SHM; fallback opcional `RGSLIDE_WESTON_SW=1` a `llvmpipe`).
  - **Motor AGS nativo (`rgslide-ags`):** Adventure Game Studio v3.6.3.17 compilado con OpenGL ES 2.0 nativo (`AGS_OPENGL_ES2=1`) corriendo directo sobre la GPU Mali-G57 vía `SDL2-hybris` (sin Weston) para los ports de motor AGS.
* **Decodificador de vídeo por hardware (VPU Unisoc T820):**
  - Drivers VPU/JPEG del kernel de fábrica (`vpu.ko`, `jpg.ko`) cargados de forma segura tras la GPU mediante `rgslide-vpu.service` (`/usr/local/sbin/rgslide-vpu-prep`, `/dev/sprd_vsp`, `/dev/vpu_enc0`, `/dev/vpu_enc1`, `/dev/sprd_jpg`).
  - **`rgslide-vpu` (`tools/vpu/rgslide-vpu.c`, `scripts/build-vpu.sh`):** Puente nativo arm64 de decodificación de vídeo por hardware que carga los decodificadores OMX de 64 bits de fábrica (`libomx_avcdec_hw_sprd.so`, `libomx_hevcdec_hw_sprd.so`, `libomx_vp9dec_hw_sprd.so`, `libomx_vpxdec_hw_sprd.so`, `libjpeg_hw_sprd.so`) vía `libhybris` + buffers DMA-BUF `/dev/ion` en la IOMMU del VPU. Verificado bit a bit contra decodificación software FFmpeg en 1080p H.264 (~75 FPS) y 1080p H.265/HEVC (~160 FPS).
* **Audio:**
  - Altavoces estéreo y jack de 3.5 mm vía códec Unisoc UMP9620 (`snd_soc_sprd_codec_ump9620`).
  - Ordenación `softdep` de reguladores (`rgslide-audio.conf`) mitigando estática/chasquidos (`DPOP`) al arrancar.
  - Silencio real al llegar a volumen 0 mediante atenuación digital VBC (`VBC DAC0 DG Set 127 127`, sin detener el reloj IIS/AGDSP); demonio ALSA (`rgslide-audiod`) con contrapresión en la FIFO a 48 kHz reales, recuperación automática si `hw_ptr` se atasca y drenaje sin bloqueos para sonidos de interfaz, RetroArch y juegos SDL2/OpenAL/MojoAL/FMOD.
* **Controles, deslizador y modo reposo (standby):**
  - Mando integrado (`retrogame_joypad`, `/dev/input/event3`) mapeado y calibrado.
  - **Pantalla táctil (`fts_ts`):** Soporte multi-touch nativo integrado en RetroArch (`UDEV_TOUCH_SUPPORT`), filtrando el nodo fantasma `virtual_gamepad` y enlazando los toques a dispositivos de puntero (`RETRO_DEVICE_POINTER`, lápiz táctil de NDS, pistolas de luz y navegación en menús XMB).
  - Vibración (rumble) nativa en juegos: el driver `udev` de RetroArch está parcheado para enlazar `retrogame_joypad` con `sc27xx:vibrator` (16 efectos FF) sin demonios adicionales.
  - Botones físicos de volumen (`/dev/input/event0`) integrados con `rgslide-hotkeyd` y `rgslide-volume`.
  - Sensor Hall del deslizador (`KEY_WAKEUP`) y pulsación corta del botón Power activan reposo instantáneo (`rgslide-sleepd`): apaga retroiluminación (`brightness=0`), pausa (`SIGSTOP`) ES-DE y RetroArch a mitad de juego y reduce las CPUs a `powersave`; al abrir o volver a pulsar reanuda de inmediato.
  - Sensores de movimiento: el sensorhub del CM4 (`rgslide-ch`) alimenta un servidor UDP DSU/Cemuhook bajo demanda (`rgslide-imud`, `127.0.0.1:26760`) con datos reales de acelerómetro (handle 1) y giroscopio calibrado (handle 4, 50 Hz, deg/s), con coste de CPU nulo en reposo.
  - DisplayPort USB-C: `eglplatform_drm` prefiere un conector DP/HDMI conectado sobre el panel interno y `rgslide-dpd` gestiona el hotplug. **Sin probar con un monitor real** (solo se verificó el retorno al panel interno).
  - Rescate rápido de un solo toque (`Select + Home`, 200 ms) y menú rápido en pantalla (`rgslide-ui`, EN/ES) con cierre forzado a ES-DE tanto en RetroArch como en ports de PortMaster (cerrando limpiamente `gptokeyb`/`weston` y desmontando montajes `squashfuse` temporales en `/tmp`).
* **Conectividad:**
  - **Wi-Fi:** 2.4 / 5 GHz con DHCP automático (`systemd-networkd`).
  - **Bluetooth:** Inicialización (`rgslide-bt-init`), `bluetoothd` y asistente de emparejamiento (`rgslide-bt-pair`).
  - **USB:** Red USB Gadget (`rndis` / `cdc_ether`) para SSH y desarrollo (`console@10.55.0.2`).
* **Sistema:**
  - Base Debian 13 (Trixie) arm64 mínima.
  - Coprocesador CM4 mantenido vivo (`rgslide-cm4-prep`) para evitar el reinicio por watchdog a los ~284 s.
  - Persistencia del reloj RTC (`sc27xx-rtc`) + sincronización automática SNTP (`rgslide-clock`) con respaldo en `/var/lib/rgslide/lasttime`.
  - Sincronización dinámica de idioma (inglés / español) entre ES-DE y el menú Tools, más selector persistente de zona horaria.

### Limitaciones conocidas y deuda abierta

* **Suspensión profunda a nivel de kernel (`mem` / `s2idle`):**
  - Implementada mediante reposo instantáneo en espacio de usuario (`rgslide-sleepd`), ya que la suspensión del kernel stock 5.4 (`mem`/`s2idle`) se cuelga en los callbacks de gestión de energía de Unisoc (`sprd_pcm_pm_notifier`) al tener la pila de audio y DRM activa.
* **Salida de vídeo externa (USB-C DisplayPort / HDMI Alt Mode):**
  - Sin probar con un monitor externo real (existen hooks de hotplug en `eglplatform_drm` / `rgslide-dpd`, pero solo se ha verificado el retorno al panel interno; no asumir que DP/HDMI funciona).
* **Mezcla ALSA:**
  - Enrutada actualmente a través de `rgslide-audiod` en lugar de mezcla ALSA multicliente directa.

---

## Deuda técnica y compromisos de arquitectura

Antes de flashear o contribuir, ten en cuenta los mecanismos frágiles sobre los que opera actualmente la pila gráfica:

1. **Parche frágil de ABI TLS (`libtlspad.so`):**
   - `tools/tlspad/` reserva un bloque `__thread char[512]` alineado a 64 bytes al inicio del TLS estático para evitar colisiones con los offsets de TLS de Bionic que `libGLES_mali.so` accede directamente (`[tp+0x00..0x70]`). Depende estrictamente del orden de `LD_PRELOAD`; tal como advierte [`docs/quirks.md`](docs/quirks.md), la regla TLS **no es fiable** frente a cambios de orden o nuevas bibliotecas.
2. **Cuatro servicios Android vivos bajo `linker64`:**
   - `servicemanager`, `vndservicemanager`, `hwservicemanager` y `android.hardware.graphics.allocator@4.0-service` deben seguir activos bajo `linker64` (uid `1000`) para que el blob Mali asigne buffers `gralloc`.
3. **Límite de un único DRM master:**
   - Solo un proceso puede poseer DRM master a la vez. ES-DE se compila con `DEINIT_ON_LAUNCH=ON` para liberar DRM antes de lanzar RetroArch o `rgslide-ui`.
4. **Kernel 5.4.233 de fábrica (sin mainline ni Mesa Panfrost GLES):**
   - Se utiliza el kernel Android 5.4.233 de fábrica con módulos propietarios de Unisoc/Anbernic (`mali_kbase`). Aunque **Vulkan 1.3** funciona mediante el driver libre **Mesa PanVK 26.3** directamente sobre `/dev/mali0` (`mali_kbase`), **NO hay Mesa Panfrost (OpenGL ES) ni kernel mainline todavía**: toda la pila OpenGL ES (ES-DE, `rgslide-ui`, núcleos GLES) sigue dependiendo de `libhybris` + el blob propietario de Arm Mali.

---

## Credenciales por defecto y superficie de red

Las imágenes precompiladas incluyen valores de fábrica pensados para desarrollo:

- **Usuario:** `console` / contraseña `console` (con `sudo`)
- **Root:** contraseña `root` (`PermitRootLogin prohibit-password` en `sshd_config`)
- **Servicios activos al arrancar:** `sshd` y red USB RNDIS (`10.55.0.2`).

**Recomendación:** Cambia las contraseñas de `console` y `root` tras el primer arranque (`passwd` y `sudo passwd root`) y configura autenticación por clave SSH si vas a conectar la consola a redes Wi-Fi no confiables.

---

## Guía de flasheo

### **PASO 0 — COPIA DE SEGURIDAD OBLIGATORIA ANTES DE FLASHEAR**

**Flashear `rgslide-linux` sobrescribe `userdata` y reemplaza Android/GammaOS por completo. NO hay arranque dual.**

**Antes de ejecutar el flasher en una consola de fábrica, DEBES volcar tus particiones originales por BROM** (usando `scripts/dump-min.sh` o `tools/spd_dump`), o asegurarte de tener el firmware oficial de fábrica de Anbernic desde la [página oficial de descargas de Anbernic](https://win.anbernic.com/download/) para poder restaurarla por BROM. **Sin el volcado de fase 0 ni el firmware oficial, no hay vuelta atrás a Android/GammaOS.**

### Convención unificada de slots A/B

Este proyecto mantiene una única convención de slots en todo el repositorio (`README.md`, `README.es.md`, `AGENTS.md`, `tools/flash-rgslide.sh` y las releases):

- **Slot B (`boot_b`):** **Último arranque bueno / instalación de release.** Los paquetes de release BROM escriben `boot_b`, `misc` (apuntando al Slot B) y `userdata`.
- **Slot A (`boot_a`):** **Pruebas e iteración de desarrollo.** Al compilar y probar cambios por `fastboot`, se escribe en Slot A para preservar el Slot B bueno.

### Flashear una release precompilada (BROM -> Slot B)

Los paquetes de release BROM autónomos (`.tar.zst`, menos de 800 MB cada uno) incluyen el script de flasheo auditable (`flash.sh` / `flash-rgslide.sh`) y cargadores BROM de fábrica:

- **Anbernic RG Slide:** `rgslide-linux-brom-v0.9.2.tar.zst`
- **Anbernic RG406H:** `rg406h-linux-brom-v0.9.2.tar.zst`
- **Anbernic RG476H:** `rg476h-linux-brom-v0.9.2.tar.zst`

1. Descomprime el archivo `.tar.zst` en un PC Linux x86_64 y verifica `SHA256SUMS`:
   ```bash
   tar -xvf rg*-linux-brom-v0.9.2.tar.zst
   cd rg*-brom-flasher
   ```
2. Previsualiza exactamente qué se va a escribir sin tocar la consola:
   ```bash
   ./flash.sh --dry-run   # (o ./flash-rgslide.sh --dry-run)
   ```
3. Apaga tu consola por completo (`Vol-Down + Power` si estuviera colgada).
4. Mantén pulsado el botón **Back** y conecta el cable USB-C al PC.
5. Ejecuta el flasher (escribe `boot_b`, `misc` y `userdata`, pidiendo confirmación `FLASH`):
   ```bash
   sudo ./flash.sh
   ```

### Iterar en desarrollo (Fastboot -> Slot A)

Para probar una nueva imagen compilada sin tocar el Slot B de respaldo:

```bash
fastboot flash boot_a out/boot-<dispositivo>.img
fastboot flash userdata out/rootfs-<dispositivo>-v0.9.2.ext4
fastboot reboot
```

---

## Compilación desde el código fuente

El flujo de construcción permite la compilación cruzada completa de todo el espacio de usuario (Debian 13 Trixie arm64, libhybris, Mesa PanVK, SDL2-hybris, ES-DE, RetroArch y demonios propios) en un PC host x86_64 o aarch64.

### Requisitos previos (PC Host)

- **Sistema operativo:** Linux x86_64 o aarch64 (Ubuntu 22.04+ o Debian 12+ recomendado).
- **Paquetes base:**
  ```bash
  sudo apt-get install -y build-essential debootstrap qemu-user-static binfmt-support \
    e2fsprogs cmake ninja-build gcc-aarch64-linux-gnu g++-aarch64-linux-gnu \
    device-tree-compiler android-sdk-libsparse-utils python3 python3-mako python3-yaml \
    bison flex glslang-tools docker.io
  ```
- **Android NDK:** NDK r29 o r27 (ruta de búsqueda por defecto: `~/Android/Sdk/ndk/29.0.14206865` o definir `NDK=/ruta/al/ndk`).
- **Docker:** Configurado con permisos para tu usuario actual (`sudo usermod -aG docker $USER`). Docker se utiliza para aislar compilaciones cruzadas en contenedores (`rgslide-build:trixie` y `debian:trixie`).
- **Módulos / clones de terceros:**
  Asegúrate de contar con los repositorios en `third_party/` (ver `third_party/SOURCES.md`):
  - `third_party/libhybris`
  - `third_party/android-headers-13`
  - `third_party/panvk-kbase-android`
  - `third_party/ES-DE`
  - `third_party/RetroArch`
  - `third_party/busybox-aarch64`
- **Volcados de particiones de fábrica:**
  Un volcado de las particiones de fábrica de tu propia RG Slide en `dump/` (obtenido mediante `scripts/dump-min.sh` o volcado BROM):
  - `dump/android/root/` (árboles vendor/system extraídos con `scripts/extract-android-bits.sh`)
  - `dump/android/mali/` (`libGLES_mali.so`, `vulkan.ums9620.so`, `gralloc.default.so`)
  - `dump/boot/` (`boot_a.img`, kernel y ramdisk extraídos)
  - `dump/live/dlkm/` (módulos de fábrica del kernel 5.4.233)
  - `out/wifi-fw/` (firmware Wi-Fi/BT Unisoc Marlin3)

### Secuencia de compilación paso a paso

1. **Compilar el rootfs base Debian 13:**
   ```bash
   ./scripts/build-rootfs.sh --no-image
   ```
   Genera el árbol Debian mínimo en `out/rootfs`.

2. **Compilar libhybris (capa de compatibilidad Android):**
   ```bash
   ./scripts/build-libhybris.sh
   ./scripts/build-libhybris-glvnd.sh
   ```
   Compila los controladores estándar y vendor GLVND (`libEGL_libhybris.so`, `libGLESv2_libhybris.so`, `eglplatform_drm.so`) en `out/hybris-root` y `out/hybris-glvnd-root`.

3. **Compilar Mesa PanVK (driver Vulkan 1.3 nativo):**
   ```bash
   ./scripts/build-panvk.sh
   ```
   Compila Mesa 26.3 PanVK con soporte Valhall v9 JM (`mali_kbase`), `VK_KHR_display` y WSI Wayland/X11 dentro del contenedor Docker, generando `out/panvk-dist/libvulkan_panfrost.so`.

4. **Compilar SDL2 con soporte hybris DRM (`libudev` + ALSA):**
   ```bash
   ./scripts/build-sdl2-hybris.sh
   ```
   Compila SDL2 2.32.4 parcheado con el backend `hybris` (verificando `HAVE_LIBUDEV_H=1` y `SDL_AUDIO_DRIVER_ALSA=1`) en `out/sdl2-hybris-root`.

5. **Compilar EmulationStation Desktop Edition (ES-DE):**
   ```bash
   ./scripts/build-esde.sh
   ```
   Compila ES-DE 3.5.0 con soporte GLES 3.0 enlazado contra SDL2-hybris, instalando en `out/esde-root/opt/es-de`.

6. **Compilar RetroArch, núcleos Libretro, decodificador VPU y utilidades de PortMaster (`rgslide-python3`, `rgslide-ags`, `rgslide-vpu`):**
   ```bash
   ./scripts/build-retroarch.sh
   ./scripts/build-rgslide-python3.sh
   ./scripts/build-ags.sh
   ./scripts/build-vpu.sh
   ```
   Compila RetroArch 1.22.2 (con Vulkan nativo, contexto hybris y puente de vibración física), `out/rgslide-python3` (lanzador Python 3.13 seguro frente a TLS para PortMaster), `out/rgslide-ags` (AGS 3.6.3.17 con OpenGL ES 2.0 nativo en Mali-G57) y `out/rgslide-vpu` (decodificador de vídeo por hardware del T820). Los núcleos libretro adicionales se ubican en `out/extra-cores/` y sus archivos info en `out/extra-cores-info/`.

7. **Ensamblar la imagen final de Rootfs (por dispositivo):**
   ```bash
   # Para RG Slide (por defecto)
   DEVICE=rgslide ./scripts/build-full-rootfs.sh out/rootfs-rgslide-v0.9.2.ext4

   # Para RG406H
   DEVICE=rg406h ./scripts/build-full-rootfs.sh out/rootfs-rg406h-v0.9.2.ext4

   # Para RG476H
   DEVICE=rg476h ./scripts/build-full-rootfs.sh out/rootfs-rg476h-v0.9.2.ext4
   ```
   Integra todos los componentes, overlays específicos (`devices/<dispositivo>/overlay/`), firmware, drivers Mali, servicios systemd (`rgslide-sleep`, `rgslide-ch`, `rgslide-imu`, `rgslide-vpu`, `rgslide-dp`, etc.), configuraciones de ES-DE y produce el sistema ext4 final arrancable.

8. **Empaquetar imagen de arranque (boot por dispositivo):**
   ```bash
   DEVICE=<dispositivo> ./scripts/pack-boot.sh out/boot-<dispositivo>.img
   ```

9. **Flashear al Slot A de pruebas por Fastboot:**
   ```bash
   fastboot flash boot_a out/boot-<dispositivo>.img
   fastboot flash userdata out/rootfs-<dispositivo>-v0.9.2.ext4
   fastboot reboot
   ```

---

## Licencias, oferta de fuentes GPL y transparencia sobre blobs propietarios

- **Código original:** Licencia **MIT** — ver [`LICENSE`](LICENSE).
- **Atribuciones de terceros y oferta de código fuente GPLv3:** Ver [`NOTICE`](NOTICE) y [`THIRD-PARTY.md`](THIRD-PARTY.md) (incluye los commits exactos, parches locales y enlaces a los tarballs de fuentes de **RetroArch 1.22.2**, núcleos **libretro**, **ES-DE 3.5.0**, **libhybris**, **SDL2** y herramientas de AOSP).
- **Manifiesto de hashes y versiones:** Ver [`MANIFEST.md`](MANIFEST.md).
- **Aviso sobre blobs propietarios:**
  - Este **repositorio Git** **no** contiene blobs propietarios ni firmware (`dump/` y `out/` están en `.gitignore`).
  - Los **paquetes de release precompilados** (`rgslide-linux-brom-*.tar.zst`) **SÍ redistribuyen** binarios propietarios extraídos del firmware de fábrica de la RG Slide dentro de `userdata.ext4` (`/opt/android` con `libGLES_mali.so` de ~43 MB, bibliotecas vendor/bionic, módulos del kernel 5.4.233, firmware Wi-Fi/BT) así como `boot.img` y `fdl1`/`fdl2`. Su redistribución es no oficial, únicamente para uso personal e interoperabilidad en hardware RG Slide propiedad del usuario, sin licencia explícita de Arm, Unisoc ni Anbernic.
