# 调试现场存档（`docs/archive/debug/`）

这里的每个目录都是**一次问题的现场**，不是测试用例：采集器把那一刻的 PC/LR/tick/
阶段码/寄存器原样落盘，用来事后回答"它当时到底跑到哪了"。

**位置变更（2026-12-09）**：原先放在 `scripts/debug/`，与采集器代码混在一处；现在
脚本只留代码（采集器在 `scripts/common/capture.py`），过程记录统一收到本目录。
`.skills/工程规格.md` 里「问题分析记录」的路径已同步改到这里。

## 规矩

- 目录名：`<问题标签>_YYYY_MM_DD-HH_MM_SS`，标签用短横线连接的小写词
  （`boot-ok-final`、`clock-168-pllq48`），时间取**首次观察到现象**的本地时间
  （`Asia/Shanghai`），字段宽度固定。同一实验的多次采集靠时间戳区分，
  不靠 `-v2`、`-new` 这类名字。
- `snapshot.md` 由采集器写，**不改**：它是机器输出的原文，改了就不再是证据。
- `analyze.md` 是人读的结论，七项：现象（命令 + EXIT 码 + 原始报错）、假设、
  证据（哪个地址/哪个计数）、结论、是否已修、修在哪个提交、遗留风险。
  **边查边写**，同一问题多次尝试追加在本目录内，不另开目录；没结论的现场等于没采。
- 跨轮次仍成立的结构性缺陷，关闭后另摘一条进 [`.skills/架构缺陷.md`](../../../.skills/架构缺陷.md)。
- 一次性验证脚本按项目原则用完即删，不留在树里；结果按下文「上板验证记录」留痕。

## 现场快照：`scripts/common/capture.py`

用 ST-Link 或野火 FireDAP（CMSIS-DAP）+ OpenOCD 读 MCU 寄存器与 `.noinit` 变量，
写成 Markdown 报告，落到本目录的 `<问题>_<时间>/snapshot.md`。

```powershell
# 先编译出 elf（符号地址从产物解析）
python scripts/build/build.py build

# ST-Link（默认）
python scripts/common/capture.py red-led-constant

# 野火 FireDAP / CMSIS-DAP：接口与 transport 自动切到 cmsis-dap + swd
python scripts/common/capture.py clock-hse-fail --probe dap
```

| 参数 | 含义 |
|------|------|
| `--elf PATH` | 默认取 `out/userdebug/objects/target/` 下最新的 ELF |
| `--probe {stlink,dap}` | 调试探针；默认 `stlink`，野火 FireDAP 用 `dap` |
| `--sample-gpio N` | 采样 `GPIOH->ODR` 间隔毫秒（默认 1000，0=不采样；PH10/11/12 = R/G/B，低电平点亮） |
| `--no-halt` | 只连接读现场，不 `halt`（读值可能抖动） |

需要 OpenOCD：未安装时 `python scripts/flash/flash.py install-openocd`。

## 上板验证记录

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

## 索引

现状：10 个目录，均为 2026-11-29 的三组上板实验；每个目录只有 `snapshot.md`，
`analyze.md` 未回填 —— 当时的结论已按规矩摘进台账（第九轮小节），
此处不再造第二份真相，索引表只负责回答"这组数据是什么"。

| 目录 | 采集 | 这组数据是什么 |
|---|---|---|
| `boot-hal-fail_2026_11_29-15_23_24` | 15:23 | 启动停在 HAL 阶段的现场：验证阶段码先于日志可见 |
| `boot-ok_2026_11_29-15_29_08` | 15:29 | 启动全程跑通的第一次采集（四任务都建起来） |
| `boot-strict-fail_2026_11_29-15_31_06` | 15:31 | 严格模式下启动失败的现场（对照上一行） |
| `boot-ok-final_2026_11_29-15_37_37` | 15:37 | 修完后复测：启动 OK |
| `boot-ok-final_2026_11_29-15_39_40` | 15:39 | 同上，隔 2 min 二次采样，确认不是偶发 |
| `clock-168-pllq48_2026_11_29-15_47_55` | 15:47 | 168 MHz 时钟配置（PLLQ=48）首次尝试的现场 |
| `clock-168-pllq48-b_2026_11_29-15_51_13` | 15:51 | 同配置第二次采样（换参数前） |
| `clock-168-final_2026_11_29-15_57_05` | 15:57 | 168 MHz 定型后的现场：此后不再改 PLL 参数 |
| `rgb-pwm_2026_11_29-16_13_02` | 16:13 | RGB 三路 PWM 起振验证的第一次采集 |
| `rgb-pwm_2026_11_29-16_13_29` | 16:13 | 同上，27 s 后二次采样，确认三路都在跑 |

## 加新目录的步骤

1. `python scripts/common/capture.py <问题短名>`（其余参数见 `--help`）；
2. 同目录写 `analyze.md` 七项；
3. 结论影响架构判断的，同步 `.skills/架构缺陷.md`；
4. 只有**要长期留的证据**才进这里；一次性的验证脚本用完即删。
