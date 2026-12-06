#ifndef OSL_BOOT_H
#define OSL_BOOT_H

#include <stddef.h>
#include <stdint.h>

/*
 * 启动期的两个事实来源：复位原因与独立看门狗。
 *
 * 为什么放在 osl：两者都只依赖 RCC / IWDG 寄存器，不需要 HAL 驱动，也不该让
 * 应用层自己写寄存器；而调用点（HAL_InitTick、tick hook、panic 播报）都在 osl 里。
 */

/* 复位原因：一次复位可能多个标志同时置位，按“越底层越优先”的顺序判定。 */
typedef enum {
    OSL_RESET_UNKNOWN = 0,
    OSL_RESET_LOW_POWER = 1, /* LPWRRSTF：低功耗模式下复位 */
    OSL_RESET_WWDG = 2,      /* WWDGRSTF：窗口看门狗（本工程未启用） */
    OSL_RESET_IWDG = 3,      /* IWDGRSTF：独立看门狗，说明有人卡死过 */
    OSL_RESET_SOFTWARE = 4,  /* SFTRSTF：NVIC_SystemReset / 软件复位 */
    OSL_RESET_PIN = 5,       /* PINRSTF：NRST 引脚（复位键） */
    OSL_RESET_BOR = 6,       /* BORRSTF：欠压复位 */
    OSL_RESET_POWER_ON = 7,  /* PORRSTF：上电 */
} osl_reset_cause_t;

extern volatile osl_reset_cause_t g_reset_cause;
extern volatile uint32_t g_reset_csr; /* RCC->CSR 原始值，对照手册用 */
extern volatile uint32_t g_iwdg_sync_fail; /* IWDG SR 同步等待失败次数（PR/RLR 未被确认生效） */

/*
 * 启动阶段，跨复位保留（.noinit）：
 *   0xFFFFFFFF = 上电/复位后 main 尚未完成第一阶段（早期哨兵，冷上电可读到）；
 *   1 = HAL_Init() 失败（含它内部的 HAL_SystemClock_Config）；
 *   2 = 保留：旧 SystemClock_Config 独立阶段已并入 HAL_Init，当前不再产生；
 *   3 = bsl_core_peripheral_init() 失败（内嵌 DTB 头部/边界/token 树校验不通过）；
 *   4 = app 任务创建失败，或 LED app 任务里的 fml_led_handle_init()/fml_led_handle_set_level() 失败
 *       （不 panic；4 为粘滞失败态，不允许后续 0 覆盖）；
 *   5 = apl_core_init() 已成功、app 任务尚未完成初始化；
 *   6 = VFS 节点注册失败（节点表满 / 路径重复）：那条设备不会出现在 /dev；
 *   7 = key app 任务初始化失败（fml_key_handle_init() 不过）；
 *   8 = AT/日志串口的 bsl_serial_init() 失败：USART1 起不来，AT 通道与日志同时没有；
 *   9 = shell app 任务初始化失败（bsl_shell_init() 不过，USART3 起不来）。
 *   0 = apl_core_init() 与四个 app 任务（led/key/at/shell）全部初始化成功。
 *
 * main 第一行写 0xFFFFFFFF，apl_core_init 成功后再写 5；app 任务创建失败时 main 写 4，
 * 只有四个 app 任务都就绪才可能停在 0，否则停在第一个出错的阶段码上。
 * 4/6/7/8/9 都是粘滞失败态：`osl_boot_stage_note(0)` 不能在它们之后把故障覆盖成“启动成功”。
 * 它们之间也保留第一个：一次启动只报最先出问题的那个子系统，避免后到的故障把
 * 先到的现场顶掉。
 */
#define OSL_BOOT_STAGE_EARLY 0xFFFFFFFFUL
#define OSL_BOOT_STAGE_OK 0U
#define OSL_BOOT_STAGE_HAL 1U
#define OSL_BOOT_STAGE_RESERVED 2U
#define OSL_BOOT_STAGE_FDT 3U
#define OSL_BOOT_STAGE_LED_FAIL 4U
#define OSL_BOOT_STAGE_LED_BUSY 5U
#define OSL_BOOT_STAGE_VFS_FAIL 6U
#define OSL_BOOT_STAGE_KEY_FAIL 7U
#define OSL_BOOT_STAGE_AT_FAIL 8U
#define OSL_BOOT_STAGE_SHELL_FAIL 9U

extern volatile uint32_t g_boot_stage;
void osl_boot_stage_note(uint32_t stage);

/*
 * 由 HAL_InitTick() 调用：落盘 RCC->CSR 并清标志（RMVF）。
 * 函数内部保证每次启动只真正采一次 —— HAL_Init() 调一次 HAL_InitTick，
 * HAL_RCC_ClockConfig() 每次改时钟还会再调一次，而第一次已经把 RMVF 置了，
 * 第二次读到的 RCC->CSR 是全零。没有这个守卫的话，g_reset_cause 会被覆写成
 * OSL_RESET_UNKNOWN、g_reset_csr 变成 0。
 * 必须早于任何可能再次复位的操作，否则“上一次为什么重启”就丢了。
 * 注意它只清标志，不影响 g_reset_cause / g_reset_csr。
 */
void osl_reset_cause_capture(void);

/* 打开 MemManage/BusFault/UsageFault 独立入口；定义在 osl/src/osl_panic.c */
void osl_fault_monitor_init(void);

/*
 * 独立看门狗（IWDG，LSI 驱动）。
 *
 * 一旦 0xCCCC 写下去就无法关闭，只能复位或改超时，所以启动时机必须谨慎：
 *   - 正常运行期**不启动默认 1 s 档**：启动点 = vApplicationTickHook 第一次被调用
 *     （调度器真的跑起来、tick 中断正常），而不是 main 里无条件启动。理由是
 *     「调度器起不来」那类故障要先把三灯播报完，1 s 档会在播报中途复位。
 *   - **panic 时才以 32.7 s 档启动**：osl_watchdog_relax() 配好 PR/RLR 之后自己写
 *     0xCCCC。启动期 panic（码 1 调度器起不来 / 码 2 启动期建任务失败 / 码 4
 *     时钟失败）从不经过 tick hook，若 relax 不写启动键，计数器根本不跑，
 *     播报完的关中断自旋会一直转下去 —— 板上表现就是永久停机、只能断电。
 *     0xCCCC 幂等：运行期重复写不重启计数器、也不改超时。
 *   - 喂狗也在 tick hook（1 kHz）。tick 停了就没人喂，1 s 后复位——
 *     这比“任务里喂狗”严格：任务停摆但 tick 正常时，任务喂狗方案会掩盖问题。
 *   - 超时按 LSI 典型 32 kHz 算：PR=/16（2 kHz）+ RLR=2000 → 1.0 s。
 *     LSI 实测范围较宽（17~47 kHz），最坏情况下窗口约 0.68 s ~ 1.88 s。
 */
void osl_watchdog_feed(void);

/*
 * 把毫秒累加器对齐到"启动以来已经走过的毫秒数"，必须在 vTaskStartScheduler()
 * **之前**调一次（osl_scheduler_start() 里）。
 *
 * 2026-11-22 上板现场：banner 首段 18 字节只有 11 字节到主机，HAL_UART_Transmit
 * 返回 HAL_TIMEOUT（板上发送失败计数=1、剩余=7）。原因是 HAL_GetTick() 的分支
 * 判据是"调度器是否 RUNNING"，而对齐动作在**首拍**才发生：调度器一起来、首拍还没
 * 来，HAL_GetTick() 返回累加器 0；这一拍之后累加器被抬到"启动以来的毫秒数"
 * （实测 10686），任何跨过该点的超时起点都变成 0，差值瞬间远超超时值。
 * 提前对齐后，两个分支在交接处给出同一个值，跳变消失。
 */
void osl_tick_ms_align(void);

/*
 * panic 前调用：配到最长超时（PR=/256 + RLR=4095，约 32.7 s）并**启动计数器**，
 * 让三灯播报（168 MHz 下约 1.2–1.5 s）能完整播完。此后没人喂狗，32.7 s 时 IWDG
 * 复位 —— 它争取的是「播完并留下可跨复位对比的第二代现场」，不是「永久停住」；
 * 真正跨复位留下来的是 .noinit 里的 g_panic_record（见 osl/src/osl_boot.c
 * 与链接脚本 .noinit 段）。
 *
 * 启动期 panic 也安全，且正是靠最后那句 0xCCCC 才生效：只预置 PR/RLR 不启动的话，
 * 调度器起不来时计数器从未跑过，播报结束就是永久自旋。
 *
 * g_reset_cause 的消费方在 osl_panic_report()：每次 panic 都把当前复位原因写进
 * g_panic_record.reset_cause，调试器读 record 即可知道“这次 panic 之前是怎么重启的”。
 *
 * 注意本函数不保证成功：PR / RLR 写下去后要等 SR 的 PVU / RVU 清零才算进 LSI 域，
 * 等不到时只累加 g_iwdg_sync_fail（不 panic，否则 panic→relax→再等失败会递归）。
 * 所以“现场活了 32.7 s”这件事要读 g_panic_record.wd_sync_fail 才能确认：0 才是真的拉起来了。
 */
void osl_watchdog_relax(void);

/* 调度器已启动时 HAL_GetTick 的运行期毫秒累加器；定义在 osl/src/osl_boot.c */
extern volatile uint32_t g_tick_ms;

/*
 * libc / newlib 钩子（实现全部在 osl/src/osl_boot.c）。
 *
 * 为什么必须在这里声明：这些是 libc 在链接期取用的符号，没有它们自己的公共头
 * （_sbrk / __malloc_lock / _write 在 newlib 里是弱桩或内部分号），于是"定义有、
 * 声明无"成了常态 —— 签名漂移（例如 _sbrk 的入参从 ptrdiff_t 改成 int）编译期
 * 一声不响，只有链接期/运行期才可能出问题。开启 -Wmissing-prototypes 后它们正是
 * 被报出来的那批；在这里声明既拿回类型检查，也让"谁实现了哪个钩子"一处可见。
 *
 * 约束：这些符号只允许 osl_boot.c 定义一次；上层不得重复定义或改签名。
 * `__malloc_lock` / `__malloc_unlock` 用 newlib 的 `struct _reent` 前向声明，
 * 避免为了两个指针类型把整份 newlib 头拉进来。
 */
struct _reent;

void *_sbrk(ptrdiff_t incr);
void __malloc_lock(struct _reent *ptr);
void __malloc_unlock(struct _reent *ptr);
int _write(int file, char *ptr, int len);

/*
 * 调试出口：weak 定义在 osl_boot.c（默认不写外设）。fml_log 在启动 banner 时
 * 通过 osl_debug_uart_set_writer() 注册 bsl_serial_write_bytes；注册方向是
 * fml → osl + fml → bsl，bsl 不实现 osl 符号，也不 include 本头。
 */
int osl_debug_uart_write(const char *buf, int len);
void osl_debug_uart_set_writer(int (*writer)(const char *buf, int len));

#endif
