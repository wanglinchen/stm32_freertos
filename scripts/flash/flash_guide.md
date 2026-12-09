# 刷机与调试连接指南（`scripts/flash/`）

`flash.py` 是刷机、GDB 服务器和 STM32CubeProgrammer 的统一入口。刷写优先走工程内 OpenOCD，CubeProgrammer 只作为 ST-Link 等探针的补充入口。

## 1. 首次准备

```powershell
# 编译出 ELF
python scripts/build/build.py build

# 安装工程内 OpenOCD（默认只装当前系统）
python scripts/flash/flash.py install-openocd
```

OpenOCD 安装位置：

```text
tool/flash/win_x86_64/openocd/
tool/flash/linux_x86_64/openocd/
```

下载缓存放在 `tool/.cache/`。需要一次装两套时：

```powershell
python scripts/flash/flash.py install-openocd --all-platforms
```

## 2. 刷写固件

最常用：

```powershell
# ST-Link（默认）
python scripts/flash/flash.py flash

# 野火 FireDAP / CMSIS-DAP
python scripts/flash/flash.py flash --probe dap
```

指定 ELF：

```powershell
python scripts/flash/flash.py flash out/userdebug/objects/target/stm32f429_20261130_V18.elf --probe dap
```

不写 `flash` 子命令、直接传 ELF 也会按刷机处理：

```powershell
python scripts/flash/flash.py out/userdebug/objects/target/stm32f429_20261130_V18.elf --probe dap
```

默认镜像来自 `project/project-info.json` 的 `project_name`，当前是：

```text
out/userdebug/objects/target/stm32f429_20261130_V18.elf
```

注意：`flash.py` 默认取 **userdebug** 档；要刷 `user` 档必须显式传路径：

```powershell
python scripts/flash/flash.py flash out/user/objects/target/stm32f429_20261130_V18.elf --probe dap
```

### 探针参数

| 参数 | 含义 |
|---|---|
| `--probe stlink` | 默认，使用 `interface/stlink_swd.cfg` |
| `--probe dap` | CMSIS-DAP，使用 `interface/cmsis-dap.cfg`，自动切 SWD |
| `--interface PATH` | 直接覆盖接口脚本，优先于 `--probe` |
| `--target PATH` | OpenOCD 目标脚本，默认 `target/stm32f4x.cfg` |

OpenOCD 实际执行的是：

```text
program <elf> verify reset exit
```

正常输出应包含：

```text
Programming Finished
Verified OK
Resetting Target
```

任一步失败，脚本以非 0 退出。

## 3. 回读

```powershell
# 野火 DAP：读整片，按镜像内版本号自动命名
python scripts/flash/flash.py readback --probe dap

# 只读前 256 KB；地址/长度也可用位置参数
python scripts/flash/flash.py readback --probe dap --size 0x40000
python scripts/flash/flash.py readback release/readback/2026-12-01/stm32f429_20261130_V18.bin --probe dap
```

省略输出路径时：

1. 先写 `out/tmp/readback_<时间戳>.bin`
2. 扫描镜像里的 `.fw_version` 段：`FMLVER:<项目名>|<YYYYMMDD_VNN>|<日期>`
3. 改名为 `release/readback/<回读日期>/<项目名>_<版本号>.bin`

因此文件名取的是**板上实际运行的固件**版本，不是本地构建记录。镜像里没有 `FMLVER` 记录时，自动命名会报错；显式给出输出路径则保留原名并提示。`--dry-run` 只打印 OpenOCD 命令。

## 4. GDB 服务器

```powershell
python scripts/flash/flash.py debug-server
python scripts/flash/flash.py debug-server --probe dap
```

`debug` 是 `debug-server` 的别名。启动后：

- GDB 端口：`3333`
- Telnet 端口：`4444`

GDB 侧常用命令：

```gdb
target extended-remote :3333
monitor reset halt
```

## 5. 环境与驱动

```powershell
# 查看工具链 + OpenOCD 环境，可直接注入当前 PowerShell
python scripts/flash/flash.py set-buildenv --print powershell | Invoke-Expression

# 只检查
python scripts/flash/flash.py set-buildenv --check

# ST-Link 驱动
python scripts/flash/flash.py install-stlink-driver
```

Windows 下 `install-stlink-driver` 安装 WinUSB（`Drivers/stsw-link009_v3`）；Linux 下安装 udev 规则（`Drivers/stlink_udev` 与 `contrib/60-openocd.rules`）。

## 6. STM32CubeProgrammer（`cube`）

只支持 ST-Link、J-Link、UART、DFU 等连接，**不支持 CMSIS-DAP / 野火 DAP**。DAP 请用：

```powershell
python scripts/flash/flash.py flash --probe dap
python scripts/flash/flash.py readback --probe dap
```

常用子命令：

```powershell
# 版本与探针列表
python scripts/flash/flash.py cube version
python scripts/flash/flash.py cube list

# 刷 ELF（默认写完复位并校验）
python scripts/flash/flash.py cube flash app.elf

# 刷 BIN 必须给起始地址
python scripts/flash/flash.py cube flash app.bin 0x08000000

# 写完后不复位
python scripts/flash/flash.py cube flash app.elf --no-reset

# 读回，默认 0x08000000 起 0x100000 字节
# 省略输出路径时先读回临时文件，再按镜像内版本号命名
python scripts/flash/flash.py cube readback
python scripts/flash/flash.py cube readback release/readback/2026-11-30/stm32f429_20261130_V17.bin
python scripts/flash/flash.py cube readback release/readback/2026-11-30/stm32f429_20261130_V17.bin 0x08000000 0x80000

# 擦除（不可逆）
python scripts/flash/flash.py cube erase --all --yes
python scripts/flash/flash.py cube erase --sectors 0,1,2 --yes

# 只打印底层命令，不执行
python scripts/flash/flash.py cube erase --all --dry-run
```

连接参数：

| 参数 | 默认 | 含义 |
|---|---|---|
| `--port` | `SWD` | 连接端口 |
| `--mode` | `UR` | under reset |
| `--reset` | `HWrst` | 硬件复位；可选 `SWrst` / `Crst` |

CubeProgrammer 不在工程目录时，可通过 `STM32_CUBEPROG_ROOT` 或 `STM32_PROGRAMMER_CLI` 指定。

`cube readback` 省略输出路径时，版本号**从回读出来的镜像里读**，不看构建记录：

```text
1. 先写到 out/tmp/readback_<时间戳>.bin
2. 扫描镜像里的 `.fw_version` 段：`FMLVER:<项目名>|<YYYYMMDD_VNN>|<日期>`
3. 改名为 release/readback/<回读日期>/<项目名>_<版本号>.bin
例: release/readback/2026-11-30/stm32f429_20261130_V17.bin
```

因此回读文件的名字与目标上实际运行的固件一致（哪怕本地已经重新 build 过）。
镜像里没有 `FMLVER` 记录（旧固件）时，自动命名会报错；显式给出输出路径则保留原名并提示。
回读记录由 `scripts/flash/flash.py` 内的 `read_version_record()`（源实现曾是 `scripts/common/fw_image.py`）解析，表述固定，改字段要同步改 `fml/core/src/fml_version.c` 与 `scripts/build/build.py` 里同名解析。

## 7. 常见问题

| 现象 | 处理 |
|---|---|
| `未找到 OpenOCD` | 先跑 `python scripts/flash/flash.py install-openocd` |
| `固件不存在` | 先跑 `python scripts/build/build.py build`，或传正确 ELF 路径 |
| ST-Link 连不上 | 检查 SWD 接线；Windows 跑 `install-stlink-driver`；Linux 检查 udev |
| DAP 连不上 | 确认 `--probe dap`；检查 SWDIO/SWCLK/GND/3V3；必要时降低 SWD 时钟 |
| `target was in unknown state` | 常见于目标正跑在低功耗/异常状态，OpenOCD 仍可 halt 后继续；若反复出现先查供电与复位脚 |
| `CubeProgrammer 找不到 CLI` | 安装 CubeProgrammer，或设置 `STM32_CUBEPROG_ROOT` |
| 想同时看串口输出 | `flash.py` 不读串口；串口验证用 `scripts/test/test.py` 或串口终端（当前板载 CH340 为 COM3，115200 8N1） |

## 8. 与其他脚本的分工

| 脚本 | 职责 |
|---|---|
| `scripts/build/build.py` | 生成构建描述、编译、只读盘查、归档 |
| `scripts/flash/flash.py` | 刷写、GDB 服务器、OpenOCD/CubeProgrammer、驱动与环境 |
| `scripts/common/capture.py` | 只读抓板上现场，生成 `snapshot.md` |
| `scripts/test/test.py` | 串口 + 调试器做功能回归和稳定性测试 |

刷机只证明镜像写入并校验成功；banner、LED、栈水位、长跑稳定性仍需 `test.py` 或 `capture.py` 验证。
