# fml 说明列表

功能层：把 `bsl` 的「器件能力」组织成「功能语义」。LED 的亮度/呼吸、按键的消抖与短按长按、电容键的基线判定、
EEPROM 的自检与属性、AT 与 shell 两个文本协议、日志门面、`/dev` 节点表，都在这一层。它不知道具体业务
（红灯为什么亮），也不写寄存器。

**依赖方向**：`fml` → `bsl`（12 处）、`fml` → `osl`（3 处）。被 `apl` 依赖（9 处）。
`fml` 不许直接碰 `hal`——要寄存器就去找 `bsl` 要函数。

## 目录一览

| 目录 | 放什么 |
|---|---|
| `fml/core` | 功能节点链表与句柄、日志门面（含 ring、等级、banner）、panic 转接、SN、版本事实 |
| `fml/comm` | 两个文本协议的**协议侧**：USART1 的 AT 控制口、USART3 的 `/dev` shell |
| `fml/hmi` | 人机件功能语义：LED 亮度与效果、蜂鸣、按键事件、电容键判定 |
| `fml/storage` | 极简 VFS（路径→节点）、EEPROM 功能语义与自检 |

## 文件清单

### core

| 文件 | 职责 | 开关 |
|---|---|---|
| `fml/core/inc/fml_core.h` + `fml/core/src/fml_core.c` | 功能节点链表（静态侵入式，`fml_core_register_node` 只改指针）、`fml_core_find_node`、`/dev/board/state` 节点 | `CONFIG_FML_CORE_SRC_FML_CORE` |
| `fml/core/inc/fml_log.h` + `fml/core/src/fml_log.c` | 日志门面：等级、模块前缀、十进制格式化、启动 banner、2 KB ring（`logcat` 与 panic 记录都读它）。字节出口是 `bsl_serial`；`osl` 的 `_write` weak 钩子由本文件在 banner 时注册 | `CONFIG_FML_CORE_SRC_FML_LOG` |
| `fml/core/inc/fml_panic.h` + `fml/core/src/fml_panic.c` | `fml_panic(code)` → `osl_panic_report()`，只做一次转接，不停机逻辑不复制一份 | `CONFIG_FML_CORE_SRC_FML_PANIC` |
| `fml/core/inc/fml_sn.h` + `fml/core/src/fml_sn.c` | 板卡 SN：由 `bsl_uid` 的三个字派生成 16 字符，首次调用即生成，不依赖初始化顺序 | `CONFIG_FML_CORE_SRC_FML_SN` |
| `fml/core/inc/fml_version.h` + `fml/core/src/fml_version.c` | 版本事实：`build.py` 每次编译用 `-DFML_FW_*` 注入，不落头文件 | `CONFIG_FML_CORE_SRC_FML_VERSION` |

### comm

| 文件 | 职责 | 开关 |
|---|---|---|
| `fml/comm/inc/fml_at.h` + `fml/comm/src/fml_at.c` | USART1 的 AT 控制口：`AT`、`AT+LOG?`、`AT+LOG=0/1`、`AT+LOGLEVEL?`、`AT+LOGLEVEL=CRITICAL…DEBUG`、`AT+RX?`、`AT+TX?`、`AT+HELP`。行缓冲 + 10 ms 轮询由 `apl_at` 驱动 | `CONFIG_FML_COMM_SRC_FML_AT` |
| `fml/comm/inc/fml_shell.h` + `fml/comm/src/fml_shell.c` | `/dev` shell 的 **REPL**：行缓冲 96 B、退格/溢出、VT100 光标、按空格分词、首词分发、提示符（`SN:cwd> `）、`/dev/uart/shell/{state,pins,stat}` 三个只读节点。命令表在 `fml_shell_cmd.c` | `CONFIG_FML_COMM_SRC_FML_SHELL` |
| `fml/comm/inc/fml_shell_cmd.h` + `fml/comm/src/fml_shell_cmd.c` | `/dev` shell 的**命令集**：`help` / `pwd` / `cd` / `ls [-a]` / `cat`·`read` / `echo >` / `write` / `uname` / `uptime` / `clear` / `logcat [-d|-c]`，含错误码短名与 `ls` 的目录合成（前缀去重）。不碰行缓冲与提示符 | `CONFIG_FML_COMM_SRC_FML_SHELL_CMD` |
| `fml/comm/inc/fml_shell_io.h` + `fml/comm/src/fml_shell_io.c` | REPL 与命令集两个 TU 的**共用底座**：输出（`puts`/`crlf`/`put_u32`）、分词（`streq`/`next_token`）、路径归一（`path_resolve`）、当前目录读写，以及 `FML_SHELL_*` 容量常量。不进应用层视野 | `CONFIG_FML_COMM_SRC_FML_SHELL_IO` |

`shell` 原是 1017 行的单个源文件（行装配/分词/分发与十几条命令挤在一起），已按「REPL / 命令集 / 共用底座」拆成
`fml_shell.c`（293 行，状态机）+ `fml_shell_cmd.c`（约 600 行，命令集）+ `fml_shell_io.c`（切词、路径归一、输出三件套），
接口分别在 `fml_shell.h` / `fml_shell_cmd.h` / `fml_shell_io.h`；三个 `.c` 各自能单独读，
加一条命令只动 `fml_shell_cmd.c`。代价是 user 档 `text` +304 B（跨 TU 的 `puts`/`token` 不再内联）。

### hmi

| 文件 | 职责 | 开关 |
|---|---|---|
| `fml/hmi/inc/fml_led.h` + `fml/hmi/src/fml_led.c` | 亮度 0..100、手动/自动模式、呼吸与渐变（节拍由调用方给的 `delay` 回调决定，本层不睡） | `CONFIG_FML_HMI_SRC_FML_LED` |
| `fml/hmi/inc/fml_beep.h` + `fml/hmi/src/fml_beep.c` | 开关状态与读取；响多久由调用方组合 `set(1) → delay → set(0)` | `CONFIG_FML_HMI_SRC_FML_BEEP` |
| `fml/hmi/inc/fml_key.h` + `fml/hmi/src/fml_key.c` | 20 ms 轮询、100 ms 消抖、短按/长按（2 s）/双键组合（5 s）。只出事件，不解释 Home/消音 | `CONFIG_FML_HMI_SRC_FML_KEY` |
| `fml/hmi/inc/fml_tpad.h` + `fml/hmi/src/fml_tpad.c` | 在 `bsl_tpad` 的原始 tick 上做基线、阈值与接近窗口（超过基线 1/8 视为有手靠近），带自检 | `CONFIG_FML_HMI_SRC_FML_TPAD` |

### storage

| 文件 | 职责 | 开关 |
|---|---|---|
| `fml/storage/inc/fml_vfs.h` + `fml/storage/src/fml_vfs.c` | 极简 VFS：路径→节点的静态注册与读写分发。没有 inode、缓存、挂载、目录树，目录语义在 shell 侧按路径前缀算 | `CONFIG_FML_STORAGE_SRC_FML_VFS` |
| `fml/storage/inc/fml_vfs_util.h` | 纯头：给节点回调用的 `static inline` 小工具（定长裁剪、十进制/十六进制格式化）。**不产生外部符号**，不是公开 API | 纯头，无 .c |
| `fml/storage/inc/fml_eeprom.h` + `fml/storage/src/fml_eeprom.c` | 把 `bsl_eeprom` 包成 5 个只读节点并做上电自检（写-读-还原） | `CONFIG_FML_STORAGE_SRC_FML_EEPROM` |

## `/dev` 节点表

| 路径 | 读写 | 内容 | 定义在 |
|---|---|---|---|
| `/dev/board/state` | r | 板级身份 | `fml_core.c` |
| `/dev/log/state` | rw | USART1 日志总开关 0\|1（等价 `AT+LOG=0/1`） | `fml_log.c` |
| `/dev/sn/state` | r | 板卡 SN（由 UID 派生） | `fml_sn.c` |
| `/dev/version/state` | r | 固件版本 | `fml_version.c` |
| `/dev/led/state` | rw | `auto` \| `manual` | `fml_led.c` |
| `/dev/led/r`、`/g`、`/b` | rw | 0..100 | `fml_led.c` |
| `/dev/beep/state` | rw | 0\|1 | `fml_beep.c` |
| `/dev/key/key1/state`、`/key2/state` | r | 0\|1 | `fml_key.c` |
| `/dev/tpad/state`、`/raw`、`/baseline` | r | 接近判定、原始 tick、基线 | `fml_tpad.c` |
| `/dev/eeprom/state`、`model`、`size`、`dump`、`selftest` | r | 在位、型号、容量、前 24 字节、自检结果 | `fml_eeprom.c` |
| `/dev/uart/shell/state`、`pins`、`stat` | r | 串口角色、引脚、丢包/错误计数 | `fml_shell.c` |

约定：一个属性一个节点，不把「型号 + 容量 + 在位」塞进一个 `state`；节点描述符必须静态生命周期，
注册表只存指针；`fml_vfs_register_errors()` 非 0 就是路径重复或表满，shell 里 `ls /dev` 会少东西。

## 分层约定

- 语义边界：`bsl` 决定「电平怎么写」，`fml` 决定「亮多久、消抖多少毫秒、阈值多少」，`apl` 决定「为什么亮」。
  写新功能先问自己这一句落在哪一层。
- 日志：本层统一 `fml_log_mod_puts(level, "模块", "...")`，一行一次写完，不在中间插 `put_dec` 拼半行。
- 时间：`fml` 不直接调 `osl_thread_delay_ms` 做业务节拍（避免在非任务上下文睡死），需要节拍的接口把 delay
  作为回调/参数传进来（`fml_led_handle_gradient` 就是这么做的）。

## 新增一个功能模块

1. `fml/<子目录>/inc/fml_<模块>.h` + `src/fml_<模块>.c`，自己的头第一个 include；
2. `static fml_node_t` + 构造函数里 `fml_core_register_node` / `fml_vfs_register`；
3. 需要 shell 访问就加 `/dev/xxx/...` 节点，而不是在 shell 里写一串 `if`；
4. `update` 自动生成 `CONFIG_FML_<子目录>_SRC_FML_XXX`，defconfig 默认开；
5. `build` 两档 + `check`；改动面涉及功能栈（shell/AT）时，记得整套开关，`check` N 段会拦半开。

## 相关

契约在 `.skills/`：`工程规格.md`（层依赖、命名）、`工程规格-运行时与驱动.md`（设备节点模型）、
`工程规格-裁剪与配置.md`（功能栈整套开关）、`代码风格.md`。