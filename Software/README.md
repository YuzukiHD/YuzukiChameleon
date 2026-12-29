# Yuzuki Chameleon 软件构建系统

从上游主线源码构建 Debian 13 (trixie) + GNOME 镜像。不使用 Tina SDK、Docker BSP 或社区固件仓库。

| 组件 | 版本（固定 commit 见 `config/versions.conf`） |
| --- | --- |
| TF-A | v2.16.0，无补丁 |
| U-Boot | v2026.10，`yuzukihd-chameleon_defconfig`，无补丁 |
| Linux | v7.4 + `patches/linux/` |
| 根文件系统 | Debian trixie arm64，GNOME 48 |

GNOME 3.x 系列只存在于已停止维护的旧版 Debian，这里用的是它的后续版本 GNOME Shell 48。

## 构建

```bash
make check          # 列出缺少的宿主机软件包
make boot           # BL31 + U-Boot
make kernel         # 内核 .deb
make rootfs         # 根文件系统（不需要 root，会提示设置用户密码）
make image          # out/chameleon-trixie-日期.img
```

下载、源码、中间文件和产物都在本目录的 `build/`、`dl/`、`out/` 下。唯一例外是 `make rootfs` 的临时 chroot：
免 root 模式下用户命名空间进不了家目录，所以放在 `/var/tmp`（磁盘，约需数 GB），结束后自动删除，
可用 `CHAMELEON_WORKDIR` 改位置。

`make rootfs` 可用的环境变量：`CHAMELEON_USER`（默认 `chameleon`）、`CHAMELEON_LANG`（如 `zh_CN.UTF-8`）、`CHAMELEON_PASSWORD`。

## 烧录

```bash
sudo dd if=out/chameleon-trixie-*.img of=/dev/sdX bs=4M conv=fsync status=progress
```

`/dev/sdX` 换成 TF 卡设备，写错会毁掉那块盘。首次启动会自动扩展根分区并生成 SSH 密钥。
装到 eMMC：从 TF 卡启动后运行 `sudo chameleon-install-emmc`（会清空 eMMC）。

串口控制台：40-pin 上的 PH0 (TX) / PH1 (RX)，115200 8N1。

## 模块状态

“已配置”表示驱动和设备树已就位，**尚未在实板上验证**。实板验证是用 FEL 把内核和最小 initramfs
加载到内存中做的，Debian 镜像本身还没有在板子上启动过。

| 模块 | 状态 | 来源 |
| --- | --- | --- |
| DRAM、PMIC AXP313A、eMMC | 实板验证 | 主线 |
| TF 卡 | 已配置 | 主线 |
| USB：3 个 Host + 1 个 Type-C 设备口 | 已配置 | 主线 |
| HDMI 显示 | 实板验证 | 在审补丁（DE33、H616 显示管线） |
| 复合视频 (CVBS，3.5 mm AV 口) | 实板验证（PAL 画面与颜色） | 本仓库 |
| 板载 XR829 Wi-Fi | 实板验证（STA 连接与传输；AP 只验证了启动） | 原厂驱动移植，`drivers/xr829/` |
| 板载 XR829 蓝牙 | 实板验证 BLE 扫描；发射和经典蓝牙未验证 | 本仓库 `drivers/xr829-bt/` |
| Mali-G31 (panfrost) | 已配置 | 主线驱动，本仓库在设备树中启用 |
| 百兆以太网 (AC300) | **回环测试没有 link，未解决** | 主线驱动，设备树由本仓库编写 |
| 3.5 mm 音频输出 | 已配置 | 主线 + 在审的时钟修复 |
| 视频硬解 (cedrus)、温控、调频、看门狗、RTC、加密引擎 | 已配置 | 主线 + 散热补丁 |
| 40-pin：I2C / SPI / UART / IR | 覆盖层 | 本仓库 `overlays/` |
| HDMI 音频 | 不支持 | 主线没有 H616 的 HDMI 音频驱动 |

风扇接口和电源灯是硬件直连，软件不可控。

### 复合视频

AV 口无法检测是否插线，接着 HDMI 时默认不启用。在 `/etc/default/chameleon-boot` 的 `CMDLINE` 里加
`video=Composite-1:720x576@50e`（NTSC 用 `720x480@60e`），然后执行 `sudo chameleon-update-extlinux` 并重启。

### XR829

Wi-Fi 驱动和 `xr829-btattach` 由 `make kernel` 打包成 `chameleon-xr829_*.deb`，固件在 `firmware/xr829/`。
已知问题：驱动内部的工作队列调用 cfg80211 时没有持有 wiphy 锁；为支持 AP 模式去掉了 P2P-device；
默认关闭省电模式（开启时吞吐只有 1–3 Mbit/s）。

## 40-pin 覆盖层

在板子上编辑 `/etc/default/chameleon-boot`，例如 `OVERLAYS="i2c0 uart5"`，然后：

```bash
sudo chameleon-update-extlinux && sudo reboot
```

| 名称 | 引脚 |
| --- | --- |
| `i2c0` | PI5 SCL, PI6 SDA |
| `i2c1` | PI7 SCL, PI8 SDA |
| `i2c4` | PH6 SCL, PH7 SDA |
| `uart4` | PI13 TX, PI14 RX |
| `uart5` | PH2 TX, PH3 RX |
| `spi1-spidev` | PH5 CS, PH6 CLK, PH7 MOSI, PH8 MISO |
| `ir` | PH10 |

`i2c4` 与 `spi1-spidev` 共用引脚，不能同时启用。

## 修改内核

`patches/linux/` 按序号应用。上游邮件列表的补丁保留原作者。

| 补丁 | 内容 |
| --- | --- |
| 0001–0005 | H616 PWM 控制器 v12 |
| 0006–0010 | drm/sun4i: update DE33 support v4 |
| 0011–0021 | drm/sun4i: Add H616 display pipeline support |
| 0022–0023 | H616 音频时钟修复 v2 |
| 0024 | H616 CPU cooling map |
| 0025 | H616 GPU bypass clock |
| 0026 | 本板以太网和 GPU |
| 0027–0030 | DE33 时钟与通道 CSC |
| 0031–0032 | 显示 IOMMU、Wi-Fi 唤醒中断 |
| 0033–0036 | 复合视频输出（DE33 YCbCr 混合、TCON 时钟源、电视编码器、设备树） |
| 0037 | 图层 blend mode |

改动方法：在 `build/src/linux` 里提交，再重新导出：

```bash
git -C build/src/linux format-patch --zero-commit -o "$PWD/patches/linux" 87b69755cfd30f028f8f8822a7f1ea88036f7d88
```

源码树里有未提交改动或自己的 commit 时，构建脚本不会重新检出覆盖它们（`FORCE=1` 强制丢弃）。
