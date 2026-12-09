# 构建指南（`scripts/build/`）

`build.py` 负责生成工程描述、编译两档固件、只读盘查和发布归档。它不负责刷机；刷机见 `scripts/flash/flash_guide.md`。

## 1. 环境准备

工程使用仓库内工具链：

```text
tool/build/win_x86_64/bin/arm-none-eabi-gcc.exe
tool/build/linux_x86_64/bin/arm-none-eabi-gcc
```

Windows 还需要同目录下的 `make.exe` 和 `sh.exe`。

```powershell
# 安装 Arm GNU 工具链
python scripts/build/build.py install-toolchain

# Windows 只补 make.exe / sh.exe（从 Git 的 usr\bin 只读复制）
python scripts/build/build.py install-toolchain --make-only --from "C:\Program Files\Git\usr\bin"

# 检查环境并注入当前 PowerShell
python scripts/build/build.py set-buildenv --check
python scripts/build/build.py set-buildenv --print powershell | Invoke-Expression
```

不手动注入也能编译：`build` 会给 make 子进程应用同一套环境变量。`check` 依赖 PATH 里的 `arm-none-eabi-nm`，如果没注入，符号相关检查会被跳过。

## 2. 命令总览

```text
python scripts/build/build.py <子命令>
```

| 子命令 | 作用 | 是否改文件 |
|---|---|---|
| `update` | 扫描源码树，生成 Kconfig、Makefile、defconfig、`.config` 与 DTS/DTB | 是 |
| `build` | 先清掉 `out/` 下的编译产物（保留 `out/logs`、`out/tests`），再 `update`、编译 `userdebug` + `user` | 是 |
| `clean` | 调用 `make clean`，删除 `out/`，清掉 `tool/**` 下空的 `tmp/` | 是（删除产物） |
| `check` | 只读盘查：层引用、环、DTB/ELF 一致性、关键符号、文件形状、文档路径、功能栈 | 否 |
| `status` | 打印唯一口径的工程读数（层边/节点/头/配对/符号/API/大文件/两档尺寸/DTB） | 否 |
| `release` | 把最近一次双档四件套归档到 `release/version/<日期>/` | 是（写 release） |

## 3. `update`：生成构建描述

```powershell
python scripts/build/build.py update
```

它会做这些事：

- 扫描各层 `Kconfig`、`Makefile` 与源码目录；
- 生成/刷新 `project/config/stm32f429_defconfig_common`；
- 为 `userdebug`、`user` 各生成 `out/<variant>/.config`；
- 调 `docs/hardware/pinmap/gen_dts.py` 从 pinmap 表生成：
  - `project/dts/stm32f429_gpio_default.dtsi`
  - `project/dts/fire_gpio_overlay.dtsi`
- 读取手写 `project/dts/fire_board.dtsi`（leds / keys / i2c / beep / 调试串口）；
- 合成 `out/dts/fire.dts`，再由 `dtc` 编成 `out/dts/fire.dtb`；
- 顺手把 `leds` / `beep` 节点摊成 `osl/panic/inc/board_panic_hw.h`（panic 三灯/蜂鸣常量；生成物入库，`check` F 段复算比对，不额外加 `-I`）。

**不要手改生成物**：`stm32f429_gpio_default.dtsi`、`fire_gpio_overlay.dtsi`、`osl/panic/inc/board_panic_hw.h`、各层自动生成的 `Makefile`、`out/**` 都会被下一次 `update` 覆盖。要改配置改 `project/config/*_defconfig_*`，要改引脚改 pinmap 表，要改板级设备节点改 `project/dts/fire_board.dtsi`。

## 4. `build`：编译

```powershell
# 两档全编（默认）：先清编译产物，再 update + build
python scripts/build/build.py build

# 只编一档
python scripts/build/build.py build --variant userdebug

# 跳过清理和 update 的增量编译
python scripts/build/build.py build --fast --variant userdebug
```

完整 `build` 在 `update` 前会清掉：

```text
out/user/
out/userdebug/
out/dts/
out/tmp/
out/ 根目录下的零散文件（含误放的 *.log）
```

**保留** `out/logs/` 与 `out/tests/`，因为它们是排查证据。`--fast` 是明确的增量模式，不清理、不 `update`，只适用于“只改了 `.c/.h` 且不需要重生成 DTB”的场景。

`--fast` / `--no-update` 只适合“只改了 `.c/.h` 源码”的场景。改了以下任一内容都必须完整 `build`：

- `Kconfig`
- `project/config/**`
- 各层 `Makefile`
- `project/dts/**`
- `docs/hardware/pinmap/**`
- `generate.py`

`--fast` 不会重生成 DTB；缺少 `out/dts/fire.dtb` 时会在编译前直接报错。

### 固件版本号

每次 `build`（`--fast` 也算）会先分配一个版本号，格式：

```text
YYYYMMDD_VNN
```

- 日期取编译当天，例如 `20261130`；
- `NN` 是本机跨日连续编译序号，首次为 `V00`，此后每次成功 `build` 加 1；
- 默认双档编译共用同一个版本号，不会出现 userdebug / user 版本不一致；
- 计数器在 `project/.build-version.json`（本机文件、不入库），`out` 清理不会影响它；删掉后从 `0` 重新开始。

构建脚本把版本号以编译期宏直接注入命令行，**不生成任何头文件**：

```text
-DFML_FW_PROJECT=stm32f429 -DFML_FW_DATE=20261130 -DFML_FW_ID=17
-DFML_FW_VERSION=20261130_V17
```

`fml/core/src/fml_version.c` 用 `#x` 把 token 展开成字符串，得到：

```text
g_fml_version（只读结构，GDB 可读）
fml_version_text()
g_fml_version_record（.fw_version 段里的 `FMLVER:<项目名>|<版本号>|<日期>`）
```

`.fw_version` 记录是给回读用的：`build` 编完会从 `.bin` 里把版本号读回来，
和本次分配的版本比对，不符就判构建失败。产物文件名按版本号命名
（`out/<档位>/objects/target/stm32f429_20261130_V18.{elf,hex,bin,map}`）。
`flash.py readback --probe dap` 或 `flash.py cube readback` 也从这条记录读版本，
并把回读文件命名成 `<项目名>_<版本号>.bin`。直接 `make all` 不传 `FW_VERSION` 时
固件退化为 `unknown`，不会中断编译。

串口启动 banner 后面会多打一行：

```text
[FML][core] version 20261201_V32
```

banner 本体随工程名变为 52 字节（含 12 B `[FML][core] ` 标签），`test.py reset` 的逐字节判据不变。

### 两个档位

| 档位 | 优化 | 调试信息 | 用途 |
|---|---|---|---|
| `userdebug` | `-Og` | `-g3` | 默认刷机档，保留完整符号，便于 GDB/addr2line |
| `user` | `-Os` | `-g0` | 体积优先，不带调试节 |

### 产物位置

```text
out/<variant>/objects/target/
├─ stm32f429_20261130_V17.elf
├─ stm32f429_20261130_V17.hex
├─ stm32f429_20261130_V17.bin
└─ stm32f429_20261130_V17.map
```

编译成功后，四件套还会复制到：

```text
out/<variant>/release/<YYYY_MM_DD-HH_MM_SS>/
```

同一档位 5 天内的多次构建会复用同一个时间戳目录，不无限堆目录。`.map` 里的工程根绝对路径会被折成 `.`，保证换机器后产物可复现。

## 5. `check`：只读盘查

```powershell
python scripts/build/build.py check
```

`check` 不是门禁，不注入破坏、不改任何文件。主要检查：

- **层边**：跨层 `#include` 是否只走允许的边，越级直接失败；
- **文件级/层间环**：Tarjan SCC + 层折叠；
- **产物一致性**：`out/dts/fire.dtb` 的 FDT magic、大小，以及 ELF 里 `.dtb` 段跨度是否 4 字节对齐；
- **DTS 派生链**：重跑 `gen_dts.py` 与 `generate.build_dts_text()`，比对磁盘上的 dtsi/dts 是否过期；
- **头守卫**：自研头的 `#ifndef/#define/#endif` 是否配对、守卫名是否重复；
- **文件形状**：`.c/.h` 是否一一对应、每个 `.c` 第一个 include 是否为自己的头、公共头是否越级 include、
  公共头是否出现**够不到的层**的标识符（`apl` 头里写 `BSL_FOO` 这类，注释也算；可达层的符号名允许）；
  超过 600 行的 `.c` 是否被判过（拆掉，或登记进 `_BIG_FILE_OK` 写明「为什么两条以上职责不存在 / 为什么拆了更差」，
  行数降回阈值以下后必须删掉过期登记）
  （纯头白名单：`fml_vfs_util.h` / `bsl_err.h` / `FreeRTOSConfig.h` / `osl_alloc_guard.h` / `fml_shell_io.h`；入口白名单：`main.c`）；
- **忽略规则**：`out/` 是否被 `.gitignore` 覆盖；
- **公开命名**：层前缀是否重复，例如 `bsl_board_*`；
- **API 面**：头里声明的函数是否真的出现在 ELF 符号表；
- **复位原因映射**：`RCC_CSR` 七位 RSTF ↔ `osl_reset_cause_t` 一一对应、`POR/BOR` 判在 `PIN` 之前、`RMVF` 在判定之后；
- **测试契约**：`test.py` 依赖的符号是否还在；
- **文档路径**：`SKILL.md`、三份工程规格、`文档维护.md`、`代码风格.md`、`docs/design/*.md` 里
  反引号中的仓库路径必须存在（模板路径含 `<`、`*`、`…` 的免检；同行写「已删 / 曾经 / 早先 / 历史」的历史实名免检；
  台账 `架构缺陷.md` 整体不在扫描范围）；
- **功能栈**：`SHELL_STACK`（apl 命令任务 + fml REPL/命令集/补全 + bsl USART3，三件）与 `AT_STACK`（apl/fml 两件）
  由 `project/generate.py` 的 `FEATURE_STACKS` 定义。成员源在 Kconfig 里**没有 prompt、带 `depends on 栈`**，
  所以 menuconfig 里点不出半开组合；`.config` 生成时栈 `=n` 会把成员强制成 `n`。判据只做回归守门：
  成员是否挂在栈上、defconfig 两档取值是否一致。实测整套关掉 userdebug `text` 少 9272 B、`bss` 少 648 B。

退出码：`0` 全部通过，`1` 存在任一问题。

## 5b. `status`：唯一读数出口

```powershell
python scripts/build/build.py status
```

只读、不编译，打印当前工程的一组数字：层边明细（按处数排序）、文件级节点与强连通分量、自研源/头/同名配对/纯头、
公开符号与 API 面、`>600 行` 的大文件清单（评分卡「文件职责单一」的机器判据）、两档 text/data/bss、DTB 字节。**文档里不要抄这些数字**——抄了必然漂移，写「见 `build.py status`」即可；
台账的「影响面」一栏抄现值。

前提：`arm-none-eabi-size` 在 PATH 里（`set-buildenv` 会注入），否则尺寸一行会提示未测。

## 6. `clean`

```powershell
python scripts/build/build.py clean
```

行为：

1. 调用顶层 `make clean`；
2. 删除整个 `out/`；
3. 清掉 `tool/tmp`、`tool/build/*/tmp` 这类 MSYS 空目录。

这是删除操作：`clean` 会连同 `out/logs/` 与 `out/tests/` 一起删除；完整 `build` 只清编译产物、保留这两个目录。执行前确认 `out/` 里没有还需要保留的日志或测试报告。`release/` 不受影响。

## 7. `release`：归档

```powershell
python scripts/build/build.py release
python scripts/build/build.py release --date 2026-11-30
```

规则：

- 从 `out/userdebug/release/<最新时间戳>/` 和 `out/user/release/<最新时间戳>/` 各取四件套；
- 复制到 `release/version/<日期>/userdebug/` 与 `release/version/<日期>/user/`；
- 写 `release/version/<日期>/RELEASE.txt`，记录每个文件的来源目录、大小，以及最近一次固件版本 `version: <项目名>_<YYYYMMDD_VNN>`；
- `.hex` / `.map` 统一转 LF，避免 Windows CRLF 造成每次归档都显示改动。

**两档都齐全才会成功**。只编了 `userdebug` 就执行 `release`，会因 `user` 缺文件返回 `1`。先完整 `build` 再归档。

`release/` 是入库目录，`out/` 不是。

## 8. 常用流程

### 只改了一个 `.c/.h`

```powershell
python scripts/build/build.py build --fast --variant userdebug
```

### 改了 Kconfig、defconfig、DTS、pinmap 或 Makefile

```powershell
python scripts/build/build.py build
python scripts/build/build.py check
```

### 提交前

```powershell
python scripts/build/build.py build
python scripts/build/build.py check
```

### 出正式归档

```powershell
python scripts/build/build.py build
python scripts/build/build.py release
```

## 9. 常见问题

| 现象 | 处理 |
|---|---|
| `未找到 arm-none-eabi-gcc` | 跑 `install-toolchain`，或把工具链 bin 加到 PATH |
| `未找到 make.exe` | Windows 跑 `install-toolchain --make-only --from "<Git>\usr\bin"` |
| `找不到 dtc` | 确认 `tool/build/win_x86_64/bin/dtc.exe` 存在，或 PATH 里有 `dtc` |
| `缺少 out/dts/fire.dtb` | 不要用 `--fast`，跑完整 `update` 或 `build` |
| `check` 跳过符号检查 | PATH 里没有 `arm-none-eabi-nm`，先 `set-buildenv` 注入 |
| `status` 尺寸一行显示未测 | 同一原因，`arm-none-eabi-size` 不在 PATH |
| `check` 报文档路径不存在 | 文档里写了不存在的文件；有意保留的历史实名需同行写「已删 / 曾经」并说明，模板路径写成 `name_<x>.c` |
| `check` 报功能栈半开 | 有人绕过栈开关单独改了成员（defconfig 手写 `CONFIG_FML_COMM_SRC_FML_SHELL=y` 之类）；把成员删掉，只留 `CONFIG_<栈>=n` |
| `check` 报「超过 600 行」 | 拆文件，或加进 `refcheck._BIG_FILE_OK` 写清判据；拆完/缩回阈值以下要删掉旧登记 |
| `release` 返回 1 | 对应档位没有构建产物，先完整 `build` 两档 |
| BIN/HEX 大小异常 | 先看 `.map`；确认没有误改链接脚本或优化档位 |

## 10. 相关文件

| 文件 | 作用 |
|---|---|
| `scripts/build/build.py` | 命令入口、构建驱动、归档 |
| `scripts/build/refcheck.py` | `check` 的只读盘查实现 |
| `scripts/common/toolchain_env.py` | 工具链定位、PATH 注入、下载解压 |
| `project/generate.py` | Kconfig/Makefile/DTS 生成核心 |
| `scripts/flash/flash.py` | 刷机与 GDB 服务器 |
| `scripts/test/test.py` | 串口 + 调试器功能回归 |


