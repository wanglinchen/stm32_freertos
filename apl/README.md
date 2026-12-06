# apl 说明列表

应用层：决定「为什么」。红灯在报警时闪几下、短按唤醒长按息屏、五秒双键进维护模式，这些是业务；
具体亮度曲线在 `fml_led`，引脚极性在 `bsl_led`，寄存器在 `hal`。本层不写寄存器、不解析协议、不算阈值。

**依赖方向**：`apl` → `fml`（10 处）、`apl` → `osl`（16 处，主要是任务、延迟、临界区与 panic 兜底）。
`apl` 不许直接 include `bsl` / `hal` 的头——要用板级能力，先问 `fml` 有没有对应功能接口。

## 目录一览

| 目录 | 放什么 |
|---|---|
| `apl/main` | 唯一入口 `main.c`：点火顺序与启动阶段码 |
| `apl/core` | 核心节点链表与核心初始化（`apl_core`） |
| `apl/hmi` | 人机交互业务：按键映射（含 PA5 电容触摸键）、LED 组合入口 |
| `apl/debug` | 调试面：AT 通道任务、shell 控制台任务、`[APL][模块]` 日志门面 |

四个目录的名字都是**功能域**，不是「这一层」的同义词——`apl` 整层都是应用，再叫 `app` 等于没分类。
`main` 是「按顺序点火」（启动阶段码、banner、建任务、起调度器），`core` 是「任务节点链表与核心初始化」
（`apl_task_t` 的登记与遍历、`apl_core_init()` 转发 `fml_core_init()`），`hmi` 是「人和板子打交道」（按键、指示），
`debug` 是「给开发者看的输出与入口」（AT 通道、shell 控制台、日志门面）。

入口单独成目录的理由是**关注点**：`main.c` 只该回答"先做什么、后做什么、失败落哪个码"；链表是数据结构，
读它的人要的是"节点怎么挂、怎么遍历"。两件事混在一个文件里，第十八轮试过，代价是 `apl_core.h` 的实现在
别的目录、看接口得翻入口文件。`fml` 里对应的域叫 `hmi` / `comm`：**同名不是硬约束，语义对得上才是**
——`fml/comm` 放的是「协议怎么解析」（AT 语法、shell 命令表），`apl/debug` 放的是「调试面怎么跑起来」，
一个偏协议、一个偏运维，硬凑同名反而会把 shell 命令表塞进 apl。往 `debug` 里加业务判断，一周后就会有人问
「为什么 AT 任务里在算按键长按」。

## 文件清单

### main

| 文件 | 职责 | 开关 |
|---|---|---|
| `apl/main/inc/main.h` + `apl/main/src/main.c` | 唯一入口：`HAL_Init` → `osl_boot` → `bsl_core` → `fml_core` → `apl_core_init` → `start_tasks` → 启动调度器；失败只落 `g_boot_stage`（粘滞），只有 HAL 失败与任务创建失败才 panic。头里只有 `int main(void)` 一条声明——存在的意义是让入口也遵守「`.c` 与 `.h` 配对、首 include 是自己的头」，入口没有豁免 | `CONFIG_APL_MAIN_SRC_MAIN` |

### core

| 文件 | 职责 | 开关 |
|---|---|---|
| `apl/core/inc/apl_core.h` + `apl/core/src/apl_core.c` | 任务节点：每个 app 模块提供 `static apl_task_t`，`apl_core_register_task()` 只改链表指针、不 malloc；`apl_core_start_tasks()` 遍历链表建任务；`apl_core_init()` 只转发 `fml_core_init()`，入口不直接碰 fml/bsl。按任务名去重（`g_panic_record.task_name` 要能唯一定位到任务） | `CONFIG_APL_CORE_SRC_APL_CORE` |

### hmi

| 文件 | 职责 | 开关 |
|---|---|---|
| `apl/hmi/inc/apl_key.h` + `apl/hmi/src/apl_key.c` | 按键业务映射：KEY1 短按唤醒/回主页、长按息屏待机；KEY2 短按消音/确认、长按锁屏解锁；双键 5 s 维护模式请求。唤醒动作抽成 `apl_key_notify_wake()`（状态 + 两个 weak 钩子），KEY1 短按与触摸键短按共用同一条路径。`key` 任务每拍顺带调 `apl_tpad_poll()`（weak 未定义引用，判空后调用）。屏幕/报警尚未恢复时只维护系统状态 | `CONFIG_APL_HMI_SRC_APL_KEY` |
| `apl/hmi/inc/apl_tpad.h` + `apl/hmi/src/apl_tpad.c` | 第三颗键（PA5 电容触摸）：`fml_tpad` 给出 prox，本模块只做"上升沿 → 短按唤醒"，节拍搭在 `key` 任务上并按 3:1 分频（60 ms 采一次、每次放电 5 ms），**不新增任务**。首拍懒初始化（5 次基线采样约 30 ms 忙等），失败只打 `[APL][tpad]` 日志、`ready=0`、不改 `g_boot_stage`。随 TPAD 模块一起裁剪：关掉时本文件不进编译，链接根由 `generate.py` 的 `-u apl_tpad_poll` 强制拉入 | `CONFIG_APL_HMI_SRC_APL_TPAD` |
| `apl/hmi/inc/apl_led.h` + `apl/hmi/src/apl_led.c` | LED 组合入口：只注册 LED app 任务，不提供颜色/亮度包装（那些在 `fml_led`），任务里用 `osl_thread_delay_ms` 当效果节拍 | `CONFIG_APL_HMI_SRC_APL_LED` |

### debug

| 文件 | 职责 | 开关 |
|---|---|---|
| `apl/debug/inc/apl_at.h` + `apl/debug/src/apl_at.c` | AT 任务：初始化 `fml_at`，每 10 ms 把 USART1 环形缓冲里的整行交给 `fml_at_poll()`。协议解析全在 `fml` | `CONFIG_APL_DEBUG_SRC_APL_AT` |
| `apl/debug/inc/apl_shell.h` + `apl/debug/src/apl_shell.c` | shell 任务：USART3 设备节点控制台，周期调 `fml_shell_poll()` | `CONFIG_APL_DEBUG_SRC_APL_SHELL` |
| `apl/debug/inc/apl_log.h` + `apl/debug/src/apl_log.c` | `[APL][模块]` 门面，实际格式化/ring/等级过滤仍在 `fml_log`；启动 banner 也从这里发 | `CONFIG_APL_DEBUG_SRC_APL_LOG` |

## 任务模型

- 当前 4 个 app 任务：`led`、`key`、`at`、`shell`，优先级都是 1，`configMAX_PRIORITIES = 2`，idle 为 0。
- `key` 任务还兼管第三颗键（PA5 电容触摸）：每拍调一次 `apl_tpad_poll()`，由 `apl_tpad` 自己分频到 60 ms。
  触摸只有一个动作（短按唤醒），为它再开一个 1.5 KB 栈的任务不划算；采样开销是每 60 ms 忙等放电 5 ms。
- 栈来自 `osl_thread.h` 的静态槽位（`configMINIMAL_STACK_SIZE` 的整数倍），不动态分配；堆只有 `heap_4` 的 1 KB。
- 任务建不起来属于「本来会静默失败」的路径：直接 `fml_panic(...)`，不要 return 继续跑。

## 新增一条业务线（五个位置）

1. `apl/<域>/inc/apl_<模块>.h` + `src/apl_<模块>.c`（域取 `hmi` / `debug`，语义要能在 `fml` 里找到对应域：
   交互对 `fml/hmi`、调试面对 `fml/comm`；对不上说明它是新域，先在 `fml` 建域）：写一个 `static apl_task_t`，在构造函数里
   `apl_core_register_task(&s_xxx_task)`，入口函数里循环 + `osl_thread_delay_ms`；
2. `apl/<域>/src/Makefile` 与 `Kconfig` 不手改——跑 `update` 自动生成 `CONFIG_APL_<域>_SRC_APL_XXX`；
3. `project/config/stm32f429_defconfig_common` 把开关打开（或在 `_userdebug` 差异层打开）；
4. 要用板级能力就调 `fml_*`；`fml` 没接口说明功能语义还没想清楚，先补 `fml`，别在 `apl` 里 include `bsl`；
5. `build` 两档 + `check`；新任务会占一个静态栈槽，槽位满了 `osl_thread` 会返回错误，按 panic 处理。

## 裁剪

`apl` 的开关是文件级的，但业务上成组：关掉 `apl_debug` 两个任务就必须同时关 `fml_comm` 与 `bsl_bus` 里
对应的 shell/AT 三件套，否则会出现「协议层还在编、入口没了」的半开状态——`check` N 段专门拦这个
（`shell` 三件、`at` 两件必须同开同关）。`apl_tpad` 不单独成组，它挂在 TPAD 功能模块里（`apl_tpad` + `fml_tpad`
+ `bsl_tpad` 三件同开同关）；`apl_key` 对它的调用写成 weak 未定义引用 + 判空，关掉 TPAD 时 `key` 任务照常跑。

## 相关

契约在 `.skills/`：`工程规格.md`（「一、目录与分层」「二、命名规则」+「四、运行时与驱动」的启动顺序与任务约定 +「五、裁剪与配置」的功能栈）、`代码风格.md`。