/* 应用层 shell 任务：apl_shell.c
 * USART3 (PC10/PC11) 的中断接收、行缓冲和命令分发都在 bsl/fml；本任务只负责
 * 初始化 shell 并周期抽取 RX 字节。shell 口与 USART1 的 AT/日志口分离，互不
 * 影响日志等级和 AT 命令。
 */

#include "apl_shell.h"

#include "apl_core.h"
#include "apl_log.h"
#include "fml_shell.h"
#include "osl_boot.h"
#include "osl_health.h"
#include "osl_thread.h"

#define APL_SHELL_TASK_NAME "shell"
#define APL_SHELL_TASK_PRIORITY 1U
#define APL_SHELL_POLL_MS 10U

static void apl_shell_task(void *arg)
{
    (void)arg;

    osl_health_stack_mark(OSL_HEALTH_SLOT_SHELL);
    if (fml_shell_init() != 0) {
        APL_LOG_ERROR(APL_LOG_SUB_DEBUG, "USART3 shell init failed\r\n");
        /* 日志口也可能一起没起来，所以不能只靠这一行日志：落阶段码 9。 */
        osl_boot_stage_note(OSL_BOOT_STAGE_SHELL_FAIL);
        for (;;) {
            osl_thread_delay_ms(1000U);
        }
    }

    for (;;) {
        /* 入口那次只覆盖初始化峰值；shell 是调用链最深的一条（读节点 + logcat 抽取），
         * 必须每轮重采，否则回归脚本看到的是一个恒定的"刚进任务"读数。 */
        osl_health_stack_mark(OSL_HEALTH_SLOT_SHELL);
        fml_shell_poll();
        osl_thread_delay_ms(APL_SHELL_POLL_MS);
    }
}

static apl_task_t s_apl_shell_task = {
    APL_SHELL_TASK_NAME,
    apl_shell_task,
    OSL_THREAD_STACK_WORDS_DEFAULT,
    APL_SHELL_TASK_PRIORITY,
    0,
};

int apl_shell_register_task(void)
{
    return apl_core_register_task(&s_apl_shell_task);
}

static void __attribute__((constructor)) apl_shell_register_task_ctor(void)
{
    (void)apl_shell_register_task();
}

