/* 应用层 LED 组合入口：apl_led.c
 * 本层只负责把 LED 能力接进 app 任务：取 fml 句柄、初始化、清空三通道，
 * 再把 osl 的延时实现作为效果节拍交给 fml。颜色、亮度、呼吸、渐变都在 fml_led。
 *
 * 句柄链：apl 任务 -> fml_led_handle -> bsl_led_handle。
 * LED app 任务在这里注册：构造函数把任务节点挂进 apl_core 链表，
 * main 的 apl_core_start_tasks() 再按链表创建。
 */

#include "apl_led.h"

#include "apl_core.h"
#include "fml_led.h"
#include "osl_boot.h"
#include "osl_health.h"
#include "osl_thread.h"

#define APL_LED_TASK_NAME "led"
#define APL_LED_TASK_PRIORITY 1U

/* 动画循环长驻在 fml 里（`fml_led_handle_play` 不返回），回不到 apl 的循环点；
 * 把采样挂在它每帧必调的延时钩子上，才能拿到动画期的真实最低水位。
 * `osl_health_stack_mark` 只保留更小的值，重复采样只会更准，不会把峰值盖掉。 */
static void apl_led_delay_ms(uint32_t ms)
{
    osl_health_stack_mark(OSL_HEALTH_SLOT_LED);
    osl_thread_delay_ms(ms);
}

static void apl_led_task(void *arg)
{
    fml_led_handle_t led;
    int ok;

    (void)arg;

    led = fml_led_open();
    ok = (led != 0)
            && (fml_led_handle_init(led) == 0)
            && (fml_led_handle_set_level(led, 0U, 0U, 0U) == 0);
    /* 初始化链已经走完，先采一次初始化峰值；动画期的更低水位由 apl_led_delay_ms 续采。
     * 失败路径也采，便于读故障现场。 */
    osl_health_stack_mark(OSL_HEALTH_SLOT_LED);
    if (!ok) {
        osl_boot_stage_note(OSL_BOOT_STAGE_LED_FAIL);
        for (;;) {
            osl_thread_delay_ms(1000U);
        }
    }

    osl_boot_stage_note(OSL_BOOT_STAGE_OK);
    fml_led_handle_play(led, apl_led_delay_ms);
}

static apl_task_t s_apl_led_task = {
    APL_LED_TASK_NAME,
    apl_led_task,
    OSL_THREAD_STACK_WORDS_DEFAULT,
    APL_LED_TASK_PRIORITY,
    0,
};

int apl_led_register_task(void)
{
    return apl_core_register_task(&s_apl_led_task);
}

static void __attribute__((constructor)) apl_led_register_task_ctor(void)
{
    (void)apl_led_register_task();
}
