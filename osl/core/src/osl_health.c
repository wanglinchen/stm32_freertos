/* 任务栈水位采样：osl_health.c
 * 按固定槽号记 high-watermark，槽号越界只计数不外扩，调试器读 g_panic_record 即可。
 */
#include "osl_health.h"

#include "osl_thread.h"

/* 每个 app 任务一个槽：槽数少于任务池会让新增任务无槽可写，多于任务池则会
 * 留下永远写不进值的槽。两处必须同改，编译期挡住漂移。 */
_Static_assert(OSL_HEALTH_STACK_SLOTS == OSL_THREAD_MAX,
               "health stack slots must match app task pool capacity");

volatile uint32_t g_heap_free_min;
volatile uint8_t g_heap_free_seen;
volatile uint32_t g_stack_free_min[OSL_HEALTH_STACK_SLOTS];
volatile uint32_t g_stack_slot_err;

void osl_health_init(void)
{
    uint32_t i;

    g_heap_free_min = OSL_HEALTH_UNSET;
    g_heap_free_seen = 0U;
    g_stack_slot_err = 0U;
    for (i = 0U; i < (uint32_t)OSL_HEALTH_STACK_SLOTS; i++) {
        g_stack_free_min[i] = OSL_HEALTH_UNSET;
    }
}

void osl_health_stack_mark(uint32_t slot)
{
    uint32_t watermark;

    if (slot >= (uint32_t)OSL_HEALTH_STACK_SLOTS) {
        g_stack_slot_err++;
        return;
    }
    watermark = osl_thread_stack_high_watermark();
    if (watermark < g_stack_free_min[slot]) {
        g_stack_free_min[slot] = watermark;
    }
}