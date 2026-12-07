# project/dts

本目录**没有**自研生成链的 bindings、EDT 或 dtsi 模板——那套已于 2026-11-22 整体删除。
现在这里有三份入库的 dtsi：两份**由构建链生成的引脚描述**，一份**手写的板级设备节点**。
合成树与 `dtb` 属构建中间产物，落 `out/dts/`。

## 谁定义什么

```text
docs/hardware/pinmap/stm32f429_default_gpio_pinmap.xlsx   ─┐
docs/hardware/pinmap/fire_stm32f429_alternate_gpio_pinmap.xlsx    ─┴─ gen_dts.py
        ├─→ project/dts/stm32f429_gpio_default.dtsi    （芯片默认 GPIO 控制器 + 复用）
        └─→ project/dts/fire_gpio_overlay.dtsi       （板级占用：pinctrl / 网络名）

project/dts/fire_board.dtsi                          （手写：leds / keys / i2c / beep / 调试串口）
                    │
        project/generate.py 的 sync_dts()
                    ├─ 按花括号配对抽出两份生成 dtsi 的 soc / pinctrl 内容
                    ├─ 把手写 fire_board.dtsi 的根级设备节点原样注入
                    ├─ 与根属性拼成 out/dts/fire.dts
                    └─ 调 dtc 编译 → out/dts/fire.dtb
```

`update` 对 dtc 的诊断零容忍：**任何 Warning 都判失败**，成功时打印
`已生成 out/dts/fire.dts → out/dts/fire.dtb（N 字节）`。

## 为什么分成三处

- `project/dts/*_default.dtsi`、`*_overlay.dtsi` 是**生成源**：内容由 xlsx 唯一决定，入库后能 review「这次引脚改了什么」。
- `project/dts/fire_board.dtsi` 是**手写源**：描述「哪几个脚组成 LED / 按键 / 蜂鸣器 / 串口」，随板变更，和 pinmap 表无关。
- `out/dts/` 是**构建中间产物**：`fire.dts` 只是把三份 dtsi 拼起来的结果，`fire.dtb` 是 dtc
  的二进制输出。它们和 `elf` / `map` 同性质，归到 `out/` 下，`clean` 一次清干净，不必入库。

## 谁消费

`project/dts/fire_dtb.s` 用 `.incbin "out/dts/fire.dtb"` 把它塞进 `.dtb` 段
（该文件由根 `Makefile` 直接在工程根汇编，所以 `.incbin` 路径相对工程根；链接脚本
`hal/chip/linker/stm32f429igx_flash.ld` 排在 ROM，`_sdtb` / `_edtb` 标记）。
运行期 `bsl/core/src/bsl_fdt.c` 解析 FDT；`board_rt` 访问器已删除，板级事实不再经 C 侧二次分发。
单镜像保证「固件与 DTB 一定成对」（本机只有 SWD 一条通道，双镜像会有「刷了固件忘刷 DTB」的整机故障）。

`--fast`（`--no-update`）不会重生成 DTB：缺 `out/dts/fire.dtb` 时 `build` 在编译前就报错并提示
跑 `update`，而不是让失败出现在汇编期的 `.incbin`。

### 设备节点与 BSL 驱动的配对

| DTS 节点 | compatible | 消费方 | 配对字段 |
|---|---|---|---|
| `leds` + `led-r/g/b` | `brd,gpio-leds` / `brd,gpio-led` | `bsl_led.c` | `timer`、`pwm-frequency`、`gpios`、`pwm-channel`、`active-low` |
| `keys` + `key-key1/2` | `brd,gpio-keys` / `brd,gpio-key` | `bsl_key.c` | `gpios`、`pressed-high`、`bias-disable`、`key-id` |
| `beep` | `brd,gpio-beep` | `bsl_beep.c` | `gpios`、`active-low` |
| `debug_serial` | `brd,usart-ch340` | `bsl_serial.c` | `reg`、`baud`、`tx-port`/`tx-pin`、`rx-port`/`rx-pin` |

驱动全部通过 `bsl_fdt_find(compatible)` 取节点，再从节点读引脚与极性，不在 C 侧写第二份板级常量。
`clocks` / `i2c` / `at24c02` 目前只是硬件描述，尚无对应 BSL 驱动消费。

## 规矩

- **不要手改 `stm32f429_gpio_default.dtsi` / `fire_gpio_overlay.dtsi`**：下次 `update` 会覆盖。要改引脚就改上层 xlsx。
- **板级设备改 `project/dts/fire_board.dtsi`**：LED / KEY / BEEP / 调试串口的 `compatible`、`gpios`、极性、PWM 通道都在这里；不要再把节点写回 `generate.py` 的 Python 字符串。
- `fire_board.dtsi` 是根节点下的片段，不写 `/dts-v1/` 和外层根花括号；`generate.py` 只负责拼装与编译。
- `out/dts/` 已在 `.gitignore`（整目录是构建产物）；`*.dtsi` 入库，便于 review。
- 同一个 `gen_dts.py` 不要在别处再产一份副本：`docs/hardware/pinmap/` 只放 xlsx + 脚本 + README，
  生成物只有 `project/dts/` 一个落点（曾经的 `docs/hardware/pinmap/generated/` 双份副本已删除）。
- panic 播报不走这条链：栈可能已崩、不能再遍历 FDT，所以 `update` 会把这里的 `leds` / `beep` 节点摊成编译期常量头 `osl/panic/inc/board_panic_hw.h`（生成物、入库保存，`check` 复算比对），panic 只 include 它。
