# Yuzuki Chameleon software build system

Builds Debian 13 (trixie) images, with GNOME or as a server, from upstream mainline sources. It uses no Tina SDK, Docker BSP or community firmware repository.

| Component | Version (commits are pinned in `config/versions.conf`) |
| --- | --- |
| TF-A | v2.16.0, unpatched |
| U-Boot | v2026.10, `yuzukihd-chameleon_defconfig`, unpatched |
| Linux | v7.4 + `patches/linux/` |
| Root filesystem | Debian trixie arm64, GNOME 48 |

GNOME 3.x only exists in old, unsupported Debian releases, so this uses its successor, GNOME Shell 48.

## Building

```bash
make check          # list missing host packages
make boot           # BL31 + U-Boot
make kernel         # kernel .deb packages
make rootfs         # root filesystem (no root needed, asks for the user password)
make image          # out/chameleon-trixie-<date>.img
```

Downloads, sources, intermediate files and results stay in `build/`, `dl/` and `out/` in this directory. The one exception is the temporary chroot of `make rootfs`: without root, the user namespace cannot enter your home directory, so it lives in `/var/tmp` (on disk, several GB) and is removed when the script ends. `CHAMELEON_WORKDIR` moves it elsewhere.

For a server image without a desktop, pass `VARIANT=server` to both steps:

```bash
make rootfs VARIANT=server
make image VARIANT=server   # out/chameleon-trixie-server-<date>.img
```

It boots to a text console with SSH and NetworkManager (`nmcli` for Wi-Fi). Packages for both variants are in `rootfs/packages.list`, the desktop ones in `rootfs/packages-desktop.list`.

Environment variables for `make rootfs`: `CHAMELEON_USER` (default `chameleon`), `CHAMELEON_LANG` (e.g. `zh_CN.UTF-8`) and `CHAMELEON_PASSWORD`.

## Flashing

```bash
sudo dd if=out/chameleon-trixie-*.img of=/dev/sdX bs=4M conv=fsync status=progress
```

Replace `/dev/sdX` with your SD card. Picking the wrong device destroys that disk. The first boot grows the root partition and generates SSH host keys.
To install to eMMC, boot from the SD card and run `sudo chameleon-install-emmc` (this erases the eMMC).

Serial console: PH0 (TX) / PH1 (RX) on the 40-pin header, 115200 8N1.

## Hardware status

"Configured" means the driver and device tree are in place but have **not been tested on a board**. Board tests were done by loading the kernel and a minimal initramfs into RAM over FEL; the Debian image itself has not been booted on the board yet.

| Feature | Status | Source |
| --- | --- | --- |
| DRAM, AXP313A PMIC, eMMC | Tested | Mainline |
| SD card | Configured | Mainline |
| USB: 3 host ports + 1 Type-C device port | Configured | Mainline |
| HDMI display | Tested | Patches under review (DE33, H616 display pipeline) |
| Composite video (CVBS, 3.5 mm AV jack) | Tested (PAL picture and colours) | This repository |
| On-board XR829 Wi-Fi | Tested (station mode connect and transfer; AP mode only starts) | Ported vendor driver, `drivers/xr829/` |
| On-board XR829 Bluetooth | BLE scanning tested; transmit and Bluetooth Classic untested | This repository, `drivers/xr829-bt/` |
| Mali-G31 (panfrost) | Configured | Mainline driver, enabled in the device tree here |
| 100M Ethernet (AC300) | **No link in the loopback test, unresolved** | Mainline driver, device tree written here |
| 3.5 mm audio output | Configured | Mainline + clock fixes under review |
| Video decoder (cedrus), thermal, cpufreq, watchdog, RTC, crypto engine | Configured | Mainline + cooling patch |
| 40-pin: I2C / SPI / UART / IR | Overlays | `overlays/` |
| HDMI audio | Not supported | Mainline has no H616 HDMI audio driver |

The fan header and power LED are wired in hardware and cannot be controlled by software.

### Composite video

The AV jack cannot detect a cable, so composite output stays off while HDMI is connected. To turn it on, add `video=Composite-1:720x576@50e` (NTSC: `720x480@60e`) to `CMDLINE` in `/etc/default/chameleon-boot`, run `sudo chameleon-update-extlinux` and reboot.

### XR829

`make kernel` packages the Wi-Fi driver and `xr829-btattach` into `chameleon-xr829_*.deb`. The firmware is in `firmware/xr829/`.

Known limitations:

- The driver's work queues call into cfg80211 without holding the wiphy lock.
- The P2P-device interface was removed so that AP mode works.
- Power saving is off by default; with it on, throughput is only 1–3 Mbit/s.

## 40-pin overlays

On the board, edit `/etc/default/chameleon-boot`, for example `OVERLAYS="i2c0 uart5"`, then:

```bash
sudo chameleon-update-extlinux && sudo reboot
```

| Name | Pins |
| --- | --- |
| `i2c0` | PI5 SCL, PI6 SDA |
| `i2c1` | PI7 SCL, PI8 SDA |
| `i2c4` | PH6 SCL, PH7 SDA |
| `uart4` | PI13 TX, PI14 RX |
| `uart5` | PH2 TX, PH3 RX |
| `spi1-spidev` | PH5 CS, PH6 CLK, PH7 MOSI, PH8 MISO |
| `ir` | PH10 |

`i2c4` and `spi1-spidev` share pins and cannot be enabled together.

## Changing the kernel

The patches in `patches/linux/` are applied in order. Upstream patches taken from the mailing lists keep their original authors.

| Patches | Contents |
| --- | --- |
| 0001–0005 | H616 PWM controller v12 |
| 0006–0010 | drm/sun4i: update DE33 support v4 |
| 0011–0021 | drm/sun4i: Add H616 display pipeline support |
| 0022–0023 | H616 audio clock fixes v2 |
| 0024 | H616 CPU cooling map |
| 0025 | H616 GPU bypass clock |
| 0026 | Ethernet and GPU on this board |
| 0027–0030 | DE33 clocks and channel colour space converter |
| 0031–0032 | Display IOMMU, Wi-Fi wake interrupt |
| 0033–0036 | Composite output (DE33 YCbCr blending, TCON clock source, TV encoder, device tree) |
| 0037 | Plane blend modes |

To change the kernel, commit in `build/src/linux` and export the series again:

```bash
git -C build/src/linux format-patch --zero-commit -o "$PWD/patches/linux" 87b69755cfd30f028f8f8822a7f1ea88036f7d88
```

The build scripts do not check out over a source tree that has uncommitted changes or commits of its own; `FORCE=1` discards them.
