# 工程导览与文档索引

STM32F429IGT6（野火 F429 挑战者 V2）+ FreeRTOS 的分层固件工程：`apl → fml → bsl → hal` 四层栈，外加一个**无层级**的 `osl` OS 支撑库（任何层都可以调）。本文件是仓库的文档总入口，先给出实际目录结构，再列各文档分工。

## 工程目录结构

```text
stm32f429/
├── apl/                        # 应用层 → libapl.a：按 core / app / comm 分类，每类自带 inc 与 src
│   ├── core/{inc,src}/         #   main（初始化与调度器入口）、apl_core（节点链表）、apl_log
│   ├── app/{inc,src}/          #   led、key
│   └── comm/{inc,src}/         #   AT（USART1）、shell（USART3）
├── fml/                        # 功能层 → libfml.a：按 core / hmi / comm / storage 分类，每类自带 inc 与 src
│   ├── core/{inc,src}/         #   设备模型、log、panic、SN、version
│   ├── hmi/{inc,src}/          #   led、key、beep、tpad
│   ├── comm/{inc,src}/         #   AT、shell
│   └── storage/{inc,src}/      #   vfs、eeprom
├── bsl/                        # 板级支持层 → libbsl.a
│   ├── core/{inc,src}/         #   FDT、节点实体、错误码、日志、芯片 UID
│   ├── bus/{inc,src}/          #   gpio、uart、serial、shell、i2c
│   └── dev/{inc,src}/          #   led、key、beep、tpad、eeprom
├── osl/                        # OS 支撑库（无层级，apl/fml/bsl/hal 都可调）→ libosl.a：同样按分类带 inc 与 src
│   ├── core/{inc,src}/         #   osl_boot、osl_thread、osl_health、osl_log、osl_alloc_guard.h、FreeRTOSConfig.h
│   ├── panic/{inc,src}/        #   osl_panic（播报/钩子）、osl_panic_fault（栅栏/取帧/handler）、osl_panic_record（.noinit 记录），1:1 三对
│   └── vendor/freertos/{inc,src}/   # FreeRTOS V11.1.0 原样收录（port_m4.c、heap_4.c）
├── hal/                        # 芯片与外设支持层 → libhal.a
│   ├── arch/                   #   CMSIS 头（cmsis_gcc.h 等）
│   ├── chip/                   #   register/（寄存器定义）、startup/（启动汇编）、linker/（.ld）
│   └── periph/                 #   STM32F4 HAL 驱动（gpio/uart/i2c/spi/tim/…）+ hal_log.c（自有叶子日志）
├── project/                    # 工程描述与配置真源
│   ├── project-info.json       #   芯片型号、Flash/RAM、工程名
│   ├── config/                 #   defconfig：common + userdebug + user 三份
│   ├── dts/                    #   两份生成的 dtsi + fire_dtb.s（内嵌 DTB）+ README（源，入库）
│   └── generate.py             #   生成 Makefile/Kconfig/toolchain.make，update()/sync_dts()
├── scripts/                    # 按用途分的入口脚本
│   ├── common/                 #   toolchain_env.py（工具链/环境）；版本号与镜像版本解析已进 build.py / flash.py
│   ├── build/                  #   build.py（build/update/clean/check/release）、refcheck.py
│   ├── flash/                  #   flash.py（OpenOCD 刷机/回读 / GDB + `cube` 子命令调 CubeProgrammer）
│   ├── test/                   #   test.py、test_case.md（上板回归与验收清单）、unit/（PC 侧单测）
│   └── debug/                  #   capture.py、README.md（现场快照）
├── docs/                       # 文档与硬件资料
│   ├── design/                 #   读者文档（系统设计、搭建、用户指南、上板验证、本索引）
│   ├── archive/                #   台账切片（已关闭轮次原文，按截止日期一份；主文件只留指针）
│   ├── hardware/               #   pinmap/（两张 xlsx + gen_dts.py）、datasheet/（mcu、board）、sch/
│   └── reference/              #   器件/库手册 PDF（Git LFS）
├── release/                    # 入库归档：version/<YYYY-MM-DD>/<档位>/ 四件套 + RELEASE.txt；readback/ 存读回镜像
├── tool/                       # 工程内工具（大部分入库）
│   ├── build/                  #   Arm 交叉工具链：win_x86_64/、linux_x86_64/
│   └── flash/                  #   <平台>/openocd（OpenOCD）+ <平台>/STM32CubeProgrammer（本地）
├── workspace/                  # VS Code 工作区（*.code-workspace）
├── .skills/                    # Agent 规格与维护真源（工程规格/架构缺陷/文档维护/SKILL）
├── out/                        # 本地产物，整目录不入库
│   ├── userdebug/  user/       #   .config、objects/、release/<时间戳>/
│   └── dts/  logs/  tests/  tmp/
├── Kconfig                     # 根入口（update 生成，入库）
├── Makefile                    # 根入口（update 生成，入库）
├── toolchain.make              # 工具链配置（update 生成，入库）
└── .gitattributes  .gitignore
```

### 顶层目录职责

| 目录/文件 | 放什么 | 是否入库 |
|---|---|---|
| `apl/` `fml/` `bsl/` `osl/` `hal/` | 固件源码：`apl` / `fml` / `bsl` / `hal` 是四层栈，`osl` 是无层级的 OS 支撑库（任何层都可调）；每个目录各编一个 `lib<名>.a`，再链接成单镜像 | 入库 |
| `project/` | 工程描述、defconfig、DTS 源、生成器 `generate.py` | 入库 |
| `scripts/` | 构建/刷机/测试/调试四类入口脚本，一类一个子目录 | 入库 |
| `docs/` | 读者文档、pinmap 真源、芯片与板卡 PDF | 入库（PDF 走 Git LFS） |
| `release/` | 发版归档的四件套（`.elf/.hex/.bin/.map`） | 入库 |
| `tool/build/` | 工程内 Arm 工具链（两平台） | 入库 |
| `tool/flash/` | 按平台分的刷机工具：`<平台>/openocd/`（OpenOCD 安装树，入库）、`<平台>/STM32CubeProgrammer/`（本地解压体，`.gitignore` 忽略） | 混合 |
| `tool/debug/` | 调试工具：`gdb-dashboard.py`（单文件 GDB 界面插件，入库）、`requirements.txt`（pyOCD 0.46.1 依赖，锁版本）、`pyenv/`（本地 venv，`.gitignore` 忽略）；用法见 `tool/debug/README.md` | 混合 |
| `tool/test/` | host 侧测试/分析依赖：`requirements.txt`（pytest 9.2.0、puncover 0.8.0 及传递依赖，锁版本）+ `pyenv/`（本地 venv，`.gitignore` 忽略） | 混合 |
| `workspace/` `.skills/` | VS Code 工作区；Agent 规格与维护文档 | 入库 |
| `out/` | 编译对象、镜像、DTB、日志、临时文件、host 测试报告 | **不入库**（`.gitignore` 忽略整目录） |
| `Kconfig` `Makefile` `toolchain.make` | 根构建入口与工具链配置，由 `update` 生成 | 入库（生成物也提交，便于直接 `make`） |

### 源与生成物的边界

- **源**：四层栈与 `osl` 的 `src/`、`inc/`，`project/config/`、`project/dts/*.dtsi`、`scripts/`、`docs/hardware/pinmap/*.xlsx`。
- **生成物**：`project/dts/*.dtsi` 由 xlsx 生成但**入库**，作为可 diff 的源；`out/dts/`、`out/<档位>/` 是构建中间产物；`release/` 按发版流程归档入库。
- 顶层不再有 `build/`、`tests/`；CI workflow 已于 2026-11-29 删除，`.github/` 无跟踪内容。

## 读者文档（`docs/design/`）

| 文档 | 说明 |
|------|------|
| [系统设计.md](./系统设计.md) | **工程搭建与生成链** + 四层栈（`apl → fml → bsl → hal`）、无层级的 `osl`、7 条边、自检现状（门禁已删）、启动时序、运行期稳态、**故障码表**、现态 size |
| [用户指南.md](./用户指南.md) | **按顺序上手**：分层架构图与日常流程图（§0.1）→ 系统构建（真源/生成物）→ 编译（两档与告警即错误）→ 刷机 → 上板首次验证（附 `g_boot_stage` 启动流程图，§5.2）→ 调试（串口/GDB/`capture.py`/panic 现场）→ 排障与提交前检查 |
| [搭建环境.md](./搭建环境.md) | 工具链/OpenOCD/ST-Link/野火 DAP、刷机（含 **刷机连接示意**）；`scripts/common/toolchain_env.py`（工具链环境）/ `scripts/build/build.py`（编译）/ `scripts/flash/flash.py`（含 `cube` 子命令） |
| [上板验证.md](./上板验证.md) | 无 QEMU 时的 HIL 勾选项（上电短鸣、运行灯、双键、串口、IWDG、`.noinit` 现场） |
| [参考工程_emXGUI综合桌面_软件架构分析.md](./参考工程_emXGUI综合桌面_软件架构分析.md) | 参考工程（99-FreeRTOS+emXGUI 综合桌面）的架构与目录分析，只作设计参考 |

架构机制与历史记录：[.skills/架构缺陷.md](../../.skills/架构缺陷.md)。台账超过 1200 行时，把「已修 ≥7 天无复发」的轮次原文切片到 `docs/archive/架构缺陷-<截止日期>.md`（现有 `2026-11`、`2026-12-01` 两份），主文件原位留三行指针；`docs/archive/` **只**放台账切片，不放规格副本、旧版设计文档或"备份"——其余历史用 git。

`USE_FULL_ASSERT`：见 [.skills/工程规格.md](../../.skills/工程规格.md)「HAL 配置」· **USE_FULL_ASSERT**。

## 参考资料（Git LFS）

| 目录 | 内容 |
|------|------|
| `docs/reference/` | 器件/库手册 PDF |
| `docs/hardware/datasheet/mcu/` | MCU 参考手册、Cortex-M4 编程手册 |
| `docs/hardware/datasheet/board/` | 板载器件规格书（SDRAM/NOR/PHY/音频/以太网等） |
| `docs/hardware/sch/` | 野火 F429 挑战者 V2 原理图与元件位号 PDF |
| `docs/hardware/pinmap/` | 两张 GPIO pinmap xlsx + `gen_dts.py`（DTS 唯一真源） |

克隆前执行 `git lfs install`；指针文件约 132 B。补拉：`git lfs pull` / `git lfs checkout`。详见下文命令块。

```text
git lfs install
git clone <repo>
git lfs pull
git lfs checkout
```

## Agent / 维护（`.skills/`）

| 文档 | 说明 |
|------|------|
| [工程规格.md](../../.skills/工程规格.md) | 与代码一致（**冲突时以此为准**；含搭建手稿、框架图；门禁章节已标注为历史） |
| [架构缺陷.md](../../.skills/架构缺陷.md) | 架构机制与历史记录 |
| [SKILL.md](../../.skills/SKILL.md) | Agent 流程 |
| [文档维护.md](../../.skills/文档维护.md) | 改代码后必须更新哪些文档 |
