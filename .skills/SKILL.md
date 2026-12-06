---
name: test-stm32f429
description: >-
  STM32F429IGT6 分层固件工程（Cortex-M4、Kconfig/Makefile 生成链、工程内工具链）。
  修改 apl/fml/bsl/hal/osl、scripts/build/build.py、构建/链接行为或目录结构时使用；
  任何实现变更须同步更新 .skills 规格与 docs/，并在 update + build + check 通过后才算完成。
---

# 本工程 Agent Skill

## 必读顺序

1. [工程规格.md](./工程规格.md) — **先看它的路由表**：目录与分层、命名规则在本文；构建链、运行时、裁剪各有一份分卷
   （[构建与生成链](./工程规格-构建与生成链.md) / [运行时与驱动](./工程规格-运行时与驱动.md) / [裁剪与配置](./工程规格-裁剪与配置.md)），
   按要改的东西只读对应那份。
2. [文档维护.md](./文档维护.md) — 改代码后必须更新哪些文档、跑什么命令、看什么读数。
3. [架构缺陷.md](./架构缺陷.md) — 机制台账。**先看顶部「机制索引（按现象找条目）」**，按现象查，不按编号猜；
   新条目按「新条目模板」六问写，否掉的方案进「否决方案与重议条件」。
4. [代码质量评分卡.xlsx](./代码质量评分卡.xlsx) — 六维自评口径、当前分数与提分路线（表格版，可直接看数）。
5. [代码风格.md](./代码风格.md) — 文件形状、include 顺序、命名、日志、错误码的硬规矩。

用户可见说明：`docs/design/`（索引 [README.md](../docs/design/README.md)，搭建环境 [搭建环境.md](../docs/design/搭建环境.md)，
上手全流程 [用户指南.md](../docs/design/用户指南.md)，发版前人工验收 [上板验证.md](../docs/design/上板验证.md)）。

Windows：`python3` → `python`；`make` 由 `build` 内部调用 `tool/build/win_x86_64/bin/make.exe`，临时目录 `out/tmp/`。

## 快速命令

```text
python scripts/build/build.py --help
python scripts/build/build.py update    # 刷新 Makefile/Kconfig + pinmap 脚本产 dtsi(→project/dts) + 合成并编译 dtb(→out/dts)
python scripts/build/build.py build     # 两档编译（userdebug / user），内部先 update
python scripts/build/build.py check     # 只读盘查，A–O 十五组判据，不改任何文件
python scripts/build/build.py status    # 打印唯一口径的读数：层边/节点/头/配对/符号/API/大文件/两档尺寸/DTB
python scripts/build/build.py clean
python scripts/build/build.py release   # 归档四件套到 release/version/<日期>/<档位>/
python scripts/flash/flash.py           # 刷机（默认无子命令即烧录）
python scripts/build/build.py install-toolchain  # 工具链
```

**文档里不要抄数字**：层边数、节点数、符号数、两档 text/data/bss 一律 `status` 现取，抄进台账的「影响面」即可。

## 更新后自检（必做）

1. 按 [文档维护.md](./文档维护.md) 的表同步 `.skills` / `docs/`（表里带了"跑什么命令、看什么读数"一列）。
2. `update`：必须零诊断（dtc 的 Warning 也算失败），并打印 `已生成 out/dts/fire.dts → …fire.dtb（N 字节）`。
3. 改源码或链接后 `build`：退出码 0 且 `-Werror` 全过（告警即错误）；失败先查链接顺序 / 弱符号 / 内存，
   勿只看 make 退出码。
4. 动过 DTS / pinmap：连跑两次 `update`，`project/dts` 与 `out/dts` 的 SHA256 必须不变（幂等），
   否则说明生成链里混进了时间戳或未初始化顺序。
5. 动过层边界（新增 include / 跨层调用）：跑 `check` 的 A/B 段，再用 `status` 对比层边明细与改前；
   数字变化要能逐条解释（哪条边、为什么值一条边），并同步 `docs/design/系统设计.md`。
6. 收尾跑 `check`：**A–O 十五组**——
   A 层边/越级、B 文件级与层间环、C DTB 与 elf 内容等长 + 关键符号、
   D DTS 派生链（`gen_dts.py` 重跑到系统 temp 目录，与 `project/dts` 两份 dtsi 逐字节比，再用
   `generate.build_dts_text()` 复算 `out/dts/fire.dts`）、E 自研头守卫、
   F 忽略规则（`out/` 整目录都必须被 `.gitignore` 覆盖，含 `out/<档位>/.config`）、
   G 公开命名（层前缀只出现一次，`bsl_board_*` / `bsl_bsl_*` 判失败）、
   H API 面（头里声明的函数必须在 `nm` 里有符号 —— `--gc-sections` 会把零调用函数丢掉，只剩一条悬空声明）、
   I 日志标签归属（`"[层]["` 只能出现在本层目录）、
   J 复位原因映射（`RCC_CSR` 七位 RSTF ↔ 枚举一一对应、POR/BOR 先于 PIN、`RMVF` 在判定之后）、
   K 测试契约（`test.py` 的 `SYMS` 与 `capture.py` 的 GPIO 地址必须真存在）、
   L 文件形状（`.c/.h` 一一对应、自己的头第一个 include、公共头不越级 include，纯头走白名单）、
   M 文档路径（现行契约文档里反引号中的仓库路径必须存在；模板路径与"已删/曾经"历史实名免检）、
   N 功能栈（`shell` 三层、`at` 两层必须同开同关，只关一层判失败；功能模块 `tpad`/`eeprom`/`beep`
   的 ctor 登记必须有对应的链接根 `-u`，否则整个 `.o` 不进链接、节点表静默少一个模块）、
   O 体积预算（两档 `text`/`data`/`bss` 与 `out/dts/fire.dtb` 各自不超 `project/config/size_budget.json`）。
   它只读盘查、幂等；结构数字（层边/节点/符号）只报不设基线，体积与链接根则**有上限**。
   **越级、成环、产物不一致、派生链过期、守卫缺陷、命名前缀重复、假 API、层标签错位、
   复位原因错配、文件形状不符、文档指向不存在的文件、功能栈/功能模块半开、模块链接根缺失、
   体积超预算**才失败。
7. 跑 `status` 取读数：层边明细、文件级节点/SCC、源/头/配对/纯头、公开符号与 API 面、两档尺寸、DTB 字节。
   把这些数字（或"逐字节不变"）写进 [架构缺陷.md](./架构缺陷.md) 当轮条目的「影响面」。
8. 按 [代码质量评分卡.xlsx](./代码质量评分卡.xlsx) 自评六维（形状/命名/划分/兼容/裁剪/验证），把分数与扣分点
   写进当轮条目；**目标整体 ≥ 95**，低于 95 要么本轮补掉，要么写进「提分路线」并说明为什么这轮不动。
9. 增删公开 API：`arm-none-eabi-nm out/<variant>/objects/target/stm32-freertos.elf | findstr <符号>`
   确认它到底进没进镜像。**判死代码不能只看 `name(` 出现次数** —— `bsl_led_*` / `bsl_key_*` /
   `bsl_beep_*` 只通过 `bsl_devapi_*()` 的函数指针表被调，文本计数是 1，但不是死代码。
10. 改实现顺带改同文件的头注释（`bsl_fdt_prop_flag` 那种"实现已按值判、注释还写存在即真"的漂移，
    会让下一轮照旧注释再犯一次）。
11. **层内共享 static 被多任务访问时必须先有机制**：直接调 osl 的临界区门面 `osl_critical_enter()` /
    `osl_critical_exit()`（`osl_thread.h`，保存-恢复 PRIMASK）—— **`osl` 不是任何层的下层，它是无层级支撑库，
    `apl` / `fml` / `bsl` / `hal` 都可以调**，不要再手搓 `__disable_irq()` / `__set_PRIMASK()`。
    临界区里**只**做内存操作，任何 UART/延时放到区外。`bsl_uart` 的 TX 环、`fml_log` 的两条环就是这么补的
    （第七轮 P1：两个任务同时写，日志行会拼接、槽位会丢，比丢行更误导）。
12. **占用的标志必须能还回去**：`s_uart_busy` 这类"占住防重入"的位，要配超时自愈（`HAL_GetTick` 差值 ≥ 50 ms
    强制收回）与丢弃计数，并把计数打在 banner 与 panic dump 上（第九轮）。否则卡一次就永久静默——
    现场分不清"日志本来没打"与"串口一直在丢"，而这正是排查最怕的形态。

**门禁已整体删除（2026-11-22）**：`build/checks/`、`build/verify.py`、`verify` 子命令、
`gate-selftest` 子命令与 CI 红测矩阵都不再存在，待重新设计。此前 54 组门禁、产物断言、
`--assert-map` 的描述仅作历史参考，见 [工程规格.md](./工程规格.md) 顶部横幅。

## 故障排查

编译 / 刷机 / 调试环境：[docs/design/搭建环境.md](../docs/design/搭建环境.md)。

**遇到任何非预期现象**（编译失败、`update` 报错、dtc 诊断、行为回归）：先在仓库根建
`scripts/debug/<问题>_YYYY_MM_DD-HH_MM_SS/`，在其中写 `analyze.md`（现象 + 命令与 EXIT 码 + 复现 +
已排除 + 根因 `path:line` + 修复与影响面 + 验证证据 + 遗留），边查边写，再动代码。

查历史机制先翻 [架构缺陷.md](./架构缺陷.md) 顶部的机制索引；2026-11-22 第三～九轮的原文在
[docs/archive/架构缺陷-2026-11.md](../docs/archive/架构缺陷-2026-11.md)。

## 硬规则

- **不要手改**自动生成的 `Makefile` / `Kconfig` / `toolchain.make`（除非随后 `update`）；
  `project/config/stm32f429_defconfig_common`（公共项，两档共用）与 `stm32f429_defconfig_<variant>`
  （档位差异层）里的 `# >>> USER_CUSTOM` 区可长期手改；`build` 时按「common → 档位」合并，同名符号档位优先。
- 增删参与编译的层内源文件或子目录后：**`update`**，再视需要 `build`。
- `scripts/` 不参与 Kconfig 扫描；`.config` 在 `out/`（不入库，`update` 生成）。
- **裁剪必须整套**：Kconfig 只有文件级开关，没有跨层 `depends on`。`shell`（apl/fml/bsl 三件）与 `at`（apl/fml 两件）
  只能同开同关，只关一层会留下悬空调用；`tpad`/`eeprom`/`beep` 走 `generate.FEATURE_MODULES` 的成套开关，
  每套都带一个链接根（`-u`），否则 ctor 登记的节点整个 `.o` 不进链接、节点表静默少一个模块。`check` N 段守着这两条。
- **体积有预算**：两档 `text`/`data`/`bss` 与 `out/dts/fire.dtb` 的上限写在
  `project/config/size_budget.json`，`check` O 段超了就红。涨体积的提交必须一起改这个文件并在提交信息里
  写清从哪块余量里拿的——否则它就是每天 +16 B 的隐形通胀。
- **板级事实只写一次**：引脚 / 极性 / 波特率写在 `docs/hardware/pinmap/*.xlsx`，由
  `docs/hardware/pinmap/gen_dts.py` 产 dtsi，`bsl/core/src/bsl_fdt.c` 在运行期从内嵌 DTB 读回。
  当前骨架已无设备消费者，只剩 `bsl_core_peripheral_init()` 的头部校验；恢复设备层时不得另建第二份
  引脚常量。`out/generated/osl_panic_hw.h` 不是第二份手写事实：它由 `update` 从 `fire.dts` 的 `leds` / `beep`
  节点生成，panic 路径只 include 它（不能遍历 FDT）。
- **目录落点按「源 / 产物」分**：入库的源只有 `project/dts/*.dtsi`（由 xlsx 唯一决定）；
  `fire.dts` / `fire.dtb` 是构建中间产物，落 `out/dts/`（已在 `.gitignore`，`clean` 清干净）。
  同一个 `gen_dts.py` 不许在别处再产副本——曾因两条更新路径漂移删掉过一份双份副本。
  改插件脚点改 xlsx，改节点结构改 `generate.py` 的 `_BOARD_NODES`。
- **"可优化"不等于"该改"**：动手前先判代价，先查台账的「否决方案与重议条件」。反例：把 vendored FreeRTOS
  迁出 `osl/` 看着"干净"，但会破坏 upstream 目录形状（升级时无法整块替换）并重做目录扫描与 30 个头的 `-I`；
  `fml` 只剩几十行也不是空壳，它是"倒日志 + 转码表"的单一门面，删了会让 apl 多依赖一层。
  台账里这类条目要写成**取舍**（决定 + 理由 + 重议条件），而不是永远挂着的"未决"。
- **解析了的事实必须有人消费**：DTB 属性被读出来之后，要么有运行期消费者，要么有明确的对拍断言；
  只解析不校验等于给后来的人一个"已经检查过"的错觉。当前骨架只校验 DTB 头部，不得把完整解析器
  保留当成"设备事实已验证"。
- **`out/` 整目录不入库**：`objects/`、`release/<时间戳>/`、`tmp/`、`dts/`、`tests/`、`<档位>/.config`
  全部是本地产物，`.gitignore` 用一条 `out/` 覆盖；`check` 的 F 段逐条核对有没有漏网的。
  clone 后先 `python scripts/build/build.py update` 再 `build`。构建产物永远不当证据提交。
  **例外**：`release/version/<日期>/<档位>/` 是入库的归档目录（`build.py release` 产出，
  即 `update` → 双档 `build` → `release` 三步），归档后随代码一起提交并双远端推送。
- **一次性脚本与提交信息不落仓库目录**：临时 python / ps1 补丁脚本、commit message 一律写系统 temp
  （`$env:TEMP\…`）或 `out/tmp/`、`out/logs/`；仓库根或 `out/` 里其它位置出现 `tmp_*.py` / `tmp_*.ps1` /
  `tmp_*.txt` 就是落点错了，收尾清掉。
- **所有过程日志只落 `out/logs/`**：编译、调试、刷写、openocd、gdb、串口采集产生的 `*.log` / `*.err`
  一律写 `out/logs/`（`out/` 已被 `.gitignore` 忽略），包括脚本默认落点与一次性 PowerShell 重定向；
  仓库根和 `out/logs/` 之外不留 `*.log` / `*.err`。要留证据请整理成 `docs/design/串口自检_*.txt` 之类，
  别把 `out/logs/` 里的原始输出直接当证据。
- 任务完成标准：文档与代码一致，且 **`update` + `build` + `check` 三者均通过**、`status` 读数已抄进台账。