# pinmap 目录说明

本目录是板级事实的**唯一真源**：两张 xlsx + 一个生成脚本，`python scripts/build/build.py update` 直接读它们产 DTS。

## 文件

| 文件 | 作用 |
|------|------|
| `fire_stm32f429_alternate_gpio_pinmap.xlsx` | **野火 F429 挑战者 V2** 板级 AF-GPIO 映射（7 列，非 ST 官方）→ 生成 `fire_gpio_overlay.dtsi` |
| `stm32f429_default_gpio_pinmap.xlsx` | 芯片复位默认态 + AF/ANALOG 全集（英文表头）→ 生成 `stm32f429_gpio_default.dtsi` |
| `gen_dts.py` | 读两张表生成上述两份 dtsi；`--check` 只自检、`--out <dir>` 换输出目录 |

板级表数据取自野火《F429 挑战者 V2》IO 分配表的 **V2 板载功能** 列，图形版原理图：

- `docs/hardware/sch/fire_stm32f429_core_board_v2.1.pdf`（核心板）
- `docs/hardware/sch/fire_stm32f429_base_board_v2.pdf`（底板）
- `docs/hardware/sch/fire_stm32f429_board_component_v2.pdf`（元件位号）

## 生成链

```text
两张 xlsx ──gen_dts.py──→ project/dts/stm32f429_gpio_default.dtsi
                              project/dts/fire_gpio_overlay.dtsi   （入库的源）
                                   │
        scripts/build/build.py update ────┴──→ out/dts/fire.dts ──dtc──→ out/dts/fire.dtb
                                     │                                │
                                     └→ osl/panic/inc/board_panic_hw.h   project/dts/fire_dtb.s .incbin ──┘ → 固件 .dtb 段
```

改引脚只改 xlsx 再 `update`，C 里没有第二份引脚常量；运行期由 `bsl_fdt` 从 DTB 解析。
panic 停机环例外：它不能遍历 FDT，所以 `update` 把 `leds` / `beep` 节点摊成编译期常量头 `osl/panic/inc/board_panic_hw.h`（生成物，勿手改）。

## 列布局（两张表不同，不要混读）

### 板级表 `fire_stm32f429_alternate_gpio_pinmap.xlsx`（7 列）

| 列 | 含义 |
|----|------|
| A `pin_no` | LQFP176 package pin（1–176，140 个可用引脚） |
| B `gpio` | `PA0`..`PI11` |
| C `default-gpio-config` | `mode=` + `pull=`（RM0090 复位电气态） |
| D `independent` | 板级判据：该脚在野火板上可完全独立使用记 `Y`，已接外设或上下拉记 `N` |
| E `optional-function-modes` | AF/ANALOG 列表（pinctrl / DS9405 Table 12） |
| F `af-function-mode` | 该脚实际接入的板载网络（双路用 ` / ` 分隔，如 `SD 卡槽DATA0 / AP6181 SD_D1`） |
| G `notes` | 中文连接说明 + 复用提示 |

### 官方表 `stm32f429_default_gpio_pinmap.xlsx`（7 列）

| 列 | 含义 |
|----|------|
| A `pin_no` | LQFP176 package pin |
| B `gpio` | `PA0`..`PI15` |
| C `default-gpio-config` | `mode=` + `pull=` only |
| D `independent` | 芯片判据 `Y` / `N` |
| E `optional-function-modes` | AF/ANALOG 列表 |
| F `default-function-mode` | 复位功能（如 `GPIO`、`AF0 / SYS_JTMS_SWDIO`） |
| G `notes` | 中文注释 |

`gen_dts.py` 按板级表 F 列网络名反推实际生效 AF：复用脚写 `mode=2` + AF 号；纯 GPIO/按键/LED/晶振/模拟/软件模拟脚保持输入态，网络名与中文说明写进 `brd` 属性留档。

## 用法

```text
python scripts/build/build.py update                       # 正常入口：生成 dtsi + 合成 fire.dts + dtc 编 fire.dtb
python docs/hardware/pinmap/gen_dts.py --check       # 只自检（打印归类与未命中清单），不写文件
python docs/hardware/pinmap/gen_dts.py --out <dir>   # 指定输出目录
```

## ST 官方资料（芯片 pin / 复用功能）

| 本地文件 | 官方文档 | 查 pin 看什么 |
|----------|----------|----------------|
| `docs/hardware/datasheet/mcu/ST-STM32F427xx-STM32F429xx-datasheet-DS9405-en.pdf` | **DS9405** 数据手册 | **§4** 封装引脚图；**Table 12** *Alternate function mapping*（AF0–AF15） |
| `docs/hardware/datasheet/mcu/ST-RM0090-reference-manual-en.pdf` | **RM0090** 参考手册 | **§9 GPIO**、外设寄存器与 AF 配置 |
| `docs/hardware/datasheet/mcu/ST-ES0206-errata-sheet-en.pdf` | **ES0206** 勘误表 | 与 pin/外设相关的器件限制 |

本板 MCU：**STM32F429IGT6**（LQFP176），对应数据手册 **STM32F429IG** 的 LQFP176 pinout。

中文版参考手册：`docs/hardware/datasheet/mcu/stm32f4xx_reference_manual_v4.pdf`（合并版，含书签目录）。

## 下载来源

- 数据手册：<https://www.st.com/resource/en/datasheet/stm32f429ig.pdf>
- RM0090：<https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf>
- 勘误：<https://www.st.com/resource/en/errata_sheet/es0206-stm32f427437xx-and-stm32f429439xx-device-limitations-stmicroelectronics.pdf>
