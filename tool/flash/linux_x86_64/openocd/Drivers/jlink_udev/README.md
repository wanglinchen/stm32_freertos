# Linux：J-Link / OpenOCD 设备访问（udev）

Linux 没有"驱动包"这回事：内核 `usb` 子系统已经认设备，OpenOCD 经 libusb 打开 `/dev/bus/usb/...`，缺的只是 **udev 规则给的读写权限**。没装规则时的典型症状是 `Error: No J-Link device found` 或 `libusb_open failed: Permission denied`。

## 规则来源

- 首选 `contrib/60-openocd.rules`：**已经逐 PID 覆盖 J-Link（VID 1366）**——`0101–0108`、`1010–1018`、`1020`、`1051`、`1055`、`1061`，与 ST-Link `0483:` 在同一份文件里。装一次，两个探针都通。
- 备选 `99-jlink.rules`（本目录）：按 VID 一网打尽，适合只装 SEGGER 工具链、或 contrib 的 PID 列表对不上新型号（如 J-Link OB 定制型号）的机器。

## 安装

```bash
bash flash/openocd/linux_x86_64/Drivers/jlink_udev/install_udev.sh
```

脚本行为：有 `contrib/60-openocd.rules` 就装成 `/etc/udev/rules.d/99-stm32-openocd.rules`（与 ST-Link 那份同源同目标，重复执行幂等）；没有才退回本地 `99-jlink.rules` → `/etc/udev/rules.d/99-jlink.rules`。**需要 sudo。**

装完把用户加进 **plugdev**（RHEL 系用 **dialout**），重新登录后拔插探针：

```bash
sudo usermod -aG plugdev "$USER"
```

## 刷机怎么用

`flash.py` 不改代码，用仓库补的接口文件固定 SWD：

```bash
python3 flash/flash.py flash --interface interface/jlink_swd.cfg
python3 flash/flash.py debug-server --interface interface/jlink_swd.cfg
```

## 与 Windows 的差别

Windows 要额外换驱动（WinUSB），Linux 只要权限。但**回读固件两边都还缺**：`flash.py` 没有 `read/dump` 子命令，`program ... verify` 不落文件、也不与设备里的固件比对。补这块是代码改动。

## 相关文件

| 路径 | 作用 |
| --- | --- |
| `contrib/60-openocd.rules` | 上游规则，已含 J-Link 1366 |
| `Drivers/jlink_udev/99-jlink.rules` | 本仓库补充：按 VID 覆盖 |
| `Drivers/jlink_udev/install_udev.sh` | 安装入口（可 sudo 自提权） |
| `scripts/interface/jlink_swd.cfg` | 本仓库补充：SWD + 4 MHz |
| `libexec/libusb-1.0.so.0` | OpenOCD 的 libusb 运行时 |
