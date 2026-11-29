# 现场快照：clock-168-pllq48-b

- 采集时间：2026-11-29 15:51:15
- 问题标签：`clock-168-pllq48-b`
- 产物 ELF：`out\userdebug\objects\target\stm32-freertos.elf`

## 执行上下文

| 项 | 值 |
|----|-----|
| PC | `0x080029be` — prvIdleTask .\osl\src\freertos/./osl/src/freertos/tasks.c:5773
| LR | `0x080029c3` — prvIdleTask .\osl\src\freertos/./osl/src/freertos/tasks.c:5797
| `g_tick_ms` | 64575 |

## 启动 / Panic

- `g_boot_stage` = **0** — apl_init → apl_core → fml_init → fml_core → bsl_init / bsl_peripheral_init 成功，apl_rgb_init 经注册表成功
- `g_bsl_last_error` = **0** — BSL_OK
- `g_panic_record` 有效，**code = 4**（`.noinit` 多为上一轮遗留；本次是否失败以 `g_boot_stage` 为准）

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

## 用户灯 GPIOH

PH10 红、PH11 绿、PH12 蓝，**低电平点亮**。

| 采样序 | `GPIOH->ODR` | 解读 |
|--------|-------------|------|
| 1 | `0x00000c00` | 亮：蓝 |
| 2 | `0x00000c00` | 亮：蓝 |
| 3 | `0x00000c00` | 亮：蓝 |

**GPIO 不变** → 可能停在 panic、RGB 未初始化，或采样时刻相位相同。

## 原始 OpenOCD 输出（摘录）

```text
pc (/32): 0x080029be
lr (/32): 0x080029c3
0x40023800: 03038083 07405419 0000940a 
0x40007000: 0000c000 00004000 
0xe000e010: 00010007 0002903f 000156a8 
0x20004db8: 00000000 
0x2000004c: 00 
0x20004dfc: 50414e43 00000004 00000000 00000000 
0x20000194: 0000fc3f 
0x40021c14: 00000c00 
0x40021c14: 00000c00 
0x40021c14: 00000c00 
```

## 下一步

- `g_boot_stage==1` → 查 HAL_Init：NVIC 分组、HAL 时基、HSE 25 MHz/PLL
- `g_boot_stage==3` → 先看 `g_bsl_last_error`：FDT magic / totalsize / 结构块 / 字符串块 / 布局
- `g_boot_stage==4` → 看 `g_bsl_last_error`：RGB 节点/子节点名/GPIO，或 bsl_rgb_set 未就绪
- `g_boot_stage==5` → 启动卡在 banner/RGB 窗口，查串口初始化与 PH10/11/12
- `g_boot_stage==0` → RGB 默认蓝色常亮；若不是蓝灯，查 PH10/11/12 与低电平极性
- 详见 `docs/design/搭建环境.md`
