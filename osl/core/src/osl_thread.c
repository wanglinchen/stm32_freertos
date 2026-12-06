/* 任务与临界区门面：osl_thread.c
 * 创建/延时/水位查询与 critical_enter/exit，FreeRTOS 类型不外泄到上层。
 */
#include "osl_thread.h"

#include "osl_boot.h"

#include "FreeRTOS.h"
#include "task.h"

/*
 * 任务栈静态化：栈与 TCB 从 `ucHeap` 挪到 `.bss`。
 *
 * 动机：动态分配时"每个任务占多少栈"只能上板读 `uxTaskGetStackHighWaterMark`
 * 才知道，编译期和 map 都算不出来，而栈溢出恰好是这里最贵的一类问题。改成静态
 * 后 `s_task_stack` 的尺寸直接进 map，产物判据可按符号尺寸核对总量。
 *
 * 池宽固定为 `OSL_THREAD_STACK_WORDS_DEFAULT`：调用方传更大的值直接拒绝，不再
 * "按请求分配" —— 静态分配的前提就是总量在编译期定死，否则只是把
 * "运行期可能失败"藏进一个更晚的失败点。
 */
/* OSL_THREAD_MAX 已移到 osl_thread.h，APL 任务槽位和静态任务池共用同一个数，
 * 避免两处各写 2 后漂移。 */

/*
 * 静态栈必须显式按 portBYTE_ALIGNMENT 对齐。FreeRTOS 在
 * `prvInitialiseNewTask` 里会把栈顶向下取整到 8 字节（ARM_CM4F），如果数组
 * 只按 4 字节对齐，栈顶会比数组末尾低 4 字节，128 字任务实际只剩 127 字；
 * 最深一次压栈会写到数组前 4 字节，越界不报却已经踩坏相邻对象。
 */
#define OSL_THREAD_STACK_ATTR __attribute__((aligned(portBYTE_ALIGNMENT)))

static StaticTask_t s_task_tcb[OSL_THREAD_MAX];
static StackType_t s_task_stack[OSL_THREAD_MAX][OSL_THREAD_STACK_WORDS_DEFAULT]
    OSL_THREAD_STACK_ATTR;
static unsigned s_task_used;

_Static_assert(
    (OSL_THREAD_STACK_WORDS_DEFAULT * sizeof(StackType_t)) % portBYTE_ALIGNMENT == 0U,
    "task stack size must be a multiple of portBYTE_ALIGNMENT");

/*
 * idle 任务的静态内存：`configSUPPORT_STATIC_ALLOCATION=1` 时由内核回调索取。
 * 不给这个实现就是链接期缺符号（`xTaskCreateIdleTasks` 直接引用它）。
 * `configUSE_TIMERS=0`，所以不需要 `vApplicationGetTimerTaskMemory`。
 * 原型写在定义之前，满足 `-Wmissing-prototypes`（`osl_thread.h` 不引入
 * FreeRTOS 类型，`StaticTask_t` 在那里不可见）。
 */
static StaticTask_t s_idle_tcb;
static StackType_t s_idle_stack[configMINIMAL_STACK_SIZE] OSL_THREAD_STACK_ATTR;

void vApplicationGetIdleTaskMemory(
    StaticTask_t **ppxIdleTaskTCBBuffer,
    StackType_t **ppxIdleTaskStackBuffer,
    uint32_t *pulIdleTaskStackSize);

void vApplicationGetIdleTaskMemory(
    StaticTask_t **ppxIdleTaskTCBBuffer,
    StackType_t **ppxIdleTaskStackBuffer,
    uint32_t *pulIdleTaskStackSize)
{
    *ppxIdleTaskTCBBuffer = &s_idle_tcb;
    *ppxIdleTaskStackBuffer = s_idle_stack;
    *pulIdleTaskStackSize = (uint32_t)configMINIMAL_STACK_SIZE;
}

int osl_thread_create(
    osl_thread_fn_t fn,
    const char *name,
    uint32_t stack_words,
    void *arg,
    unsigned priority)
{
    if (fn == NULL || name == NULL) {
        return -1;
    }
    /* 优先级在 API 边界校验：传 >= configMAX_PRIORITIES 会落到 FreeRTOS 的
     * configASSERT（user 档没有断言，可能直接写坏就绪表），而不是这里返回错误。 */
    if (priority >= (unsigned)configMAX_PRIORITIES) {
        return -1;
    }
    if (s_task_used >= OSL_THREAD_MAX) {
        return -1;
    }
    if (stack_words > (uint32_t)OSL_THREAD_STACK_WORDS_DEFAULT) {
        return -1;
    }
    /* 下界也要判：xTaskCreateStatic 不做栈尺寸校验，传 0 或极小值会拿到一个
     * 合法 TCB + 栈指针，然后第一次压栈就越界 —— configCHECK_FOR_STACK_OVERFLOW
     * 只在切换时检查，首拍之前就已经踩坏了。idle 任务的下限就是当前的最小可信值。 */
    if (stack_words < (uint32_t)configMINIMAL_STACK_SIZE) {
        return -1;
    }
    if (xTaskCreateStatic(
            fn,
            name,
            stack_words,
            arg,
            priority,
            s_task_stack[s_task_used],
            &s_task_tcb[s_task_used]) == NULL) {
        return -1;
    }
    s_task_used++;
    return 0;
}

void osl_thread_delay_until(osl_tick_t *previous_wake, uint32_t period_ms)
{
    TickType_t tick;

    if (previous_wake == NULL) {
        return;
    }
    /* 不把 osl_tick_t* 直接强转成 TickType_t*：两者当前都是 32 位，但一旦
     * port 层把 TickType_t 改成 16/64 位，强转就会写坏调用方的变量。 */
    tick = (TickType_t)(*previous_wake);
    vTaskDelayUntil(&tick, pdMS_TO_TICKS(period_ms));
    *previous_wake = (osl_tick_t)tick;
}

void osl_thread_delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

osl_tick_t osl_tick_now(void)
{
    return (osl_tick_t)xTaskGetTickCount();
}

void osl_scheduler_start(void)
{
    /* 必须先对齐毫秒累加器再启动调度器：调度器一 RUNNING，HAL_GetTick() 就改走
     * g_tick_ms，而首拍对齐在那一刻还没到 —— 中间这段窗口里 HAL_GetTick() 返回
     * 0，之后的跳变会让所有跨窗口的 HAL 超时立刻成立（banner 少发 7 字节
     * 就是这么丢的，见 osl_boot.h）。 */
    osl_tick_ms_align();
    vTaskStartScheduler();
}

uint32_t osl_thread_stack_high_watermark(void)
{
    /* 调度器启动前 pxCurrentTCB 为空，直接调 uxTaskGetStackHighWaterMark(NULL)
     * 会解引用空 TCB。返回 UNSET 让健康统计保持“未采样”，而不是把 0 当成
     * “栈已经用尽”。 */
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) {
        return 0xFFFFFFFFUL;
    }
    return (uint32_t)uxTaskGetStackHighWaterMark(NULL);
}

uint32_t osl_critical_enter(void)
{
    uint32_t primask;

    /* 存 PRIMASK 而不是单纯 cpsid i：调用方可能本身就在关中断上下文（panic，
     * 或另一个临界区里），无脑 cpsie i 会把外层刚关掉的中断重新打开。 */
    __asm volatile("mrs %0, primask" : "=r"(primask)::"memory");
    __asm volatile("cpsid i" ::: "memory");
    return primask;
}

void osl_critical_exit(uint32_t key)
{
    __asm volatile("msr primask, %0" ::"r"(key) : "memory");
}
