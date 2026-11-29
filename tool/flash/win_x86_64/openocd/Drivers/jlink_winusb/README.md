# Windows：J-Link / OpenOCD 设备访问（WinUSB）

## 为什么这里没有可执行安装包

ST-Link 有 SEGGER 之外的选择——ST 官方 `stsw-link009_v3`（`dpinst_amd64.exe` + 已签名 INF），所以 `Drivers/stsw-link009_v3` 能整包落盘、`flash.py install-stlink-driver` 一键装。

J-Link 的情况相反，**不存在可以随仓库分发的驱动包**：

- OpenOCD 的 `jlink` 驱动是 libusb 实现，只认 **WinUSB / libusbK / libusb0** 这类用户态驱动；
- SEGGER 官方驱动（`SEGGER`、`JLinkCDC`、`usbser`）会独占探针，OpenOCD 一律 `Error: No J-Link device found`（本机实测，见下）；
- 想让 Windows 接受一个自写 INF，需要 `WHQL/EV 签名` 的 `.cat`，测试签名模式下也只能临时生效——这既超出仓库能承载的东西，也不该由构建脚本去碰。

因此本目录提供的是**判定脚本 + 操作说明**，不提供 `.inf` / `.exe`。

## 现状判定

```powershell
pwsh -File flash/openocd/win_x86_64/Drivers/jlink_winusb/check_jlink_binding.ps1
pwsh -File flash/openocd/win_x86_64/Drivers/jlink_winusb/check_jlink_binding.ps1 -Test
```

- 列出所有 `USB\VID_1366*` 设备（含已被 Zadig 换驱动的），打印其 `驱动服务`；
- `-Test` 再跑一次 `openocd -f interface/jlink_swd.cfg -f target/stm32f4x.cfg -c "init"`，输出里出现 SWD transport 且无 `No J-Link device found` 即通过。

本机历史实测（无探针 / 未换驱动）：

```
Warn : DEPRECATED: auto-selecting transport "jtag"
Error: No J-Link device found
```

## 修法：Zadig 换 WinUSB（唯一可行的自动路径）

1. 安装 SEGGER J-Link 软件（只为拿到驱动回滚能力与固件升级，不参与刷机）；
2. 插上 J-Link，运行 [Zadig](https://zadig.akeo.ie/)（3.x，自带已签名 libwdi 驱动）；
3. `Options → List All Devices`，下拉里选中 J-Link（VID 1366），目标驱动选 **WinUSB**；
4. `Replace Driver`，等设备重新枚举；
5. 复验：`check_jlink_binding.ps1 -Test`。

代价要说清楚：**换过之后 SEGGER 自家工具（J-Link Commander、Keil/IAR 的 J-Link 调试）会失效**，因为驱动已被替换。

回滚：设备管理器 → 该设备 → 卸载设备 → 勾选“删除此设备的驱动程序” → 拔插 → SEGGER 安装包会重新绑定官方驱动。

## 刷机怎么用

`flash.py` 不需要改代码，缺的只是「选 SWD + 定速度」的接口文件，已随本目录补齐：

```powershell
python flash\flash.py flash --interface interface/jlink_swd.cfg
python flash\flash.py debug-server --interface interface/jlink_swd.cfg
```

`interface/jlink_swd.cfg`（`flash/openocd/win_x86_64/scripts/interface/` 下）内容为
自包含三行：`adapter driver jlink` + `transport select swd` + `adapter speed 4000`（上游 `jlink.cfg` 已从仓库删除）。
上游 `jlink.cfg` 只有一行 `adapter driver jlink`，不选 transport 就会走 JTAG，在野火 F429 这种只接 SWD 的板子上必失败。

## 仍缺的能力（不在"文件"范畴）

驱动换好、`flash` 能跑，也只到「下载」这一步。`flash.py` 里**没有任何回读/校验路径**：`program ... verify` 是 OpenOCD 写完后的内部校验，不落文件、不与已连接设备里的固件做比对。要做"从设备回读固件"，还得在 `flash.py` 里补 `read/dump` 子命令（`dump_image`/`verify_image` 走 Tcl），并加 `--speed`、`--transport`、`--serial` 这类探针参数——那是代码改动，不是补文件。

## 相关文件

| 路径 | 作用 |
| --- | --- |
| `scripts/interface/jlink_swd.cfg` | 本仓库唯一 J-Link 接口脚本：驱动 + SWD + 4 MHz |
| `bin/libusb-1.0.dll` | OpenOCD 的 libusb 运行时，已在 |
| `Drivers/jlink_winusb/check_jlink_binding.ps1` | 绑定判定 |
