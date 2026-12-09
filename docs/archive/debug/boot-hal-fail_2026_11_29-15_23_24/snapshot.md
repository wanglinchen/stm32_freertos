# 现场快照：boot-hal-fail

- 采集时间：2026-11-29 15:23:24
- 问题标签：`boot-hal-fail`
- 产物 ELF：`out\userdebug\objects\target\stm32-freertos.elf`

## 执行上下文

| 项 | 值 |
|----|-----|
| PC | `0x08001f18` — osl_panic_report .\osl\src/./osl/src/osl_panic.c:414 (discriminator 1)
| LR | `0x08001da7` — panic_leds .\osl\src/./osl/src/osl_panic.c:138
| `g_tick_ms` | 0 |

## 启动 / Panic

- `g_boot_stage` = **1** — HAL_Init 失败（含其内部时钟配置）
- `g_bsl_last_error` = **511** — 未知
- `g_panic_record` 有效，**code = 4**（`.noinit` 多为上一轮遗留；本次是否失败以 `g_boot_stage` 为准）

## 时钟 / 电源

- `RCC->CR` = `0x00008083`
  - HSION: **是**
  - HSIRDY: **是**
  - HSEON: **否**
  - HSERDY: **否**
  - PLLON: **否**
  - PLLRDY: **否**
- `RCC->CFGR` SWS = 0（HSI）
- `PWR->CR` = `0x0000c000`
- `PWR->CSR` = `0x00000000`，VOSRDY = **否**
- SysTick CTRL/LOAD = `0x00000000` / `0x00000000`

## 用户灯 GPIOH

PH10 红、PH11 绿、PH12 蓝，**低电平点亮**。

| 采样序 | `GPIOH->ODR` | 解读 |
|--------|-------------|------|
| 1 | `0x00000000` | 亮：红绿蓝 |

## 原始 OpenOCD 输出（摘录）

```text
pc (/32): 0x08001f18
lr (/32): 0x08001da7
0x40023800: 00008083 24003010 
0x40007000: 0000c000 00000000 
0xe000e010: 00000000 00000000 00000000 
0x20004db8: 00000001 
0x2000004c: 000001ff 
0x20004dfc: 50414e43 00000004 00000000 00000000 
0x20000194: 00000000 
0x40021c14: 00000000 
```

## 下一步

- `g_boot_stage==1` → 查 HAL_Init：NVIC 分组、HAL 时基、HSE 25 MHz/PLL
- `g_boot_stage==3` → 先看 `g_bsl_last_error`：FDT magic / totalsize / 结构块 / 字符串块 / 布局
- `g_boot_stage==4` → 看 `g_bsl_last_error`：RGB 节点/子节点名/GPIO，或 bsl_rgb_set 未就绪
- `g_boot_stage==5` → 启动卡在 banner/RGB 窗口，查串口初始化与 PH10/11/12
- `g_boot_stage==0` → RGB 默认蓝色常亮；若不是蓝灯，查 PH10/11/12 与低电平极性
- 详见 `docs/design/搭建环境.md`
