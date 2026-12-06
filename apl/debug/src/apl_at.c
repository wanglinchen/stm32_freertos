/* 应用层 AT 控制任务：apl_at.c
 * USART1 的 RX 中断和行缓冲在 bsl/fml；本任务只负责按周期抽取命令并让
 * fml_at 解释，避免把串口解析放进中断或按键任务。
 */

#include "apl_at.h"

#include "apl_core.h"
#include "fml_at.h"
#include "osl_health.h"
#include "osl_thread.h"

#define APL_AT_TASK_NAME "at"
#define APL_AT_TASK_PRIORITY 1U
#define APL_AT_POLL_MS 10U

static void apl_at_task(void *arg)
{
    (void)arg;

    fml_at_init();
    osl_health_stack_mark(OSL_HEALTH_SLOT_AT);

    for (;;) {
        /* 入口那次只覆盖初始化峰值；每轮重采才能反映命令解析期的深度。 */
        osl_health_stack_mark(OSL_HEALTH_SLOT_AT);
        fml_at_poll();
        osl_thread_delay_ms(APL_AT_POLL_MS);
    }
}

static apl_task_t s_apl_at_task = {
    APL_AT_TASK_NAME,
    apl_at_task,
    OSL_THREAD_STACK_WORDS_DEFAULT,
    APL_AT_TASK_PRIORITY,
    0,
};

int apl_at_register_task(void)
{
    return apl_core_register_task(&s_apl_at_task);
}

static void __attribute__((constructor)) apl_at_register_task_ctor(void)
{
    (void)apl_at_register_task();
}
