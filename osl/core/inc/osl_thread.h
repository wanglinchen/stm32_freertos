#ifndef OSL_THREAD_H
#define OSL_THREAD_H

#include <stdint.h>

typedef void (*osl_thread_fn_t)(void *argument);
typedef uint32_t osl_tick_t;

/* = configMINIMAL_STACK_SIZE(128) × 3。
 *
 * 256 是 2026-12-06 之前的值（128 × 2）。上板水位显示 AT 任务只剩 11 word（44 B），
 * 而一次 `*_log_mod_puts` 就要 184 B（46 word）栈帧——再多一层调用就是溢出，
 * 只是 `configCHECK_FOR_STACK_OVERFLOW = 2` 会等它压穿之后才报警。加宽到 384 的
 * 代价是 4 个 app 任务共 +2 KB `.bss`（bss 12 KB / RAM 192 KB），换的是 46 word
 * 的余量；别为省这 2 KB 再压回去。 */
#define OSL_THREAD_STACK_WORDS_DEFAULT 384U

/* app 任务静态槽位数；idle 的栈/TCB 单独静态分配，不占这 4 槽。
 * 当前被 LED + key + AT + shell 四个 app 任务占满。 */
#define OSL_THREAD_MAX 4U

/* 创建静态 app 任务；当前调用契约是**调度器启动前、单线程**调用。
 * 运行期多任务并发调用会竞争 s_task_used，需先加临界区或改成启动期专用接口。 */
int osl_thread_create(
    osl_thread_fn_t fn,
    const char *name,
    uint32_t stack_words,
    void *arg,
    unsigned priority);
void osl_thread_delay_until(osl_tick_t *previous_wake, uint32_t period_ms);
void osl_thread_delay_ms(uint32_t ms);
osl_tick_t osl_tick_now(void);
void osl_scheduler_start(void);

/* 当前任务栈剩余高水位（word），须在任务上下文调用。
 * 调度器未启动时返回 0xFFFFFFFF（未采样），不会解引用空 pxCurrentTCB。 */
uint32_t osl_thread_stack_high_watermark(void);

/* 关中断临界区：返回进入前的 PRIMASK，退出时原样写回，因此可嵌套，也可在
 * panic（已关中断）里用而不把外层的关中断打开。任务与 ISR 都能调。
 * 只包住"改共享计数/环形缓冲头尾"这类几行代码，**不要**把 UART 发送包进来：
 * 关中断期间发一个字节就是几百微秒，串口还没就绪时更久。 */
uint32_t osl_critical_enter(void);
void osl_critical_exit(uint32_t key);

#endif