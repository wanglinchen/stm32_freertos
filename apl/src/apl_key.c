/* 应用层全局按键：apl_key.c
 * 把 fml_key 的短按/长按/组合事件映射为系统动作。屏幕的确认/返回仍由
 * 屏幕触摸处理，本模块不产生“确认/返回”事件。
 */

#include "apl_key.h"

#include "apl_core.h"
#include "apl_log.h"
#include "fml_key.h"
#include "osl_boot.h"
#include "osl_health.h"
#include "osl_thread.h"

#define APL_KEY_TASK_NAME "key"
#define APL_KEY_TASK_PRIORITY 1U
#define APL_KEY_POLL_MS 20U

volatile apl_key_state_t g_apl_key_state;

static void apl_key_log(const char *msg)
{
    APL_LOG_INF("key", msg);
}

static void apl_key_dispatch(fml_key_event_t event)
{
    switch (event) {
    case FML_KEY_EVENT_KEY1_SHORT:
        g_apl_key_state.key1_short_count++;
        g_apl_key_state.screen_awake = 1U;
        apl_key_log("KEY1 short: wake + home\r\n");
        apl_key_screen_wake();
        apl_key_screen_home();
        break;
    case FML_KEY_EVENT_KEY1_LONG:
        g_apl_key_state.key1_long_count++;
        g_apl_key_state.screen_awake = 0U;
        apl_key_log("KEY1 long: screen sleep\r\n");
        apl_key_screen_sleep();
        break;
    case FML_KEY_EVENT_KEY2_SHORT:
        g_apl_key_state.key2_short_count++;
        g_apl_key_state.alarm_muted = 1U;
        apl_key_log("KEY2 short: alarm ack\r\n");
        apl_key_alarm_ack();
        break;
    case FML_KEY_EVENT_KEY2_LONG:
        g_apl_key_state.key2_long_count++;
        g_apl_key_state.screen_locked =
            (uint8_t)(g_apl_key_state.screen_locked == 0U ? 1U : 0U);
        apl_key_log("KEY2 long: screen lock toggle\r\n");
        apl_key_screen_lock((int)g_apl_key_state.screen_locked);
        break;
    case FML_KEY_EVENT_COMBO:
        g_apl_key_state.combo_count++;
        g_apl_key_state.maintenance_requested = 1U;
        apl_key_log("combo 5s: maintenance request\r\n");
        apl_key_maintenance_request();
        break;
    default:
        break;
    }
}

static void apl_key_task(void *arg)
{
    fml_key_handle_t key;
    int ok;
    osl_tick_t previous_wake;

    (void)arg;

    key = fml_key_open();
    ok = (fml_key_handle_init(key) == 0);
    osl_health_stack_mark(OSL_HEALTH_SLOT_KEY);
    if (!ok) {
        g_apl_key_state.ready = 0U;
        /* 不 panic（键坏了整机还能跑），但必须落一个阶段码：否则 g_boot_stage
         * 已经在 LED 任务里写成 0，调试器/脚本会把“按键全哑”读成“启动成功”。 */
        osl_boot_stage_note(OSL_BOOT_STAGE_KEY_FAIL);
        for (;;) {
            osl_thread_delay_ms(1000U);
        }
    }

    g_apl_key_state.screen_awake = 1U;
    g_apl_key_state.ready = 1U;
    previous_wake = osl_tick_now();
    for (;;) {
        fml_key_event_t events[FML_KEY_EVENT_MAX];
        int count;
        int i;

        count = fml_key_handle_poll(
            key,
            osl_tick_now(),
            events,
            FML_KEY_EVENT_MAX);
        for (i = 0; i < count; i++) {
            apl_key_dispatch(events[i]);
        }
        osl_thread_delay_until(&previous_wake, APL_KEY_POLL_MS);
    }
}

static apl_task_t s_apl_key_task = {
    APL_KEY_TASK_NAME,
    apl_key_task,
    OSL_THREAD_STACK_WORDS_DEFAULT,
    APL_KEY_TASK_PRIORITY,
    0,
};

int apl_key_register_task(void)
{
    return apl_core_register_task(&s_apl_key_task);
}

static void __attribute__((constructor)) apl_key_register_task_ctor(void)
{
    (void)apl_key_register_task();
}

/* 屏幕/报警层尚未恢复：默认空实现，显示层用强符号覆盖。 */
__attribute__((weak)) void apl_key_screen_wake(void)
{
}

__attribute__((weak)) void apl_key_screen_home(void)
{
}

__attribute__((weak)) void apl_key_screen_sleep(void)
{
}

__attribute__((weak)) void apl_key_screen_lock(int locked)
{
    (void)locked;
}

__attribute__((weak)) void apl_key_alarm_ack(void)
{
}

__attribute__((weak)) void apl_key_maintenance_request(void)
{
}
