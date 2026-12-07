# bsl 说明列表

板级支持层：把**器件手册上的时序**翻译成函数，不掺业务。它知道「LED 是共阳、低电平点亮、TIM5 三路 20 kHz」，
不知道「红灯该在报警时闪几下」；知道「24C02 的页是 8 字节、写完要等 5 ms」，不知道「参数区从哪个偏移开始」。

**依赖方向**：`bsl` → `hal`（14 处）、`bsl` → `osl`（2 处）。`bsl` **不许** include `fml` / `apl` 的头——
日志也不例外：`bsl_log` 直接把字节写到 `bsl_serial` 的出口，环缓冲、等级过滤、格式化全在 `fml_log`。
这是本工程最早的一条边，破一次就会出现 `bsl`↔`fml` 环。

## 目录一览

| 目录 | 放什么 |
|---|---|
| `bsl/core` | 设备节点链表与句柄、错误码、FDT 解析、板级时钟事实核对、芯片 UID、板级日志门面 |
| `bsl/bus` | 总线与通道：GPIO 公共配置、软件 I2C、UART 驱动、两个串口的角色划分 |
| `bsl/dev` | 板载器件：RGB LED、蜂鸣器、两个按键、电容键、I2C EEPROM |

## 文件清单

### core

| 文件 | 职责 | 开关 |
|---|---|---|
| `bsl/core/inc/bsl_core.h` + `bsl/core/src/bsl_core.c` | 静态侵入式节点链表（`bsl_core_register_node` 只改指针、不 malloc）、`bsl_core_open` 句柄、`HAL_Init()` 与 `bsl_core_peripheral_init()` 的返回码判定 | `CONFIG_BSL_CORE_SRC_BSL_CORE` |
| `bsl/core/inc/bsl_err.h` | 纯头：错误码枚举 + `g_bsl_last_error` 的细分原因（FDT 头部/块结构失败点原样透出，不压成 `BSL_ERR_INVAL`） | 纯头，无 .c |
| `bsl/core/inc/bsl_fdt.h` + `bsl/core/src/bsl_fdt.c` | 最小 FDT 解析：按 `compatible` 找节点、数/取子节点、读 u32 与 string。**有意不做**：`reg` 地址翻译、`interrupt-parent` 继承、overlay 合并 | `CONFIG_BSL_CORE_SRC_BSL_FDT` |
| `bsl/core/inc/bsl_clock.h` + `bsl/core/src/bsl_clock.c` | 板级时钟事实：从 `brd,board-clocks` 读 `hse-frequency` / `lse-frequency`，与 HAL 的 `HSE_VALUE` / `LSE_VALUE` 核对，不一致返回细分错误码。**不配置 RCC**，PLL 仍归 HAL | `CONFIG_BSL_CORE_SRC_BSL_CLOCK` |
| `bsl/core/inc/bsl_uid.h` + `bsl/core/src/bsl_uid.c` | 读 96 位芯片唯一 ID（`0x1FFF7A10` 三个字），上电早期可用，不需要外设 | `CONFIG_BSL_CORE_SRC_BSL_UID` |
| `bsl/core/inc/bsl_log.h` + `bsl/core/src/bsl_log.c` | `[BSL][模块]` 门面，出口是 `bsl_serial` 的字节写；等级阈值查 `hal_log.h` | `CONFIG_BSL_CORE_SRC_BSL_LOG` |

### bus

| 文件 | 职责 | 开关 |
|---|---|---|
| `bsl/bus/inc/bsl_gpio.h` + `bsl/bus/src/bsl_gpio.c` | 两件事：给端口开时钟、按模式填 `GPIO_InitTypeDef`。**不解析 DTB、不决定极性/初值**——那是设备语义 | `CONFIG_BSL_BUS_SRC_BSL_GPIO` |
| `bsl/bus/inc/bsl_uart.h` + `bsl/bus/src/bsl_uart.c` | 单个 UART 口怎么开怎么收发：GPIO 复用、BRR、CR1、NVIC、RX 环。不走 ST 的 `HAL_UART` | `CONFIG_BSL_BUS_SRC_BSL_UART` |
| `bsl/bus/inc/bsl_uart_port.h` + `bsl/bus/src/bsl_uart_port.c` | 端口装配：DTB 校验、`label` 拷贝、`bsl_uart_hw_t` 填写、外设时钟、`bsl_uart_open`。板级常量全在调用方的描述符里，本文件没有一处具体端口 | `CONFIG_BSL_BUS_SRC_BSL_UART_PORT` |
| `bsl/bus/inc/bsl_serial.h` + `bsl/bus/src/bsl_serial.c` | **USART1**（板载 CH340）的角色层：一张描述符 + `USART1_IRQHandler` + 日志总开关/等级转发 + 把写口注册给 `hal_log`。装配走 `bsl_uart_port` | `CONFIG_BSL_BUS_SRC_BSL_SERIAL` |
| `bsl/bus/inc/bsl_shell.h` + `bsl/bus/src/bsl_shell.c` | **USART3**（PC10/PC11，AF7，115200 8N1）专用：一张描述符 + `USART3_IRQHandler` + 不受日志总开关影响的裸写。装配走 `bsl_uart_port` | `CONFIG_BSL_BUS_SRC_BSL_SHELL` |
| `bsl/bus/inc/bsl_i2c.h` + `bsl/bus/src/bsl_i2c.c` | GPIO 模拟 I2C（`compatible = "brd,i2c-gpio"`）：起始/停止/写字节取 ACK/读字节给 ACK/NACK。器件协议留在 `bsl_eeprom` | `CONFIG_BSL_BUS_SRC_BSL_I2C` |

为什么两个串口分成两个文件：日志口和 shell 口是**不同角色**，不是同一个口的两个实例。日志口要能一键静音、
要能承接 panic 播报；shell 口必须始终可交互，不能被 `AT+LOG=0` 关掉。混在一个解析器里，现场就会出现
「关了日志连 shell 也哑了」。

两个端口各自只描述"我是谁"（节点名、GPIO 口、引脚、时钟域、优先级），装配与校验只有 `bsl_uart_port` 一份；
原先这段 60 行的 DTB 解析在两边各抄一遍，改一处漏一处就哑一个口。中断入口不能合并——向量表按符号名绑定
`USART1_IRQHandler` / `USART3_IRQHandler`，模板化成一个会直接丢中断。

### dev

| 文件 | 职责 | 开关 |
|---|---|---|
| `bsl/dev/inc/bsl_led.h` + `bsl/dev/src/bsl_led.c` | RGB 三路 TIM5 PWM（当前 PH10/PH11/PH12，AF2，20 kHz，共阳低亮）。引脚、定时器、极性全部来自 DTB 的 `brd,gpio-leds` 节点 | `CONFIG_BSL_DEV_SRC_BSL_LED` |
| `bsl/dev/inc/bsl_beep.h` + `bsl/dev/src/bsl_beep.c` | 蜂鸣器电平：从 `brd,gpio-beep` 取 gpios 与极性，只做开/关，不决定响多久 | `CONFIG_BSL_DEV_SRC_BSL_BEEP` |
| `bsl/dev/inc/bsl_key.h` + `bsl/dev/src/bsl_key.c` | 两个按键的电平读取（KEY1=PA0、KEY2=PC13，按下为高），只回 bitmask，不消抖 | `CONFIG_BSL_DEV_SRC_BSL_KEY` |
| `bsl/dev/inc/bsl_tpad.h` + `bsl/dev/src/bsl_tpad.c` | 电容键 RC 充电计数（PA5，TIM2_CH1）：放电 → 放开 → 数到约 1.8 V 的 tick。不解释基线、不算阈值 | `CONFIG_BSL_DEV_SRC_BSL_TPAD` |
| `bsl/dev/inc/bsl_eeprom.h` + `bsl/dev/src/bsl_eeprom.c` | AT24Cxx（24C02…24C512）按字节偏移读写：随机读＝写偏移＋重复起始＋读，写＝页写＋等写周期。校验/分区/格式化属于上层 | `CONFIG_BSL_DEV_SRC_BSL_EEPROM` |

## 句柄与节点模型

每个器件模块提供一个 `static` 节点（`bsl_node_t`），在构造函数里 `bsl_xxx_register_node()` 登记；
`bsl_led_open()` / `bsl_key_open()` 一类从链表里按名字取节点，返回**不透明句柄**。好处是不用 `malloc`、
不用初始化顺序表，新增设备只在它自己的 `.c` 里登记一次，核心不维护硬编码列表。

`bsl_eeprom_handle_init` / `bsl_led_handle_init` 这类 `*_handle_init` 可以重复调用（幂等），
方便上层在任务里「拿到就用」，不用管谁先初始化。

## 引脚不写在 C 里

所有引脚、极性、外设实例来自 `project/dts`，运行时由 `bsl_fdt` 从 `out/dts/fire.dtb` 解析。
换板只改 DTS，本层一行不动。新写驱动时的检查顺序：DTS 里有没有节点 → `compatible` 是否与代码里一致 →
`bsl_fdt_find` 拿到节点没有 → 极性是否按 `active-low` 取反。

时钟是这条规则唯一的例外，且例外只在**载体**不在**谁说了算**：`clocks` 节点的 `hse-frequency` /
`lse-frequency` 是板级事实（DTS 一份），但 `HSE_VALUE` / `LSE_VALUE` 必须编译期可知（`hal_rcc`
拿它算 PLL），所以 HAL 那边还有一份。`bsl_clock_check()` 在 `HAL_Init()` **之前**把两份比一次，
不一致就拒绝启动（`boot_stage=2`）；`check` 另有一条静态判据（refcheck D 段，DTB ↔
`stm32f4xx_hal_conf.h`）挡同一类漂移。要加新节点而没有消费者，`check` 会直接报「顶层设备节点
没有消费者」——`clocks` 节点此前就是这么挂着没人读的。

## 新增一个板载器件（照这个顺序）

1. `project/dts` 加节点（`brd,xxx`，写 `gpios`/`compatible`），`update` 生成 DTB；
2. `bsl/dev/inc/bsl_<器件>.h` + `bsl/dev/src/bsl_<器件>.c`：句柄类型（前向声明 + 不透明指针）、`open`、`handle_init`、
   `register_node`，只用 `bsl_gpio` / `bsl_i2c` / `bsl_fdt` 和 `hal`；
3. 源码第一行 include 自己的头；日志用 `bsl_log_mod_puts`，模块名显式传；
4. `update` 会为新的 `.c` 自动生成 `CONFIG_BSL_DEV_SRC_BSL_XXX` 开关，默认在 defconfig 里打开；
5. `build` 两档 + `check`。功能语义（亮多久、消抖几毫秒）不要写在这里，写到 `fml`。

## 相关

契约在 `.skills/`：`工程规格.md`（层依赖与命名规则、「四、运行时与驱动」的设备节点与 DTS 约定）、
`代码风格.md`（错误码、静态与全局、日志）。