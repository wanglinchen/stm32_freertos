/* libc / newlib 交界：osl_syscalls.c
 *
 * 这里只有四件事：newlib 的堆（_sbrk）、malloc 的可重入锁
 * （__malloc_lock / __malloc_unlock）、printf 的出口（_write）、以及给
 * fml_log 用的调试出口（osl_debug_uart_*）。启动状态机、复位原因、IWDG、
 * HAL 时基仍在 osl_boot.c —— 两块互不引用，各自能单独读。
 *
 * 拆开的理由：原来这些钩子和"启动期事实"挤在一个 730 行的文件里，改堆边界
 * 要滚过看门狗与时基的注释；而这里每个函数都带独立的历史包袱（堆对齐、
 * 临界区哨兵、g_last_write 的 64 B 边界），放一起反而更容易互相踩。
 */

#include "osl_syscalls.h"

#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "osl_panic.h"
#include "osl_panic_fault.h"
#include "osl_panic_record.h"

/*
 * newlib 的堆：只有 _Min_Heap_Size（512 字节），边界由链接脚本显式定义。
 *
 * 在此之前的两条失败路径都是"不响"的：`--specs=nosys.specs` 自带一个 `_sbrk` 桩，
 * 任何 malloc 都拿不到内存，调用方不检查返回值就会在别处零星崩；
 * 而 ._user_heap_stack 里预留的那 512 字节也永远没人用。
 *
 * 现在：__heap_start__ / __heap_end__ 由 stm32f429igx_flash.ld 在
 * ._user_heap_stack 段内输出（两者之差正好 _Min_Heap_Size），越界立刻
 * panic(5)（三灯按二进制播报 5），让"谁在大块 malloc"成为现场可见的事实。
 *
 * 规则：这个堆只配给 newlib 内部的临时对象（当前镜像里没有任何 printf 系列符号，
 * 实际使用者只有偶尔的 malloc）；任何跨函数、长期持有的分配一律走
 * FreeRTOS 的 pvPortMalloc。
 */

extern char __heap_start__[];
extern char __heap_end__[];

/*
 * malloc 交回给调用方的地址必须 8 字节对齐：Cortex-M4 的 LDRD / STRD 只保证
 * 4 字节对齐的多字访问安全，8 字节未对齐会走 Unaligned Fault（MemManage，码 6）。
 *
 * 链接脚本当前在 `__heap_start__` 前面有一条 `ALIGN(8)`，但那是相邻语句的副作用，
 * 不是 `__heap_start__` 自己的属性：在 `end` 与 `__heap_start__` 之间插一个 4 B
 * 变量，首块就会落在 4 字节边界上 —— 链接成功、体积不变、产物断言全绿，只有
 * 第一次 `malloc(sizeof(double))` 时在别处炸。所以这里自己再对齐一次。
 *
 * `start` 必须与它同源：回退（incr < 0）的边界用的是同一个原点，否则回退路径
 * 能落回对齐前的那几个字节。
 *
 * 为什么不在静态初始化器里直接对齐：`__heap_start__` 是 `extern char[]`，
 * 地址加掩码不是 C 的常量表达式，写 `(char *)NEWLIB_HEAP_ORIGIN` 会被
 * `-Werror` 判成 `initializer element is not constant`。改成"首次调用时对齐"：
 * 一次比较 + 一次赋值，之后走原来的分支。
 */
#define NEWLIB_HEAP_ORIGIN \
    ((uintptr_t)(((uintptr_t)__heap_start__ + 7U) & ~(uintptr_t)7U))

static char *g_newlib_brk = NULL;

void *_sbrk(ptrdiff_t incr)
{
    char *previous;
    uintptr_t start = NEWLIB_HEAP_ORIGIN;
    uintptr_t end = (uintptr_t)__heap_end__;
    uintptr_t cur;
    uintptr_t next;

    if (g_newlib_brk == NULL) {
        g_newlib_brk = (char *)NEWLIB_HEAP_ORIGIN;
    }
    previous = g_newlib_brk;
    cur = (uintptr_t)previous;

    /*
     * 全用无符号算：以前写的是 `(intptr_t)previous + (intptr_t)incr`，
     * 本机 intptr_t 是 32 位有符号（__PTRDIFF_MAX__ = 0x7fffffff，指针 4 B），
     * 一次超大 incr 就是有符号溢出（UB，编译器可以假设它不发生），溢出回绕后
     * 结果可能重新落回 [start, end]，越界检查就被绕过去了。
     * 这里先比较"要多少 / 剩多少"，再动指针，任何分支都不依赖回绕值。
     */
    if (incr >= 0) {
        if ((uintptr_t)incr > (end - cur)) {
            goto exhausted;
        }
        next = cur + (uintptr_t)incr;
    } else {
        /* 0 - (uintptr_t)incr 得到 |incr|，避免对 PTRDIFF_MIN 取负的溢出。 */
        uintptr_t back = (uintptr_t)0 - (uintptr_t)incr;
        if (back > (cur - start)) {
            goto exhausted;
        }
        next = cur - back;
    }

    /* malloc 返回的地址要按 8 字节对齐（Cortex-M4 上的 double / uint64_t）。 */
    next = (next + 7U) & ~(uintptr_t)7U;
    if (next > end) {
        goto exhausted;
    }

    g_newlib_brk = (char *)next;
    return (void *)previous;

exhausted:
    /* 只在越界出口关中断：放到函数开头会让每次 malloc 都屏蔽全部中断。 */
    osl_panic_mask_all_irqs();
    g_panic_record.code = (uint32_t)OSL_PANIC_HEAP_EXHAUSTED;
    osl_panic_report(OSL_PANIC_HEAP_EXHAUSTED);
}

/*
 * newlib 的 malloc 锁。
 *
 * libc_nano.a 的 mlock.o 把它实现成“空锁”：`__malloc_lock` 只是转调
 * `__retarget_lock_acquire_recursive`，反汇编里就是一条 b.w。调度器跑起来之后，
 * 两个任务同时 malloc 就会一起改 sbrk 链和空闲链表，导致堆被踩坏。
 *
 * 这里覆盖成 FreeRTOS 临界区：临界区天然可嵌套（uxCriticalNesting 计数），
 * 符合 newlib 要求“可递归”的语义。
 *
 * 但它**只有在调度器启动之后**才保证退出时不会把中断留在关闭状态。port_m4.c 里
 * `uxCriticalNesting` 的初值是 0xaaaaaaaa（port_m4.c:161 的哨兵），只在
 * `xPortStartScheduler()` 里被置 0（port_m4.c:443）。调度器启动前调进来：ENTER 把它
 * 变成 0xaaaaaaab，EXIT 退回 0xaaaaaaaa —— `if (uxCriticalNesting == 0)
 * portENABLE_INTERRUPTS()` 永不成立，中断被**静默**保持关闭，全程没有一个断言会响。
 * 所以 newlib 的分配/格式化调用必须等到 `vTaskStartScheduler()` 之后 —— 原来由
 * `newlib-preboot` 判据（扫描 main() 到调度器启动之间有没有 libc 分配调用）守着，
 * 该判据已随 2026-11-22 门禁删除；现在由下面 `__malloc_lock` 的运行期判断兜住
 * （非 RUNNING 不进临界区，代价是没有锁，不是死机）。
 * 代价是 malloc 期间会屏蔽 ≤ configMAX_SYSCALL_INTERRUPT_PRIORITY 的中断；
 * newlib 堆只是 ≤512 B 的首次适配，耗时在微秒级，可以接受。
 *
 * 注意：它不保护 ISR（更高优先级的中断仍然能进来）。ISR 里本来就不允许 malloc。
 */

/*
 * 锁的可重入深度。只在"调度器已经运行"时才有意义，见下面两个函数的说明。
 */
static uint32_t s_malloc_lock_depth;

void __malloc_lock(struct _reent *ptr)
{
    (void)ptr;
    /*
     * 调度器启动前不许进临界区。
     *
     * port_m4.c 把 uxCriticalNesting 的初值写成 0xaaaaaaaa（哨兵），只在
     * xPortStartScheduler() 里清 0。启动期调进来：ENTER 把它改成 0xaaaaaaab，
     * EXIT 退回 0xaaaaaaaa —— `if (uxCriticalNesting == 0) portENABLE_INTERRUPTS()`
     * 永不成立，中断被**静默**保持关闭，整机停在第一条 malloc 上，没有任何断言会响。
     *
     * 这个约束早前只由 `newlib-preboot` 判据守着（扫描 main() 到调度器启动之间
     * 有没有 libc 分配调用），而门禁已于 2026-11-22 删除，等于现在无人守。
     * 所以在这里补一道运行期防线：非 RUNNING 时直接跳过临界区 —— 启动期是单线程，
     * 本来也不需要互斥，代价是那一次分配没有锁（不会死机）。
     */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        taskENTER_CRITICAL();
        s_malloc_lock_depth++;
    }
}

void __malloc_unlock(struct _reent *ptr)
{
    (void)ptr;
    /* 与 lock 对称：只有真正进过临界区的那一次才退出。深度判据比再查一次
     * xTaskGetSchedulerState() 可靠 —— 状态在 lock 与 unlock 之间不会变（run→run），
     * 但用深度也让"启动期 lock / 运行期 unlock"这种错配不至于把中断开掉。 */
    if (s_malloc_lock_depth > 0U) {
        s_malloc_lock_depth--;
        taskEXIT_CRITICAL();
    }
}

/*
 * 调试出口：weak 默认不写外设；fml_log 启动时通过
 * osl_debug_uart_set_writer() 把 bsl_serial_write_bytes 注册进来。
 * osl 这里不 include bsl（osl 无层级，但"写口由谁提供"必须是单向注册，避免
 * osl 反向依赖板级实现）；注册方向由 fml 在启动时完成，bsl 也不再实现 osl 符号。
 */
static int (*s_debug_uart_writer)(const char *buf, int len);

void osl_debug_uart_set_writer(int (*writer)(const char *buf, int len))
{
    s_debug_uart_writer = writer;
}

__attribute__((weak)) int osl_debug_uart_write(const char *buf, int len)
{
    if (s_debug_uart_writer == 0) {
        return 0;
    }
    return s_debug_uart_writer(buf, len);
}

/*
 * newlib _write：优先走串口，同时把最近一段抄进 g_last_write 给调试器/panic 用。
 * 返回 len 让 printf 认为写成功。
 *
 * 注意：若全镜像没有任何 printf 调用方，--gc-sections 仍可能丢掉 _write；
 * toolchain.make 的 -Wl,-u,_write 强制保留它（原 verify 的镜像断言已随
 * 2026-11-22 门禁删除，现在用 `arm-none-eabi-nm` 人工确认符号在场）。
 */
int _write(int file, char *ptr, int len)
{
    /*
     * 容量是 64 B，但最后 1 B 要留给 '\0'，所以实际只留 63 字节。
     *
     * 旧实现的界判断放在赋值**之后**（`g_last_write[i] = ptr[i];` 然后
     * `if (i + 1 >= 64) break;`），看着等价，实际有两个后果：① 正好 64 字节
     * 时，末尾那次 `g_last_write[63] = '\0'` 把刚写进去的第 64 个字节抹掉，
     * 注释承诺的「最近 64 B」永远只能拿到 63；② 界条件散在两处，将来改容量
     * 只改一处就会越界写。现在先算容量、再单点判。
     */
    int i;
    int cap = (int)(sizeof(g_last_write) / sizeof(g_last_write[0])) - 1;

    (void)file;
    (void)osl_debug_uart_write(ptr, len);
    for (i = 0; i < len && i < cap; i++) {
        g_last_write[i] = ptr[i];
    }
    g_last_write[i] = '\0';
    return len;
}