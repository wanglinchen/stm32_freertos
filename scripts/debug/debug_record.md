# 调试记录（`scripts/debug/`）

`scripts/debug/<问题>_YYYY_MM_DD-HH_MM_SS/` 是**一次问题一个目录**：现场快照、分析过程都落在同一次问题的目录里，便于对照回溯。

| 文件 | 谁写 | 内容 |
|------|------|------|
| `analyze.md` | 人 / Agent 手写 | 问题分析过程：现象（命令 + EXIT 码 + 原始报错）、复现步骤、已排除项、根因（定位到 `path:line`）、修复方案与影响面、修复后的验证证据、遗留项。**边查边写**，同一问题多次尝试追加在本目录内，不另开目录 |
| `snapshot.md` | `capture.py` 生成 | 板上现场：PC/LR 与 `addr2line` 符号、`g_boot_stage`、`g_bsl_last_error`、`g_panic_record`、SysTick、`RCC`/`PWR`/`GPIOH`、`GPIOH->ODR` 采样（PH10/11/12 = R/G/B，低电平点亮） |

- `<问题>` 用短名概括现象（如 `red-led-constant`、`edt_reg_length`）；时间取**首次观察到现象**的本地时间，格式固定 `YYYY_MM_DD-HH_MM_SS`（`2026_11_15-00_06_07`）。
- `scripts/debug/` 只放过程记录，不放产物；跨轮次仍成立的结构性缺陷在关闭后另摘一条进 [`.skills/架构缺陷.md`](../../.skills/架构缺陷.md)。

## 现场快照：`capture.py`

用 ST-Link 或野火 FireDAP（CMSIS-DAP）+ OpenOCD 读 MCU 寄存器与 `.noinit` 变量，写成 Markdown 报告。

```powershell
# 先编译出 elf（符号地址从产物解析）
python scripts/build/build.py build

# ST-Link（默认）
python scripts/debug/capture.py red-led-constant

# 野火 FireDAP / CMSIS-DAP：接口与 transport 自动切到 cmsis-dap + swd
python scripts/debug/capture.py clock-hse-fail --probe dap
```

可选参数：

| 参数 | 含义 |
|------|------|
| `--elf PATH` | 默认 `out/userdebug/objects/target/stm32f429_20261130_V15.elf` |
| `--probe {stlink,dap}` | 调试探针；默认 `stlink`，野火 FireDAP 用 `dap` |
| `--sample-gpio N` | 采样 `GPIOH->ODR` 间隔毫秒（默认 1000，0=不采样；PH10/11/12 = R/G/B，低电平点亮） |
| `--no-halt` | 只连接读现场，不 `halt`（读值可能抖动） |

需要 OpenOCD：未安装时 `python scripts/flash/flash.py install-openocd`。

## 上板验证记录

一次性验证脚本按约定放在本目录，跑完即删（不留在树里）；结果按下表留痕，脚本本身不再单独保存。

### 2026-12-03 第二轮收口（V43）

镜像 `stm32f429_20261203_V43.elf`（userdebug 已刷在板，user 档同版）；野火 FireDAP 刷写 `Verified OK`。

| # | 验证项 | 操作 | 期望 | 实测 | 结论 |
|---|--------|------|------|------|------|
| 1 | AT 应答 | COM6 发 `AT` | `OK` | `OK` | 通过 |
| 2 | AT RX 计数 | `AT+RX?` | `+RX:0,0` | `+RX:0,0` | 通过 |
| 3 | 镜像版本 | COM5 `cat /dev/version` | `20261203_V43` | `20261203_V43` | 通过 |
| 4 | KEY1 释放电平 | `cat /dev/key/key1` | `0` | `0` | 通过 |
| 5 | KEY2 释放电平 | `cat /dev/key/key2` | `0` | `0` | 通过 |
| 6 | shell 口统计 | `cat /dev/uart/shell` | `rx_drop=0 rx_err=0` | 同左 | 通过 |
| 7 | manual 接管 | `echo manual > /dev/led` → `cat /dev/led` | `OK` / `manual` | 同左 | 通过 |
| 8 | manual 保持 2 s | `echo 40 > /dev/led/r`，2 s 后读回 | `40` | `40` | 通过 |
| 9 | 归还自动模式 | `echo auto > /dev/led` | `OK` | `OK` | 通过 |
| 10 | 极性负向用例 | 临时删两条 `pressed-high;`（flags=0）构建 V42，读两键 | `0`；旧逻辑会恒为 `1` | `0` / `0` | 通过 |

构建与静态面：

| 项 | 命令 | 结果 |
|----|------|------|
| 静态门禁 | `build.py check` | 层边 42、API 153、公开前缀 175、忽略路径 10、DTB 79452 B，全绿 |
| 双档构建 | `build.py build` | `-Werror` 零告警；userdebug text 116080 / user 109840，data 236/232，bss 9240 |
| `out/tmp` 保留 | 全量 build 前后 | 24 个文件原样在位（此前会被 `reset_build_outputs` + `remove_msys_tmp` 清空） |
| MSYS TMP | 全量 build | 重定向到 `out/msys-tmp`，构建收尾自动删除 |

