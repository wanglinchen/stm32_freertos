# 现场快照：rgb-pwm

- 采集时间：2026-11-29 16:13:04
- 问题标签：`rgb-pwm`
- 产物 ELF：`out\userdebug\objects\target\stm32-freertos.elf`

## 执行上下文

| 项 | 值 |
|----|-----|
| PC | `0x08002e84` — prvIdleTask .\osl\src\freertos/./osl/src/freertos/tasks.c:5797
| LR | `0x08002e83` — prvIdleTask .\osl\src\freertos/./osl/src/freertos/tasks.c:5797
| `g_tick_ms` | 143432 |

## 启动 / Panic

- `g_boot_stage` = **0** — apl_init → apl_core → fml_init → fml_core → bsl_init / bsl_peripheral_init 成功，apl_rgb_init 经注册表成功
- `g_bsl_last_error` = **0** — BSL_OK
- `g_panic_record.magic` = `0x00000000`（非 PANC，多数表示本次尚未 panic）

## 时钟 / 电源

- `RCC->CR` = `0x03038083`
  - HSION: **是**
  - HSIRDY: **是**
  - HSEON: **是**
  - HSERDY: **是**
  - PLLON: **是**
  - PLLRDY: **是**
- `RCC->PLLCFGR` = `0x07405419`
  - 源 HSE、PLLM=25、PLLN=336、PLLP=2、PLLQ=7
  - VCO 输入 = 1 MHz；VCO = 336 MHz；SYSCLK = VCO/PLLP = 168 MHz；PLLQ 输出 = VCO/PLLQ = 48 MHz
- `RCC->CFGR` SWS = 2（PLL）
- `PWR->CR` = `0x0000c000`
- `PWR->CSR` = `0x00004000`，VOSRDY = **是**
- SysTick CTRL/LOAD = `0x00010007` / `0x0002903f`

## RGB PWM（TIM5）

- `TIM5->ARR` = `4199`，CCR1/2/3 = `4200` / `4200` / `0`
- PWM 频率 ≈ **20000 Hz**（若 `APB1=42 MHz`，定时器时钟 84 MHz）
- `TIM5->CR1` = `0x00000001`，CEN = **1**
- 按低电平点亮的亮度：R=0.0%、G=0.0%、B=100.0%
- `GPIOH->MODER` PH10..12 = `0x2a`（`0x2a` = 三脚均为 AF）
- `GPIOH->AFRH` PH10..12 = `0x222`（`0x222` = AF2 / TIM5）

## 用户灯 GPIOH（仅 GPIO 模式有效）

PH10 红、PH11 绿、PH12 蓝，**低电平点亮**。PWM/AF 模式下 `ODR` 不再代表灯色，以上面的 CCR 为准。

| 采样序 | `GPIOH->ODR` | 解读 |
|--------|-------------|------|
| 1 | `0x00000000` | 亮：红绿蓝 |
| 2 | `0x00000000` | 亮：红绿蓝 |
| 3 | `0x00000000` | 亮：红绿蓝 |

**GPIO 不变** → 可能停在 panic、RGB 未初始化，或采样时刻相位相同。

## 原始 OpenOCD 输出（摘录）

```text
pc (/32): 0x08002e84
lr (/32): 0x08002e83
0x40023800: 03038083 07405419 0000940a 
0x40007000: 0000c000 00004000 
0xe000e010: 00010007 0002903f 00010821 
0x20004e10: 00000000 
0x2000004c: 00 
0x20004e54: 00000000 00000000 00000000 00000000 
0x200001ec: 00023048 
0x40021c14: 00000000 
0x40000c00: 00000001 
0x40000c2c: 00001067 00000000 00001068 00001068 00000000 
0x40021c00: 02a00000 
0x40021c24: 00022200 
0x40021c14: 00000000 
0x40021c14: 00000000 
```

## 下一步

- `g_boot_stage==1` → 查 HAL_Init：NVIC 分组、HAL 时基、HSE 25 MHz/PLL
- `g_boot_stage==3` → 先看 `g_bsl_last_error`：FDT magic / totalsize / 结构块 / 字符串块 / 布局
- `g_boot_stage==4` → 看 `g_bsl_last_error`：RGB 节点/子节点名/GPIO/PWM（-11/-12/-14），或 bsl_rgb_set 未就绪
- `g_boot_stage==5` → 启动卡在 banner/RGB 窗口，查串口初始化与 PH10/11/12、TIM5
- `g_boot_stage==0` → RGB 默认蓝色常亮；若不是蓝灯，查 TIM5 CEN/ARR/CCR 与 PH10/11/12 的 AF2
- 详见 `docs/design/搭建环境.md`
