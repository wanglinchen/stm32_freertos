# osl 说明列表

**无层级的共享运行库**。`osl` 不站在任何层的下面或上面：`apl`、`fml`、`bsl`、`hal` 都可以直接调它，
它自身只依赖 `hal`。所以这里没有「上层不许调本层」这种说法，只有两条硬约束：

1. `osl` 不 include `apl` / `fml` / `bsl` 的头（`check` A 段会当作越级报出来）；
2. 任何层都可以 include `osl` 的头，不需要经过中间层转接。

工程里把它当「内核与运行时」：FreeRTOS 的封装、启动期事实（复位原因、看门狗）、日志的最终出口、
崩溃播报与崩溃现场记录。

## 目录一览

| 目录 | 放什么 |
|---|---|
| `osl/core/inc`、`osl/core/src` | 启动、复位原因、看门狗、tick、临界区与线程、堆/栈水位、日志门面、`FreeRTOSConfig.h`、`osl_alloc_guard.h` |
| `osl/panic/inc`、`osl/panic/src` | panic 码表与播报、硬件异常入口族、崩溃现场记录 |
| `osl/vendor/freertos` | vendored FreeRTOS 内核（含 `portable/GCC/ARM_CM4F` 与 `heap_4`），改动记录见 `osl/FreeRTOS_changelist.md` |

## 文件清单

### core

| 文件 | 职责 | 开关 |
|---|---|---|
| `osl/core/inc/FreeRTOSConfig.h` | 内核配置：4 个 app 任务 + idle、`configMAX_PRIORITIES=2`、优先级 1、1 KB 堆、tick 1 kHz | 编译期常量 |
| `osl/core/inc/osl_alloc_guard.h` | 纯头：把 newlib 的 `malloc/calloc/realloc/free` 映射到链接期失败，保证「只有一个堆」 | 纯头，无 .c |
| `osl/core/inc/osl_boot.h` + `osl/core/src/osl_boot.c` | 启动期事实来源：`HAL_InitTick` 挂钩、复位原因捕获与判定顺序、IWDG 非阻塞启动状态机与喂狗/放宽、MSP 栈底守卫、tick hook、DWT→毫秒累加器的时基。**不含 libc 钩子**（见下一行） | `CONFIG_OSL_CORE_SRC_OSL_BOOT` |
| `osl/core/inc/osl_syscalls.h` + `osl/core/src/osl_syscalls.c` | libc 交界：newlib 堆 `_sbrk`（越界 panic 5）、`__malloc_lock/unlock`（调度器未 RUNNING 时不进临界区）、`_write`（顺带抄 `g_last_write`）、调试出口 `osl_debug_uart_*`。与 `osl_boot.c` 互不引用 | `CONFIG_OSL_CORE_SRC_OSL_SYSCALLS` |
| `osl/core/inc/osl_thread.h` + `osl/core/src/osl_thread.c` | 任务静态栈槽位、`osl_thread_delay_ms` / `delay_until`、`osl_tick_now`、临界区进出、栈高水位 | `CONFIG_OSL_CORE_SRC_OSL_THREAD` |
| `osl/core/inc/osl_health.h` + `osl/core/src/osl_health.c` | 堆剩余与任务栈水位的记录点（给调试器与 panic 记录读） | `CONFIG_OSL_CORE_SRC_OSL_HEALTH` |
| `osl/core/inc/osl_log.h` + `osl/core/src/osl_log.c` | `[OSL][模块]` 日志门面，出口复用 `osl_syscalls` 注册的写钩子；等级阈值查 `hal/periph/inc/hal_log.h`。另提供全层共用的 `osl_log_line_build()`：把 `[层][模块] 正文` 一次拼进 160 B 行缓冲并按 cap 截断，APL/FML/BSL 各自只传层标签与出口 | `CONFIG_OSL_CORE_SRC_OSL_LOG` |

### panic

三个源、三个同名头，一一配对：

| 文件 | 职责 | 开关 |
|---|---|---|
| `osl/panic/inc/osl_panic.h` + `osl/panic/src/osl_panic.c` | 码表（0..7，三色灯三位二进制 + 蜂鸣节奏与关中断自旋）与唯一入口 `osl_panic_report()` | `CONFIG_OSL_PANIC_SRC_OSL_PANIC` |
| `osl/panic/inc/osl_panic_fault.h` + `osl/panic/src/osl_panic_fault.c` | 硬件异常入口族（HardFault / MemManage / BusFault / UsageFault）、进 panic 前的关中断栅栏、主栈守卫上报 | `CONFIG_OSL_PANIC_SRC_OSL_PANIC_FAULT` |
| `osl/panic/inc/osl_panic_record.h` + `osl/panic/src/osl_panic_record.c` | 崩溃现场：码值、任务名、栈水位、最近日志尾巴。**刻意不引 `FreeRTOS.h`**，任务句柄按数值存 | `CONFIG_OSL_PANIC_SRC_OSL_PANIC_RECORD` |

两条容易踩的规矩：

- `osl_fault_monitor_init()` **必须留在 `osl_panic_fault.c`**。向量表是按符号名引用这四个入口的，
  谁把它挪走、或者换成 weak 定义，那个槽位就静默回落到 `UnhandledIRQ_Handler`，现场只剩「重启了但没灯码」。
- 播报用的引脚与极性**不写在 C 里**：`osl/panic/inc/board_panic_hw.h` 由 `update` 从
  `project/dts` 下的板级 dtsi（入口 `fire_board.dtsi`）生成。改灯的位置改 DTS；生成头入库保存，
  `check` 的 F 段会用 `panic_hw_header_text(fire.dts)` 复算逐字节比对，手改或忘了 `update` 都会报红。

### vendor/freertos

| 文件 | 职责 | 开关 |
|---|---|---|
| `osl/vendor/freertos/src/tasks.c`、`queue.c`、`list.c`、`event_groups.c`、`stream_buffer.c`、`port_m4.c`、`heap_4.c` | 内核与 M4F 移植层、唯一堆 | `CONFIG_OSL_VENDOR_FREERTOS_SRC_*` |
| `osl/vendor/freertos/inc/*.h`、`inc/portable/GCC/ARM_CM4F/portmacro.h` | 对应头文件 | 跟随 `.c` |

- `timers.c` / `croutine.c` **不在编译列表**（不用软件定时器与协程），文件保留便于恢复；要开就在
  defconfig 里加 `CONFIG_OSL_VENDOR_FREERTOS_SRC_TIMERS=y` 并 `update`。
- 改 vendored 源码必须同步 `osl/FreeRTOS_changelist.md`（改了什么、为什么、上游对应版本），否则下次升级内核时
  没人知道哪几行是自己的。

## 分层关系速查

| 谁 | 怎么用 osl |
|---|---|
| `apl` | 任务注册与延迟、`osl_panic` 兜底（15 处引用，是本工程最多的一档） |
| `fml` | 日志出口注册（把 `_write` 的 weak 钩子挂给 osl）、panic 转接 |
| `bsl` | 只在需要 tick/临界区时用（1 处） |
| `hal` | 不用 |

## 裁剪

本层所有 `.c` 都是文件级开关（`CONFIG_OSL_<子目录>_SRC_<文件>`）。裁剪时注意两件事：

- `osl_boot` 与 `osl_thread` 基本不可关：调度器起不来，其余层全部失效；
- panic 三件套要么全留要么全去。只留 `osl_panic.c` 而删掉 `osl_panic_fault.c`，四个 fault 入口会回落到
  `UnhandledIRQ_Handler`，属于「看起来编过了、现场查不出」的坑。`check` N 段目前管的是 `shell` / `at`
  两套功能栈，panic 这一组靠评审守。

## 相关

契约在 `.skills/`：`工程规格.md`（「四、运行时与驱动」的启动顺序、tick、HAL 配置 +「三、构建与生成链」的生成头与 DTS 链）、`代码风格.md`（include 顺序、日志一次写完）。