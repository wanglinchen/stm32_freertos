# hal 说明列表

全工程唯一直接接触寄存器和内核的层。它只回答「这颗 F429 的这个外设有哪几个寄存器、ST 官方封装的调用顺序是什么」，
不回答「这块板子把它接在哪、高电平还是低电平点亮」——那是 `bsl` 的事，再往上是 `fml` 的功能语义和 `apl` 的业务。

**依赖方向**：`hal` 不 include 任何自研层（`check` A 段越级检查守着这一条）。反向只有 `bsl`（12 处）和
`osl`（5 处，只为拿 `hal_log.h` 里那份日志等级阈值）引用它。`osl` 不是 `hal` 的上级，`osl` 与 `hal` 之间
只有「用一下常量」这一条细边。

## 目录一览

| 目录 | 放什么 |
|---|---|
| `hal/arch/inc` | CMSIS 内核支持：`core_cm4.h`（NVIC/SysTick/SCB 寄存器与内联函数）、`cmsis_gcc.h`（编译器抽象、barrier、原子 intrinsics）、`mpu_armv7.h`、`cmsis_compiler.h`、`cmsis_version.h`。原样保留，不手改 |
| `hal/chip/register/inc` | 器件寄存器映射：`stm32f429xx.h`（寄存器与位定义）、`stm32f4xx.h`（家族选择、中断号、头文件顺序） |
| `hal/chip/startup/src` | 启动：`startup_stm32f429xx.s`（向量表、`Reset_Handler`、`Default_Handler`）、`system_stm32f4xx.c`（`SystemInit` / `SystemCoreClockUpdate`） |
| `hal/periph/inc` | ST HAL 驱动头 + `stm32f4xx_hal_conf.h`（模块总开关）+ `hal_log.h`（日志等级阈值的唯一真相） |
| `hal/periph/src` | ST HAL 驱动实现 + `hal_log.c` |

## 文件清单

### arch / chip / startup

| 文件 | 职责 |
|---|---|
| `hal/arch/inc/core_cm4.h` | Cortex-M4 内核外设寄存器与 `__NVIC_*`、`__DSB` 一类内联 |
| `hal/arch/inc/cmsis_gcc.h` | GCC 下的内联汇编包装、内存屏障、独占访问 |
| `hal/arch/inc/mpu_armv7.h` | MPU 区域属性编码（当前未启用 MPU，保留） |
| `hal/chip/register/inc/stm32f429xx.h` | 器件寄存器与位定义，所有裸寄存器访问的事实来源 |
| `hal/chip/register/inc/stm32f4xx.h` | 按型号选中器件头、拼中断号、给 `HAL_` 层提供公共类型 |
| `hal/chip/startup/src/startup_stm32f429xx.s` | 向量表与复位流程：`SystemInit` → 数据段搬运 → `__libc_init_array` → `main` |
| `hal/chip/startup/src/system_stm32f4xx.c` | `SystemInit`（时钟树在 `osl_boot` 里配，这里只做最小初始化） |

### periph

| 文件 | 职责 |
|---|---|
| `hal/periph/inc/stm32f4xx_hal_conf.h` | 每个外设的 `HAL_*_MODULE_ENABLED` 总开关，与 defconfig 里的 `CONFIG_HAL_PERIPH_SRC_*` 成对使用 |
| `hal/periph/inc/hal_log.h` | 日志等级枚举与阈值（0 CRITICAL … 4 DEBUG）。`apl/fml/bsl/osl` 四层的门面都查这一份，不再各存一份 |
| `hal/periph/src/hal_log.c` | 上面这份常量的落地实现 |
| 其余 `stm32f4xx_hal_<periph>.c` / `_ex` | ST 官方驱动，按外设逐个开关；改配置不改实现 |

**当前启用 13 个**：`hal_log`、`stm32f4xx_hal`（`HAL_Init`/`HAL_InitTick`/`HAL_Delay`）、`_cortex`（NVIC/SysTick）、
`_flash` / `_flash_ex`、`_gpio`、`_pwr` / `_pwr_ex`、`_rcc` / `_rcc_ex`、`_dma`、`_tim`、`_uart`。

**当前关闭 56 个**：ADC、CAN、CEC、CRC、CRYP、DAC、DCMI、DFSDM、DMA2D、DMA_EX、DSI、ETH、EXTI、
FLASH_RAMFUNC、FMPI2C、FMPSMBUS、HASH、HCD、I2C、I2S、IRDA、IWDG、LPTIM、LTDC、MMC、NAND、NOR、
PCCARD、PCD、QSPI、RNG、RTC、SAI、SD、SDRAM、SMARTCARD、SMBUS、SPDIFRX、SPI、SRAM、TIM_EX、USART、WWDG。

为什么这些关了还有对应功能：EEPROM 走 GPIO 模拟 I2C（`bsl/bus/src/bsl_i2c.c`），IWDG 由 `osl` 直接写寄存器
（`osl/core/src/osl_boot.c`），串口由 `bsl/bus/src/bsl_uart.c` 自己配 BRR/CR1/NVIC。ST 的阻塞式实现更适合
「先跑通」，不如这几处手写的短。`HAL_UART` 与 `HAL_DMA` 目前在自研代码里没有直接调用点，保留是为了
后面接 DMA 收发时不至于再改 defconfig。

## 自研代码实际用到哪几个

| HAL 模块 | 调用点 |
|---|---|
| GPIO | `bsl/bus/src/bsl_gpio.c`，以及 `bsl_beep.c` / `bsl_i2c.c` / `bsl_key.c` / `bsl_tpad.c` / `osl_panic.c` |
| RCC | `bsl_led.c` / `bsl_tpad.c` / `bsl_uart.c` 的外设时钟，`osl_boot.c` 的时钟树 |
| TIM | `bsl/dev/src/bsl_led.c`（TIM5 三路 PWM）、`bsl/dev/src/bsl_tpad.c`（TIM2 计时） |
| NVIC | `bsl/bus/src/bsl_uart.c`（RX 中断优先级） |
| Cortex / Flash / PWR | 由 `HAL_Init()` 内部使用，业务代码不直接调 |

## 打开一个新外设（四步，缺一步就编不过或链接不过）

1. `project/config/stm32f429_defconfig_common` 把 `CONFIG_HAL_PERIPH_SRC_<外设>=n` 改成 `=y`；
2. `hal/periph/inc/stm32f4xx_hal_conf.h` 里放开对应的 `HAL_<外设>_MODULE_ENABLED`；
3. `python scripts/build/build.py update`（刷新 Makefile 与 Kconfig，生成物不要手改）；
4. `python scripts/build/build.py build` + `check`。

只做第 1 步：源码进了编译列表但模块宏没开，驱动里全是空实现；只做第 2 步：头里声明了、实现没编，链接期
undefined reference。两处必须成对，这也是 `check` N 段「功能栈整套开整套关」要防的那类错误在 HAL 侧的版本。

## 换芯片 / 换板

- 换芯片：`hal/chip/register/inc` 换器件头、`hal/chip/startup/src` 换启动文件与向量表、`project/dts` 换板级 DTS、
  `toolchain.make` 改 `-mcpu/-mfpu`。`fml_version.c` 不用动（版本由构建脚本注入）。
- 换板（同 F429）：**只改 DTS**。引脚、极性、外设实例全在 `project/dts` 的 `brd,*` 节点里，本层不写第二份引脚常量。

## 相关

维护契约在 `.skills/`：`工程规格-构建与生成链.md`（构建与生成链）、`工程规格-裁剪与配置.md`（开关与两档配置）、
`代码风格.md`（文件形状与 include 顺序）。`Makefile` 与 `Kconfig` 全部由 `update` 生成，手改会在下次刷新时丢掉。