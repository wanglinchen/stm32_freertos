# apl 说明列表

应用层：决定「为什么」。红灯在报警时闪几下、短按唤醒长按息屏、五秒双键进维护模式，这些是业务；
具体亮度曲线在 `fml_led`，引脚极性在 `bsl_led`，寄存器在 `hal`。本层不写寄存器、不解析协议、不算阈值。

**依赖方向**：`apl` → `fml`（9 处）、`apl` → `osl`（15 处，主要是任务、延迟、临界区与 panic 兜底）。
`apl` 不许直接 include `bsl` / `hal` 的头——要用板级能力，先问 `fml` 有没有对应功能接口。

## 目录一览

| 目录 | 放什么 |
|---|---|
| `apl/core` | 入口 `main.c`、任务节点链表与启动、`[APL][模块]` 日志门面 |
| `apl/app` | 业务动作：按键映射、LED 组合入口 |
| `apl/comm` | 两个文本通道的**任务侧**：只负责初始化和按周期把字节交给 `fml_at` / `fml_shell` |

`app` 与 `comm` 的分界：`app` 是「业务决定做什么」，`comm` 是「把通道跑起来」。往 `comm` 里加业务判断，
一周后就会有人问「为什么 AT 任务里在算按键长按」。

## 文件清单

### core

| 文件 | 职责 | 开关 |
|---|---|---|
| `apl/core/src/main.c` | 唯一入口：`HAL_Init` → `osl_boot` → `bsl_core` → `fml_core` → `apl_core_init` → `start_tasks` → 启动调度器。入口文件没有同名头（白名单例外） | `CONFIG_APL_CORE_SRC_MAIN` |
| `apl/core/inc/apl_core.h` + `apl/core/src/apl_core.c` | 任务节点：每个 app 模块提供 `static apl_task_t`，`apl_core_register_task()` 只改链表指针、不 malloc；`apl_core_start_tasks()` 遍历链表建任务 | `CONFIG_APL_CORE_SRC_APL_CORE` |
| `apl/core/inc/apl_log.h` + `apl/core/src/apl_log.c` | `[APL][模块]` 门面，实际格式化/ring/等级过滤仍在 `fml_log`；启动 banner 也从这里发 | `CONFIG_APL_CORE_SRC_APL_LOG` |

### app

| 文件 | 职责 | 开关 |
|---|---|---|
| `apl/app/inc/apl_key.h` + `apl/app/src/apl_key.c` | 按键业务映射：KEY1 短按唤醒/回主页、长按息屏待机；KEY2 短按消音/确认、长按锁屏解锁；双键 5 s 维护模式请求。屏幕/报警尚未恢复时只维护系统状态，通过 weak 钩子留接口 | `CONFIG_APL_APP_SRC_APL_KEY` |
| `apl/app/inc/apl_led.h` + `apl/app/src/apl_led.c` | LED 组合入口：只注册 LED app 任务，不提供颜色/亮度包装（那些在 `fml_led`），任务里用 `osl_thread_delay_ms` 当效果节拍 | `CONFIG_APL_APP_SRC_APL_LED` |

### comm

| 文件 | 职责 | 开关 |
|---|---|---|
| `apl/comm/inc/apl_at.h` + `apl/comm/src/apl_at.c` | AT 任务：初始化 `fml_at`，每 10 ms 把 USART1 环形缓冲里的整行交给 `fml_at_poll()`。协议解析全在 `fml` | `CONFIG_APL_COMM_SRC_APL_AT` |
| `apl/comm/inc/apl_shell.h` + `apl/comm/src/apl_shell.c` | shell 任务：USART3 设备节点控制台，周期调 `fml_shell_poll()` | `CONFIG_APL_COMM_SRC_APL_SHELL` |

## 任务模型

- 当前 4 个 app 任务：`led`、`key`、`at`、`shell`，优先级都是 1，`configMAX_PRIORITIES = 2`，idle 为 0。
- 栈来自 `osl_thread.h` 的静态槽位（`configMINIMAL_STACK_SIZE` 的整数倍），不动态分配；堆只有 `heap_4` 的 1 KB。
- 任务建不起来属于「本来会静默失败」的路径：直接 `fml_panic(...)`，不要 return 继续跑。

## 新增一条业务线（五个位置）

1. `apl/app/inc/apl_<模块>.h` + `src/apl_<模块>.c`：写一个 `static apl_task_t`，在构造函数里
   `apl_core_register_task(&s_xxx_task)`，入口函数里循环 + `osl_thread_delay_ms`；
2. `apl/app/src/Makefile` 与 `Kconfig` 不手改——跑 `update` 自动生成 `CONFIG_APL_APP_SRC_APL_XXX`；
3. `project/config/stm32f429_defconfig_common` 把开关打开（或在 `_userdebug` 差异层打开）；
4. 要用板级能力就调 `fml_*`；`fml` 没接口说明功能语义还没想清楚，先补 `fml`，别在 `apl` 里 include `bsl`；
5. `build` 两档 + `check`；新任务会占一个静态栈槽，槽位满了 `osl_thread` 会返回错误，按 panic 处理。

## 裁剪

`apl` 的开关是文件级的，但业务上成组：关掉 `apl_comm` 两个任务就必须同时关 `fml_comm` 与 `bsl_bus` 里
对应的 shell/AT 三件套，否则会出现「协议层还在编、入口没了」的半开状态——`check` N 段专门拦这个
（`shell` 三件、`at` 两件必须同开同关）。

## 相关

契约在 `.skills/`：`工程规格.md`（层依赖、命名规则）、`工程规格-运行时与驱动.md`（启动顺序与任务约定）、
`工程规格-裁剪与配置.md`（功能栈）、`代码风格.md`。