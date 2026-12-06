#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "stm32f4xx.h"

extern uint32_t SystemCoreClock;

#define configCPU_CLOCK_HZ                    SystemCoreClock
#define configTICK_RATE_HZ                    1000
#define configUSE_PREEMPTION                  1
#define configUSE_TIME_SLICING                1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE               0
/* 当前 4 个 app 任务（LED/key/AT/shell，均优先级 1）+ idle（0），configMAX_PRIORITIES 收到 2
 * 正好够用。这个值直接决定 pxReadyTasksLists[] 的元素数（List_t 20 B/项）：7 项
 * 是 140 B，多出来的 5 项永远不会被任何任务挂上，属于看不出任何迹象的 RAM 白占。
 * 四个 app 槽已占满；第 5 个才需要放大这里和 osl_thread.h 的 OSL_THREAD_MAX。 */
#define configMAX_PRIORITIES                  2
#define configMINIMAL_STACK_SIZE              128
/* 固定 16：与 `g_panic_record.task_name[]`（PANIC_TASK_NAME_MAX）一致，panic 全名拷贝上限统一。
 * 当前任务名 `"led"` / `"key"` 都为 3 字符，16 的上限仍按最长 15 字符预算保留；多出的字节
 * 落在每个 TCB 的 pcTaskName[]。配小了会静默截断（`vTaskList` 路径当前未开），
 * g_panic_record.task_name 只剩前缀。 */
#define configMAX_TASK_NAME_LEN               16
#define configTICK_TYPE_WIDTH_IN_BITS         TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD               1
#define configQUEUE_REGISTRY_SIZE             0
#define configENABLE_BACKWARD_COMPATIBILITY   0

/*
 * 软件定时器不用：自研代码里一次 xTimer* 调用都没有，开着只会让 timers.c 整个编进来——
 * 一个 timer task（configMINIMAL_STACK_SIZE 词栈 + TCB）、一个 8 项定时器队列，
 * 外加整条过期链表的维护逻辑全部白占（实测约 510 B Flash + 约 0.8 KB RAM）。
 * 上面三个 configTIMER_* 一并删掉：留着只会在关掉之后仍让人以为“有定时器在用”。
 * 哪天真需要软件定时器，改回 1 并把这三项加回来，然后用 `arm-none-eabi-nm` 确认
 * timers.c 的符号（`xTimerCreate` 一类）确实没进镜像 —— 原"软件定时器不得进镜像"
 * 的产物判据已随 2026-11-22 门禁删除，现在只有人工核对。
 */
#define configUSE_TIMERS                      0

#define configUSE_EVENT_GROUPS                1
#define configUSE_STREAM_BUFFERS              1

/*
 * 任务栈改为静态池（`osl/src/osl_thread.c` 的 `s_task_stack` / `s_task_tcb`）。
 * 动态分配时每个任务的栈都落在 `ucHeap` 里，"占多少"只能上板读
 * `uxTaskGetStackHighWaterMark` 才知道，编译期与 map 都算不出来 —— 而栈溢出
 * 恰好是这里最贵的一类问题。改成静态后总量进 `.bss`，可按符号尺寸核对。
 * idle 任务的内存由 `vApplicationGetIdleTaskMemory()` 提供；`configUSE_TIMERS=0`，
 * 所以不需要 `vApplicationGetTimerTaskMemory()`。
 */
#define configSUPPORT_STATIC_ALLOCATION       1
#define configSUPPORT_DYNAMIC_ALLOCATION      1
/*
 * 1 KB：当前 LED/mon 的栈和 TCB 全走静态池（`s_task_stack` / `s_task_tcb` /
 * `s_idle_stack` / `s_idle_tcb`，不占 `ucHeap`），自研代码里没有 `pvPortMalloc`；
 * 16 KB 整块空闲只会落在 `.bss` 里把 RAM 占用抬高。留下 1 KB 作为未来小额动态
 * 分配的余量：真调大了不会静默——`vApplicationMallocFailedHook` 走 code 2 并把
 * 现场写进 `.noinit`。如果确认永久不用动态分配，可改 `configSUPPORT_DYNAMIC_ALLOCATION`
 * 为 0，同时删掉 `osl_boot.c` / `osl_panic.c` 里的 `xPortGetMinimumEverFreeHeapSize`
 * 采样。改这个数字必须同步 `.skills/工程规格.md` 的「两套堆的边界」表。
 */
#define configTOTAL_HEAP_SIZE                 (1 * 1024)
#define configAPPLICATION_ALLOCATED_HEAP      0

#ifdef __NVIC_PRIO_BITS
#define configPRIO_BITS                       __NVIC_PRIO_BITS
#else
#define configPRIO_BITS                       4
#endif

#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5
#define configKERNEL_INTERRUPT_PRIORITY \
    (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

#define configUSE_IDLE_HOOK                   0
/* tick hook 承载看门狗喂狗：tick 停了就没人喂，1 s 后复位（见 osl/inc/osl_boot.h）。 */
#define configUSE_TICK_HOOK                   1
#define configUSE_MALLOC_FAILED_HOOK          1
#define configCHECK_FOR_STACK_OVERFLOW        2

#define configUSE_TASK_NOTIFICATIONS          1
#define configUSE_MUTEXES                     1
#define configUSE_RECURSIVE_MUTEXES           1
#define configUSE_COUNTING_SEMAPHORES         1

#define INCLUDE_vTaskPrioritySet              1
#define INCLUDE_uxTaskPriorityGet             1
/*
 * 栈水位：`uxTaskGetStackHighWaterMark` 只在配置为 1 时才编进内核。
 * 当前 LED app 任务在初始化完成后、mon app 任务在入口各调用一次
 * `osl_health_stack_mark()`，槽 0/1 分别记录两个任务的峰值。
 * 兜底仍是 `configCHECK_FOR_STACK_OVERFLOW = 2` 的事后检测。
 */
#define INCLUDE_uxTaskGetStackHighWaterMark   1
#define INCLUDE_vTaskDelete                   1
#define INCLUDE_vTaskSuspend                  1
#define INCLUDE_vTaskDelayUntil               1
#define INCLUDE_vTaskDelay                    1
#define INCLUDE_xTaskGetSchedulerState        1
#define INCLUDE_xTaskGetCurrentTaskHandle     1

/*
 * 断言失败必须留下证据：调用 osl 里的 vAssertFailed 记录文件名/行号并用 LED 播报，
 * 而不是原地死循环（原地死循环在板子上只能看到“不动”）。
 */
void vAssertFailed(const char *file, uint32_t line) __attribute__((noreturn));

#define configASSERT(x)                       \
    do {                                      \
        if ((x) == 0) {                       \
            vAssertFailed(__FILE__, __LINE__); \
        }                                     \
    } while (0)

#define configCHECK_HANDLER_INSTALLATION      1

#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
