# scripts/test/ 功能测试用例

当前骨架的验收条目清单。能自动判定的稳定性部分由 `scripts/test/test.py` 承载，其余 B/M 类按表人工打勾。门禁（`verify` / `gate-selftest`）已于 2026-11-22 删除；本文件不参与交叉编译。

- DTS 链判据：`python scripts\build\build.py update` 必须零 dtc 诊断，产出 `out/dts/fire.dtb`（当前 79007 B）
- 构建判据：`python scripts\build\build.py build` 两档 exit 0、`-Werror` 零告警
- 只读盘查：`python scripts\build\build.py check` 报层边/无环/DTB/关键符号/API 面；它**不是门禁**，但输出应与当前树一致

## 判据分级

| 标记 | 含义 | 判定方式 |
|------|------|----------|
| **H** | host 自动 | 命令 exit code / 断言文本，无需硬件 |
| **B** | 板上自动 | ST-Link 或野火 FireDAP（CMSIS-DAP）+ OpenOCD（`python scripts/common/capture.py <问题> --probe dap`）读寄存器与 `.noinit`，或串口抓日志 |
| **M** | 人工目视/听感 | 灯态、蜂鸣、按键手感，需操作员按表判定 |

「现状」列：`已覆盖` = 已有自动断言；`手工` = 目前只能按本文步骤人工验证；`待补` = 建议补自动断言但尚未实现。

## A. 构建与生成链

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-B01 | 生成链幂等 | 干净工作区 | `build.py update` 连跑两次 | 两次 exit 0，末行为 `已生成 out/dts/fire.dts → fire.dtb（79007 字节）`；内容未变时 defconfig 不重写 | H | 已覆盖（人工比对哈希） |
| TC-B02 | 未知参数拒绝 | — | `build.py update --artifact`（少一个 s） | exit **2** 并打印 usage，不执行生成 | H | 已覆盖（argparse） |
| TC-B03 | 子命令 flag 白名单 | — | `build.py update --fast`、`build.py clean --variant user` | 均 exit **2** | H | 已覆盖 |
| TC-B04 | 源文件增删后重生成 | — | 在 `bsl/core/src/` 加一个 `.c` 并写进 Kconfig → `update` | `Makefile` 出现该目标，`out/<档>/.config` 含对应 `=y` | H | 已覆盖 |
| TC-B05 | 生成物落位 | — | `update` 后列 `project/dts/` 与 `out/dts/` | `project/dts/` 只有两份入库 dtsi；`out/dts/` 有单树 `fire.dts` 与 `fire.dtb`，不入库 | H | 已覆盖（`sync_dts` 的落地检查） |
| TC-B06 | 空 pinmap 表兜底 | 故意清空 pinmap xlsx 数据区 | `update` | 明确报错，不静默生成 0 脚 dtsi | H | 待补 |
| TC-B07 | API 面与镜像一致 | 已 `build` 且工具链在 PATH | `build.py check` | 自研头声明 161 个函数全部在镜像中有符号；零调用公开 API 不被 `--gc-sections` 丢掉 | H | 已覆盖 |
| TC-B08 | 判据不是空转（破坏性自检） | 已编 userdebug | `python scripts\test\test.py --only negative` | 七条判据（越级引用 / 层标签归属 / API 面 / 头守卫 / 复位原因映射 / 顶层设备节点无消费者 / 板级时钟两份事实不一致）逐个注入坏样本后 `check` 均 `== 不通过 ==` 且报出预期原因；还原后复跑通过，`git status` 干净；结果并进统一的 `out/tests/stability_*.json` 报告 | H | 已覆盖（2026-12-07 首次 7/7 PASS；2026-12-09 并入 `test.py --only negative`） |
| TC-B09 | 复位原因映射与枚举一一对应 | 已 `update` | `build.py check` | `复位原因映射 7 位与枚举一一对应，POR/BOR 先于 PIN，RMVF 在判定之后（IWDGRSTF→OSL_RESET_IWDG）`；漏一位、两位映射同一枚举、顺序判反、RMVF 提前写，任一出现即 `== 不通过 ==` | H | 已覆盖（2026-12-05 新增） |

## B. 启动、时钟、复位原因、看门狗

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-S01 | 正常上电启动 | 板子 + 电源 + CH340 串口 | `python scripts\test\test.py --only reset --cycles 3 --port COM3 --probe dap` | 3 轮都打印 `\r\n[FML][core] stm32f429: USART1 115200 debug ready\r\n`（52 字节，逐字节稳定），随后 `[FML][core] version <YYYYMMDD_VNN>\r\n`；`g_boot_stage=0`、`g_bsl_last_error=0` | B | 已覆盖（`test.py reset`） |
| TC-S02 | 启动阶段哨兵 | 同上 | `capture.py boot-stage` 读 `g_boot_stage` | `0xFFFFFFFF` = main 第一行早期哨兵；`1` = `HAL_Init` 失败（含 VOSRDY 超时/HSE/PLL）；`2` 保留；`3` = DTB 校验失败；`4` = LED app 任务创建失败（随后 `fml_panic(4U)`，三灯后每秒短鸣）或 LED 初始化/设色失败（不 panic、不响）；`5` = LED 任务进行中；`0` = LED app 任务完成初始化与设色 | B | 手工 |
| TC-S03 | 复位原因判定 | 分别制造：按 NRST、`NVIC_SystemReset`、喂狗停摆 | 每次复位后 `capture.py` 看 `g_reset_cause`、`g_reset_csr` | 引脚复位 → 5；软件复位 → 4；IWDG 超时 → 3；上电 → 7（优先级：低功耗 > WWDG > IWDG > 软件 > 引脚 > BOR > 上电，`osl/core/inc/osl_boot.h:16-24`） | B | 手工 |
| TC-S04 | 系统时钟 168 MHz + 48 MHz | — | `capture.py --probe dap` 读 `RCC->PLLCFGR`/`SystemCoreClock`/`PWR->CR` | 168 MHz（HSE 25 MHz、PLLM=25、PLLN=336、PLLP=2）、APB1 42 MHz、APB2 84 MHz；PLLQ=7 → 48 MHz，供 USB OTG FS/SDIO/RNG；`PWR->CR` 为 VOS=scale1（168 MHz 不需要 over-drive），`PWR->CSR` 的 VOSRDY 置位 | B | 已覆盖（启动快照） |
| TC-S05 | IWDG 非阻塞启动 | — | 上电后连续看 `capture.py` 两次采样 | 正常运行不触发 IWDG 复位；`g_iwdg_sync_fail` 保持 0；PR/RLR 在几个 tick 内落地，tick 不被几十毫秒阻塞 | B | 手工 |
| TC-S06 | IWDG 放行 | panic 后不复位 | 读 `g_panic_record.wd_sync_fail` | `osl_watchdog_relax()` 把超时拉到 ≈32.7 s 并启动计数器；`wd_sync_fail=0` 才说明 PR/RLR 真进了 LSI 域 | B | 手工 |
| TC-S07 | VOSRDY 超时返回错误 | 人为制造 VOSRDY 不就绪 | 上板 | 前置：`PWR->CR` 的 VOS 必须回读为 scale1，否则 `HAL_SystemClock_Config()` 直接返回 `HAL_ERROR`；切 168 MHz 后再严格等 VOSRDY，超时同样返回错误，`g_boot_stage=1`、panic 码 4，不静默继续 | B | 手工（本板 VOSRDY 在切频后才置位，实测 `PWR->CSR=0x00004000`） |

## C. LED

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-L01 | 按节点名映射 | 板子运行 | 读 `out/dts/fire.dts` 的 `leds` 节点 + 目视 | `led-r`/`led-g`/`led-b` 三个子节点各命中一次；顺序无关，`led-r@...` 的 unit address 允许；未知/重复名称返回 `BSL_ERR_LED_NODE (-11)` | B/M | 手工 |
| TC-L02 | 启动成功呼吸渐变 | 同上 | 目视 + 读 `TIM5->CCR1..3` | `apl_core_init` 成功后 `apl_core_start_tasks()` 遍历任务链表创建 LED 一个 app 任务（自注册）；LED 入口先 `fml_led_open()` 取 fml 句柄，再 `fml_led_handle_init()` 并清空三通道，随后 `fml_led_handle_play(..., osl_thread_delay_ms)` 循环播放红呼吸 → 绿呼吸 → 蓝呼吸 → 彩灯渐变；TIM5 CEN=1、`ARR=4199`、CCR1..3 在 0..4200 内随动画变化 | B/M | 手工+自动 |
| TC-L03 | 引脚错误细分 | 人为把 DTS 一个 led 的 gpios 指向不存在的端口 | `update` + `build` + 上板 | 不 panic：`g_boot_stage=4`、`g_bsl_last_error=BSL_ERR_LED_GPIO (-12)`，串口 banner 仍可能已打出 | B | 手工 |
| TC-L04 | 未初始化设色 | — | 直接调 `bsl_led_handle_set_level(bsl_led_open(), 0, 0, 0)` 且不先 `bsl_led_handle_init()`（host 侧或临时任务） | 返回 `BSL_ERR_LED_NOT_READY (-13)`，不写寄存器（传 `NULL` 句柄则返回 `BSL_ERR_INVAL (-3)`，是参数错不是未初始化） | H | 手工 |
| TC-L05 | PWM DTB 契约 | 改 `project/generate.py` 的 `leds`/`tim5` 节点 | `update` 后读 `out/dts/fire.dts` | `timer=<&tim5>`、`pwm-frequency=<20000>`、三个子节点各带 `pwm-channel=<1/2/3>` 且与 PH10/11/12 一一对应；缺失/重复/错配返回 `BSL_ERR_LED_PWM (-14)` | B | 手工 |
| TC-L06 | PWM 寄存器契约 | 板子运行 | `test.py --only all` | `led-pwm` PASS：`TIM5_CR1.CEN=1`、`ARR=4199`、`CCR=4200/4200/0`、`GPIOH MODER=0x2a`、`AFRH=0x222`，频率 20 kHz | B | 自动 |

## C2. 故障提醒（panic 蜂鸣器）

| ID | 用例 | 前置 | 步骤 | 预期 | 级 | 状态 |
|---|---|---|---|---|---|---|
| TC-FB01 | 正常启动静音 | 板子正常 | 上电，耳听 PI11 | 全程不响；`g_boot_stage=0`、`g_bsl_last_error=0` | M | 手工 |
| TC-FB02 | panic 后每秒短鸣 | 板子运行 | 触发任一 panic 码（如 `fml_panic(4U)` 或让 LED 任务创建失败） | 三灯播报约 1.2–1.5 s 后全亮，随后 PI11 每 1 s 拉高 100 ms；约 32.7 s 后 IWDG 复位，复位后停止 | M/B | 手工 |
| TC-FB03 | 非 panic 故障不响 | 临时把 DTB 的 LED gpios 改坏 | `update` + `build` + 上板 | `g_boot_stage=4`、`g_bsl_last_error=-12`；不 panic、不短鸣 | B | 手工 |

## C3. 按键 ×2（模拟按键，`test.py --only key`）

不需要手指：用调试口把 PA0 / PC13 临时切成推挽输出写 1（板上外部下拉、高有效），
等价于一次物理按压；结束时按注入前读到的 MODER/ODR 原值还原。这条链一旦某段断了，
"按键没反应"和"驱动没配"在现象上完全一样，所以分层断言。

| ID | 用例 | 前置 | 步骤 | 预期 | 级 | 状态 |
|---|---|---|---|---|---|---|
| TC-K01 | 上电静态 | 板子运行、shell 口（USART3） | 读 `GPIOA MODER` / `GPIOC MODER`，`cat /dev/key/key1/state`、`key2/state` | 两键 MODER 均为 `0b00`（输入）；两个 state 均为 `0`（外部下拉、未按） | B | 自动 |
| TC-K02 | KEY1 短按 | 同上 | 拉高 PA0 1500 ms（< 2 s 长按门限），期间读 `key1/state` | 按住期间 state=`1`；logcat 命中 `[APL][hmi] KEY1 short: wake + home`；松开后 state 回 `0` | B | 自动 |
| TC-K03 | KEY1 长按 | 同上 | 拉高 PA0 2300 ms（> 2 s） | logcat 命中 `KEY1 long: screen sleep` | B | 自动 |
| TC-K04 | KEY2 短按 | 同上 | 拉高 PC13 900 ms | logcat 命中 `KEY2 short: alarm ack`，`key2/state` 松开回 `0` | B | 自动 |
| TC-K05 | KEY2 长按 | 同上 | 拉高 PC13 2300 ms | logcat 命中 `KEY2 long: screen lock toggle` | B | 自动 |
| TC-K06 | 双键组合 | 同上 | 两口同时拉高 5800 ms（> 5 s 组合门限） | logcat 只命中 `combo 5s: maintenance request`；同一窗口内**不得**出现 `KEY1 long`/`KEY2 long`（组合候选期间压掉单键事件） | B | 自动 |
| TC-K07 | 引脚还原 | 同上 | 全部用例跑完后重读两键 MODER/ODR | 与注入前读到的原值逐位相同，无残留输出/悬空拉高 | B | 自动 |
| TC-K08 | 空跑对照 | 同上 | 清 `logcat` 后静置 1.4 s（不注入）再读 | 环里不得出现任何 `KEY1`/`KEY2`/`combo 5s` 行——防止前面每项 PASS 其实是旧行残留 | B | 自动 |
| TC-K09 | 注入机制自证 | 同上 | 用同一条 `mww` 路径拉高 PI11 250 ms，会话内读 `GPIOI->ODR`/`IDR` | `ODR`/`IDR` 的 bit11 均为 1（pad 真升高、蜂鸣器可闻），说明注入动作确实驱动了引脚而非只改影子；随后还原 | B | 自动 |
| TC-K10 | 按键响铃 | 同上（V330 起按键带 `apl_key_beep`） | 短按松开后、长按扣住 2 s 时，各在 `GPIOI->ODR` 上高频采样 | 两处都能采到连续 ≈60 ms 的 bit11=1 脉冲；一次按压只响一次（长按松手不补响） | B/M | 自动（M 耳听复核） |

## C4. 电容触摸键 PA5（第三颗键，需手指）

`apl_tpad` 把 fml 的"按下"布尔量变成上升沿事件，采样搭在 key 任务 20 ms 节拍上 3:1 分频
（60 ms 一次、每次放电 5 ms 忙等）。这颗键**不能用引脚注入模拟**：它测的是 TIM2_CH1 上
感应焊盘的充电时间，把 PA5 拉成推挽输出等于短路焊盘，只会得到"基线异常"。所以按下动作
必须手指完成，其余断言仍用 shell / DAP 取证。

| ID | 用例 | 前置 | 步骤 | 预期 | 级 | 状态 |
|---|---|---|---|---|---|---|
| TC-P01 | 上电静态 | 板子运行、shell 口（USART3） | `cat /dev/tpad/baseline`、`cat /dev/tpad/state`；DAP 读 `g_apl_tpad_state`（`nm` 取地址） | baseline 落在 50–400000（现场 457–475）；state=`0`；`ready` 字节=1、`touch_short_count=0`；init 失败时 logcat 有 `[APL][hmi] probe failed` | B | 手动 |
| TC-P02 | 触摸响铃 | 同上，J78 跳帽盖好 | 手指按一下感应焊盘（触到即松，勿按住不放） | 一声 ≈60 ms"嘀"；logcat 命中 `[APL][hmi] touch short: wake + home + beep`；`touch_short_count` +1；手一直搭着不再连发 | B/M | 手动 |
| TC-P03 | 触摸不误触 | 同上 | 手指靠近焊盘 3–5 mm 悬停 5 s 不接触 | state 保持 `0`、无事件无蜂鸣（贴近实测 +29，低于 65 置位门限） | M | 手动 |

## D. 调试串口与日志

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-U01 | 串口参数 | USB-TTL 接 PA9/PA10 | 串口助手 115200 8N1 | `userdebug` 收到 banner；`user` 默认静默，发 `AT+LOG=1` 后收到 `OK` + banner；实例/波特率/TX/RX 来自 DTB 的 `brd,usart-ch340` 节点（`reg=<0x40011000 …>`、`baud=<115200>`、`tx-port="A"/tx-pin=<9>`、`rx-port="A"/rx-pin=<10>`）；当前实现要求 `USART1_BASE`、端口 A、引脚 ≤15 | B | 已通过（V335） |
| TC-U02 | 运行期日志等级 | `userdebug` 档 ELF + CH340 | 不改源码；`AT+LOGLEVEL?`、`AT+LOGLEVEL=ERROR`、按 KEY1、`AT+LOGLEVEL=INFO`、按 KEY1、`AT+LOGLEVEL?` | `?` 回 `+LOGLEVEL:INFO`+`OK`；设 ERROR 后 `[APL][hmi]` 被过滤；设回 INFO 后恢复；最后 `?` 回 `+LOGLEVEL:INFO`。banner/version 是启动握手，任何等级下都保留 | B | 手工 |
| TC-U03 | 环形缓冲 | 人为让串口输出大量日志 | panic 或 `fml_log_dump_ring()` | `fml_log` 的 256 B 环形缓冲保留最近字节，panic 前倒出；UART 未就绪时保留不丢，不阻塞等 UART | B | 手工 |
| TC-U04 | label 展示裁剪 | — | 读启动 banner | DTB label `USART1_CH340` 原样保存在 `bsl_serial_label()`，banner 由 `fml_log` 截到 `_` 前输出 `USART1`；banner 黄金串与 `test.py` 的 `BANNER` 逐字节一致 | H/B | 手工 |
| TC-U05 | user 档日志默认关 | `user` 档 ELF + CH340 串口 | 复位后不发命令抓 3 s；再发 `AT+LOG=1` | 复位后 3 s 内无 banner/日志；`AT+LOG=1` 回 `OK`，随后补发 `\r\n[FML][core] stm32f429: USART1 115200 debug ready\r\n` 与 `[FML][core] version <YYYYMMDD_VNN>\r\n` | B | 手工 |
| TC-U06 | AT 开关幂等 | `userdebug` 档 ELF + CH340 | `AT`、`AT+LOG?`、`AT+LOG=0`、`AT+LOG?`、`AT+LOG=1`、`AT+UNKNOWN` | 依次回 `OK`、`+LOG:1`+`OK`、`OK`（随后日志静默）、`+LOG:0`+`OK`、`OK`（日志恢复）、`ERROR`；`AT+LOG=1` 在 `user` 档额外补发 ring 内容 | B | 手工 |
| TC-U07 | AT 等级边界 | `userdebug` 档 + CH340 | `AT+LOGLEVEL=?`、`AT+LOGLEVEL=crit`、`AT+LOGLEVEL=err`、`AT+LOGLEVEL=warn`、`AT+LOGLEVEL=inf`、`AT+LOGLEVEL=dbg`、`AT+LOGLEVEL=4`、`AT+LOGLEVEL=9`、`AT+LOGLEVEL=OFF` | 五个短名分别回 `OK`；`4` 回 `OK` 且 `?` 为 `DEBUG`；`9`/`OFF`/`=?` 回 `ERROR`；等级不改变 `AT+LOG` 的 0/1 状态 | B | 手工 |
| TC-U08 | USART1 寄存器与波特率 | V335 + DAP | `mdw 0x40011000 8`、`mdw 0x40020000 1`、`mdw 0x40020024 1` | CR1=`0x202C`（UE\|TE\|RE\|RXNEIE，端口真使能）；BRR=`0x2D9`=729 → 84 MHz/729=115226 Bd（偏差 +0.02%，容限 ±2%）；SR=`0xD0`（TXE\|TC\|IDLE）；GPIOA MODER 中 PA9/PA10 均 `0b10`、AFRH=`0x770`（AF7=USART1） | B | 已通过（V335） |
| TC-U09 | 双向实通与计数 | CH340 在 COM6、V335 | 连发 `AT`、`AT+HELP`、`AT+LOG?`、`AT+LOGLEVEL?`、`AT+RX?`、`AT+TX?`、`AT+BOGUS`，再 `AT+LOG=0`/`AT+LOG=1` | 全部按协议应答（`OK`/`+HELP…`/`+LOG:1`/`+LOGLEVEL:INFO`/`+RX:0,0`/`+TX:0`），`AT+BOGUS` 回 `ERROR`；`AT+LOG=0` 后日志静默而 `AT` 仍回 `OK`；全程 `+RX:0,0`、`+TX:0` 说明接收无丢字节/帧错误、发送环无丢弃 | B | 已通过（V335） |

## E. FreeRTOS 线程与健康统计

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-T01 | 当前任务集 | — | `capture.py`/GDB 看任务列表 | 4 个 app 任务：`"led"`、`"key"`、`"at"`、`"shell"`（均 256 词、优先级 1）+ idle；任务池 4 个槽位占满；没有 `"mon"`/`led_blink`/`button` 等其它应用任务 | B | 手工 |
| TC-T02 | 静态栈对齐 | — | `arm-none-eabi-nm` 看 `s_task_stack` 地址 + 读 `osl_thread.c` | `s_task_stack`/`s_idle_stack` 地址按 `portBYTE_ALIGNMENT`（8 B）对齐；`_Static_assert` 编译期校验尺寸是 8 的整数倍 | H | 已覆盖（编译期） |
| TC-T03 | 任务 API 边界 | — | host 侧调用 `osl_thread_create()` 传 `fn=NULL`/`name=NULL`/priority≥2/stack_words=0 | 全部返回 `-1`，不落到 FreeRTOS 的 `configASSERT`；合法参数返回 0 | H | 手工 |
| TC-T04 | 栈水位未启动保护 | 调度器启动前 | 调 `osl_thread_stack_high_watermark()` | 返回 `0xFFFFFFFF`（UNSET），不解引用空 `pxCurrentTCB` | H | 手工 |
| TC-T05 | 堆最小剩余语义 | 运行 ≥10 s | 读 `g_heap_free_min` | 未用堆时为 `0xFFFFFFFF`（UNSET）；见过非 0 采样后才记录下界；已用堆后真耗尽保留 0，不误映射成 UNSET | B | 手工 |
| TC-T06 | 槽号越界 | 人为把健康统计槽号写越界 | 上板 | `g_stack_slot_err` 递增，不越界写数组 | B | 手工 |
| TC-T07 | app 栈水位 | 上板运行 ≥1.2 s | 读 `g_stack_free_min[0..3]` | 槽 0/1/2/3 为非 `0xFFFFFFFF` 且在 `1..256` word 内；shell 槽 3 与 AT 槽 2 与 key 槽 1 的读数用 GDB 复核 | B | 自动（并入 reset-不变量/soak） |
| TC-T08 | 第 5 个任务拒绝 | — | 注册第 5 个 app 任务 | `osl_thread_create()` 返回 `-1`，不越界写静态池；需同时放大 `OSL_THREAD_MAX` 与 `OSL_HEALTH_STACK_SLOTS` | B | 手工 |

## F. shell（USART3 /dev 设备节点 + fml_vfs）

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-SH01 | 串口连通 | 外部 3.3 V USB-TTL：TTL RX→PC10，TTL TX→PC11，GND 共地；拔 SD 卡 | 115200 8N1 打开终端，回车 | 提示符为 `<16 位 hex>:/> `（`SN` + `:` + 当前目录 + `> `，开机在根），SN 前一行是 `[sn] <16 位 hex>` | H | 已通过（V115） |
| TC-SH02 | 设备枚举（按层） | 同上 | `help`；`ls`；`cd /dev`；`ls`；`cd led`；`ls` | `help` 含 `pwd`/`cd`/`ls [-a]`/`uname`/`uptime`/`clear`；根下 `ls` 只回 `dev/`；`/dev` 下回 10 个设备目录：`led/` `beep/` `key/` `board/` `version/` `uart/` `log/` `tpad/` `eeprom/` `sn/`；`cd led` 后回 `state` `r` `g` `b` | H | 已通过（V117） |
| TC-SH03 | 只读节点 | 同上 | `cat /dev/board/state`、`cat /dev/version/state`、`cat /dev/uart/shell/state`、`cat /dev/key/key1/state` | 返回板卡标识、`YYYYMMDD_VNN`、`USART3_SHELL 115200 8N1`、按键 0/1；`cat /dev/uart/shell/pins` 回 `TX=PC10 RX=PC11`，`cat /dev/uart/shell/stat` 回 `rx_drop=0 rx_err=0 tx_drop=0` | H | 已通过（V117） |
| TC-SH04 | 蜂鸣器写 | 同上 | `echo 1 > /dev/beep/state`，再 `echo 0 > /dev/beep/state` | 第一声蜂鸣器持续响；第二条关闭；`cat /dev/beep/state` 返回最近状态 | H | 待上板 |
| TC-SH05 | LED 手动接管 | 同上 | `echo 50 > /dev/led/r`；`cat /dev/led/state`；`echo auto > /dev/led/state` | 红灯固定 50%，`cat` 返回 `manual`；写 `auto` 后动画恢复、`cat` 返回 `auto` | H | 待上板 |
| TC-SH06 | 参数校验 | 同上 | `echo 101 > /dev/led/r`、`echo 2 > /dev/beep/state`、`cat /dev/nope`、`write /dev/led/state 50` | 前三条回 `EINVAL`/`ENOENT`，最后一条回用法错误；不改变硬件状态 | H | 待上板 |
| TC-SH07 | 不占 USART1 | 同上 | shell 连续执行 `ls` 的同时，USART1 发 `AT`/`AT+LOG?` | USART1 的 AT 应答和日志不受影响；shell 输出只从 USART3 出 | H | 待上板 |
| TC-SH08 | 启动回归 | V37 | `python scripts\test\test.py --only reset --port COM3 --cycles 3 --probe dap` | `PASS 5 / FAIL 0`，每轮 `boot_stage=0`、`bsl_err=0` | H | 已通过（V37） |
| TC-SH09a | 日志开关（shell 侧） | `user` 档上电，shell 接 USART3 | `cat /dev/log/state`；`echo 1 > /dev/log/state`；USART1 侧看日志；`echo 0 > /dev/log/state`；再 `cat /dev/log/state` | 依次得到 `0` → `OK`（USART1 开始出五层日志，并补发 ring 里最近 ≤256 B）→ `OK`（USART1 静默）→ `0`；与 `AT+LOG=1/0` 效果一致；写 `2` 回 `EINVAL` | H | 待上板 |
| TC-SH09 | 节点归属与枚举顺序 | 已构建 | 源码检查各 `fml_*.c` 的 `fml_vfs_register()`；上板 `ls /dev` | `fml_shell.c` 只有 `uart/shell` 下 state/pins/stat 三个节点；其余节点由功能模块各自注册；`ls /dev` 顺序固定为 `led/` `beep/` `key/` `board/` `version/` `uart/` `log/` `tpad/` `eeprom/` `sn/` | H | 已通过（V117） |
| TC-SH10 | logcat 回看与跟随 | `user` 档上电，只接 USART3 | `logcat -d`；`logcat`；触发一条日志；按任意键；`logcat -c`；`logcat -d` | `-d` 首行 `[logcat] <n> B, lost 0 B, uptime <ms> ms`，`n` 数百字节，随后读出 banner 与 `[FML]`/`[APL]` 启动行（USART1 在 `user` 档完全静默，仍须读到），读完即回提示符；`logcat` 先补同内容再打 `-- logcat: following, any key to stop --`，新日志实时出现，按键回 `-- logcat stopped --`；`-c` 回 `logcat: buffer cleared`，随后 `-d` 的 `n` 为 0；`logcat -x` 回 `usage: logcat [-d\|-c]` | H | 待上板 |
| TC-SH11 | 目录切换 | 同上 | `pwd`；`cd /dev/led`；`pwd`；`cd ..`；`cd`；`cd /dev/version`；`cd nope` | `pwd` 依次为 `/`、`/dev/led`、`/dev`、`/`；提示符从 `:/>` 变 `:/dev/led>` 再退回；`cd /dev/version` 现在能进（已是目录）；指到节点上 `cd /dev/led/r` 回 `ENOTDIR: not a directory`；`cd nope` 回 `ENOENT: no such directory`；`cd` 无参回根 | H | 已通过（V117） |
| TC-SH12 | ls 权限列 | 同上 | `ls -a /dev`；`cd /dev/led` 后 `ls -a` | 每行形如 `<权限> <名字>[<描述>]`：目录 `dr-x`（名字带 `/`），只读节点 `r--`，可读写节点 `rw-`；`/dev` 下 10 行形如 `dr-x led/`、`dr-x sn/`（目录行不带描述）；`/dev/led` 下 `rw-  state  LED mode auto|manual`、`rw-  r  LED red 0..100`；`ls -l` 之类的非法开关回 `usage: ls [-a] [path]` | H | 已通过（V117） |
| TC-SH13 | 相对路径读写 | 同上 | `cd /dev/led`；`cat r`；`echo 40 > r`；`cat r`；`cat .`；`cat ..`；`cat /dev` | 相对路径解析到 `/dev/led/r`，写入回 `OK` 且 `cat r` 读到写入值；`cat .` 回当前目录内容（`EISDIR`），`cat ..`、`cat /dev` 均回 `EISDIR: is a directory` | H | 已通过（V112） |
| TC-SH14 | 基础命令 | 同上 | `uname`；`uptime`；`clear`；`ls /none`；`ls /dev/../dev/uart`；`cat /dev/./led/r` | `uname` 回 `stm32f429 freertos <YYYYMMDD_VNN>`；`uptime` 回 `up <s>.<mmm> s` 且随上电时间增长；`clear` 回 32 个空行（不出现 ESC 字节）；`ls /none` 回 `ENOENT`；`..`/`.` 归一后 `ls /dev/../dev/uart` 回 `shell`、`cat /dev/./led/r` 读到当前红灯值 | H | 已通过（V112） |
| TC-SH15 | 只读目录语义 | 同上 | `mkdir /dev/x`；`rm /dev/log/state`；`touch /a` | 三条均回 `unknown command; type 'help'`（目录由节点路径合成，没有建/删语义，命令不提供） | H | 已通过（V112） |
| TC-SH16 | read 命令 | 同上 | `read /dev/version/state`；`cd /dev/led` 后 `read r`；`read`；`read /dev`；`read nope` | `read` 与 `cat` 同一套读路径：版本号、相对路径灯值都能读到；无参回 `EINVAL`，指目录回 `EISDIR: is a directory`，不存在回 `ENOENT`；`help` 里列 `read <path>` | H | 已通过（V113） |
| TC-SH17 | 板卡 SN | 同上 | 上电看提示符；`cat /dev/sn/state`；`read /dev/sn/state`；复位（pyocd reset）后再看提示符；`ls -a /dev` | 提示符 `:` 前是 16 位大写 hex（例 `0048003C31335101`），**没有** `F429-` 型号前缀，与 UID[0]/UID[1] 一致；`/dev/sn/state` 读回同一串；复位前后完全一致；`ls -a /dev` 里 `dr-x sn/` 在列 | H | 已通过（V117） |
| TC-SH18 | eeprom 属性节点（一属性一节点） | 同上 | `ls /dev/eeprom`；`cat /dev/eeprom/state`；`cat /dev/eeprom/model`；`cat /dev/eeprom/size`；`cat /dev/eeprom/dump`；`cat /dev/eeprom/selftest` | `ls` 列出 `state` `model` `size` `dump` `selftest` 五项；state 回 `present`（板载 24C02 在位）或 `absent`；model 回 `24c02`（换 24C64 只改 DTS）、不在位回 `-`；size 回 `256`（24C64 回 `8192`）、不在位回 `-`；dump 24 字节十六进制；selftest `1`/`0`。型号与容量**不在** state 里拼串 | H | 已通过（V118） |
## G. panic 播报与记录

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-P01 | 码 1 调度器失败 | 人为让 IDLE 创建失败 | 上板 | PH10/11/12 三灯二进制播报 **001** ×4 轮 → 全亮 → 关中断 → 每秒短鸣 100 ms，约 32.7 s 后 IWDG 复位 | M | 手工 |
| TC-P02 | 码 4 时钟失败 | 拔掉/短接 HSE 使起振失败，或制造 VOSRDY 超时 | 上板 | 播报 **100**；`g_boot_stage == 1`；`g_bsl_last_error == -1`（BSL_ERR_IO）；三灯后每秒短鸣 | M/B | 手工 |
| TC-P03 | 播报轮次与收尾 | 任意 panic | 计时 | 4 轮逐位 + 末段全亮，此后灯不再变化；蜂鸣器每 1 s 响 100 ms，直到 IWDG 复位 | M | 手工 |
| TC-P04 | 记录可读 | panic 后不复位（halt） | `capture.py` 读 `g_panic_record` | `fault_kind`/`assert_file`/`task_name` 三项与触发原因一致；记录在 `.noinit` 跨复位保留 | B | 手工 |
| TC-P05 | 码值域与钳位 | — | 人工核对 | 每处 `osl_panic_report`/`fml_panic` 实参都是 `OSL_PANIC_*` 名或 0..7 字面量；播报值钳到上界、原始值留在 `g_panic_record.code` | H | 待重建判据 |

## G. 设备树 / bsl 契约

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-D01 | 单根 dts + dtc 零诊断 | — | `build.py update` | 合成 `fire.dts` 只有一个 `/ { }`；dtc 无任何 Warning/Error，退出码 0 | H | 已覆盖（`sync_dts` 的 dtc 口径） |
| TC-D02 | 9 个 GPIO 控制器 | — | 同上 | `gpioa..gpioi` 各带 `gpio-controller`、`#gpio-cells=<2>`、`brd,port`、`reg` | H | 已覆盖 |
| TC-D03 | pinmap 140 脚 | — | 同上 | `parse_pinmap_index` 140 条，`gpio_p*` label 与索引键一一对应 | H | 已覆盖 |
| TC-D04 | 板级 overlay 覆盖 | — | 同上 | 140 个 `&gpio_p*` 覆盖 A–I 九端口，文件无根 | H | 已覆盖 |
| TC-D05 | FDT 边界校验 | — | 改坏 DTB 头/结构块/字符串块后上板 | 返回细分错误：`SHORT -4`/`MAGIC -5`/`TOTAL -6`/`VERSION -7`/`STRUCT -8`/`STRINGS -9`/`LAYOUT -10`；不越界读、不回绕绕过 | H/B | 手工 |
| TC-D06 | 属性读取加固 | — | 构造字符串属性无 NUL / cells 长度非 4 倍数 | `bsl_fdt_prop_string()` 返回失败；`bsl_fdt_prop_cells()` 返回 0 不静默截断 | H | 手工 |

## H. 双档构建、体积与发布快照

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-R01 | user 档可编译 | — | `build.py build --variant user` | exit 0；`text=109280 / data=232 / bss=9240`（2026-12-01 V37 基线），出 elf/hex/bin/map | H | 已覆盖 |
| TC-R02 | userdebug 档可编译 | — | `build.py build --variant userdebug` | exit 0；`text=115520 / data=236 / bss=9240`（2026-12-01 V37 基线），含断言与日志 | H | 已覆盖 |
| TC-R03 | 体积记录 | — | `arm-none-eabi-size out/<档>/objects/target/stm32f429_20261201_V37.elf` | **无上限判据**；以 TC-R01/R02 当前值为基线，明显跳变时人工复核 | H | 手工 |
| TC-R04 | 发布快照四件套 | 构建成功 | 列 `out/<档>/release/<时间戳>/` | elf/hex/bin/map 四份齐全且大小非零 | H | 已覆盖 |
| TC-R05 | 产物强符号 | — | `arm-none-eabi-nm <elf>` | `main`、`vTaskStartScheduler` 为强符号；四个 fault handler 为 `T` 且不等于 `Default_Handler` | H | 手工 |

## I. 刷机与调试工具

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-F01 | OpenOCD 刷写 | OpenOCD 已装、ST-Link 或野火 DAP 连接 | `python scripts\flash\flash.py`（默认 ST-Link）/ `python scripts\flash\flash.py flash --probe dap` | 默认取 `out/userdebug/objects/target/stm32f429_20261201_V37.elf`，`verify reset exit` 后板子重启运行 | B | 已覆盖（已验证 `Verified OK`） |
| TC-F02 | 现场快照可生成 | 同上 | `python scripts\common\capture.py <问题>` | 生成 `docs/archive/debug/<问题>_YYYY_MM_DD-HH_MM_SS/snapshot.md`，含 PC/LR 符号、`g_boot_stage`、`g_bsl_last_error`、panic、RCC/PWR/GPIOH | B | 手工 |

## J. 稳定性回归（`scripts/test/test.py`）

`--only dtb|key|reset|shell|fault|soak` 可单跑；报告落 `out/tests/stability_<时间戳>.json`；退出码 0 = 无 FAIL。无串口时 reset/soak 明确 FAIL，不再用 SKIP 伪装通过。`--variant user` 时 `reset` 会在复位后发 `AT+LOG=1`，剥掉 `OK\r\n` 后按同一 banner 黄金串判稳定。`--only fault` 会真的把板子打进 panic 再等看门狗复位（约 30 s），只在需要验故障现场时单独跑；`--only all` 也会带上它。`--only key` 用 DAP 拉引脚模拟按压（明细见 C3 节），会占用 shell 口约 20 s。

| ID | 目标功能 | 前置 | 步骤 | 期望 | 判据 | 现状 |
|----|----------|------|------|------|------|------|
| TC-S01 | 镜像 DTB 不陈旧 | 已 `update` + `build` | `--only dtb` | ELF `.dtb` 段与 `out/dts/fire.dtb` 逐字节一致（尾部对齐填充全零、`totalsize` 与文件等长） | H | 已覆盖（反证：改 dtb 一字节 → 偏移报红） |
| TC-S02 | 启动串口逐字节稳定 | 串口在位 | `--only reset --cycles N` | N 轮 banner 均为 52 字节同内容；其后运行日志必须为 `[层][模块] ` 开头（层标签 `APL/FML/BSL/OSL/HAL`，模块 2–8 字符）、`\r\n` 收尾 | B | 已覆盖 |
| TC-S03 | 运行态轮间一致 | 同上 | 同上 | 除 `g_tick_ms` 外五个字段（启动阶段/bsl 错误/看门狗同步/堆下界/槽号越界）逐轮相同；栈水位三个槽按 **±8 word 带宽**比（`STACK_BAND_WORDS`）——高水位含抢占时机，逐字节相等本来就不成立（2026-12-06 上板实测 175/177、188/190、238..245） | B | 已覆盖 |
| TC-S08 | 栈水位绝对下限 | 同上 | 同上 | 三个槽都 ≥ 48 word（`STACK_FLOOR_WORDS`，栈共 256 word）；低于下限直接 FAIL | B | 已覆盖 |
| TC-S09 | 板上 shell 冒烟 | USART3 那一路的 USB-TTL | `--only shell`（口自动探：谁回 `commands:` 就是谁） | 9 条命令（help/pwd/ls/ls -a/uname/uptime/cat/未知命令/非法写入）回包含期望文本且都回到 `<sn>:<cwd>> ` 提示符；`logcat -d` 有抬头、`[FML][core] version` 行与 `[FML][core] hse 25000000 lse 32768` 行，且**每条记录独立成行**（粘行 FAIL） | B | 已覆盖（2026-12-06 上板） |
| TC-S10 | 硬故障现场 | 探针在位 | `--only fault`：把 PC 指到 `0xFFFFFFFE` 再放行 | `g_panic_record` 变为 `magic=PANC`、`code=6`、`fault_pc=0xfffffffe`；`seq` 口径分两种：**此前有有效现场时**在上一次基础上 +1，**没有现场时**（刚刷机/断过电，.noinit 是随机值）从 1 起；`fault_kind` 落在 MemManage 族 | H | 已覆盖（2026-12-06 上板，V157/V160 各一轮） |
| TC-S11 | panic 三灯全亮 | 同上 | 同上，读 `GPIOH->ODR` | PH10..12 全为 0（LED 低电平点亮），即 `PANIC_LED_MASK` 生效 | B | 已覆盖 |
| TC-S12 | 关中断自旋被看门狗咬断 | 同上 | panic 后不干预，等 `IWDG` 32.7 s | 30 s 左右重新收到 52 字节 banner；`RCC->CSR` 的 `IWDGRSTF`（bit29）置位 | H | 已覆盖（实测 28.8 s） |
| TC-S13 | 现场跨复位保留 | 同上 | 复位后读 `g_panic_record` | `.noinit` 里的 `magic/code/seq` 原样保留（seq 不因复位自增，只有新 panic 才 +1） | H | 已覆盖 |
| TC-S04 | 启动不变量 | 同上 | 同上 | `g_boot_stage=0`、`g_bsl_last_error=0`、`g_iwdg_sync_fail=0`、`g_stack_slot_err=0`；`g_heap_free_min` 为 UNSET 或 0 或 ≤1 KB | B | 已覆盖 |
| TC-S05 | tick 不漂移 | 同上 | `--only soak --soak T` | `Δg_tick_ms / Δ墙钟` ∈ [0.97, 1.03]；tick 不回落 | B | 已覆盖（30 s 实测） |
| TC-S06 | 长跑无意外重启 | 同上 | 同上 | 期间串口不出现 banner 片段 | B | 已覆盖 |
| TC-S07 | 时钟契约 168 MHz + 48 MHz | 探针在位 | `--only all` 内含 `check_clock` | `RCC->PLLCFGR` 的源=HSE、M/N/P/Q=25/336/2/7；`CFGR` SWS=2；`PWR->CR` VOS 位=1 | B | 已覆盖 |

## 使用约定

1. 每次改代码 → `update` → `build`，再按本表 H 类逐条对表；B/M 类在板子上按需抽测。
2. 跑失败或出现非预期现象时，按 `.skills/工程规格.md`「问题分析记录（docs/archive/debug/）」在 `docs/archive/debug/<问题>_时间/analyze.md` 留痕，再改代码。
3. 新增用例：在对应小节追加 `TC-*` 行，写清「可判定期望 + 判据来源」；能脚本化的优先落到 `update` 的 dtc 零诊断或 `build` 的退出码，或追加进 `scripts/test/test.py` 的检查项（新增符号只改 `SYMS` 与一条不变量即可）。
4. 本文件只描述**验收条目**，不重复静态判据细节（见 `.skills/工程规格.md`）。






