/* 应用层全局按键：apl_key.c
 * 把 fml_key 的短按/长按/组合事件映射为系统动作。屏幕的确认/返回仍由
 * 屏幕触摸处理，本模块不产生“确认/返回”事件。
 *
 * 事件到动作的映射写成一张表（APL_KEY_EVENT_TABLE），不再用 switch：
 * fml 新增一个事件、这里没补表项，_Static_assert 会在编译期报出来，
 * 而不是像 switch 的 default 那样把新事件静默吞掉。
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

/*
 * 事件 → 处理函数。X 宏是唯一清单：表本体与"共几项"都由它展开，
 * 两边不可能对不上；与 fml_key_event_t 的覆盖关系由下面的静态断言守。
 */
#define APL_KEY_EVENT_TABLE(X)                       \
    X(FML_KEY_EVENT_KEY1_SHORT, apl_key_on_key1_short) \
    X(FML_KEY_EVENT_KEY1_LONG, apl_key_on_key1_long)   \
    X(FML_KEY_EVENT_KEY2_SHORT, apl_key_on_key2_short) \
    X(FML_KEY_EVENT_KEY2_LONG, apl_key_on_key2_long)   \
    X(FML_KEY_EVENT_COMBO, apl_key_on_combo)

#define APL_KEY_COUNT_ONE(event, handler) +1
#define APL_KEY_EVENT_COUNT (0 APL_KEY_EVENT_TABLE(APL_KEY_COUNT_ONE))

typedef void (*apl_key_action_t)(void);

static void apl_key_log(const char *msg)
{
    APL_LOG_INF("key", msg);
}

static void apl_key_on_key1_short(void)
{
    g_apl_key_state.key1_short_count++;
    g_apl_key_state.screen_awake = 1U;
    apl_key_log("KEY1 short: wake + home\r\n");
    apl_key_screen_wake();
    apl_key_screen_home();
}

static void apl_key_on_key1_long(void)
{
    g_apl_key_state.key1_long_count++;
    g_apl_key_state.screen_awake = 0U;
    apl_key_log("KEY1 long: screen sleep\r\n");
    apl_key_screen_sleep();
}

static void apl_key_on_key2_short(void)
{
    g_apl_key_state.key2_short_count++;
    g_apl_key_state.alarm_muted = 1U;
    apl_key_log("KEY2 short: alarm ack\r\n");
    apl_key_alarm_ack();
}

static void apl_key_on_key2_long(void)
{
    g_apl_key_state.key2_long_count++;
    g_apl_key_state.screen_locked =
        (uint8_t)(g_apl_key_state.screen_locked == 0U ? 1U : 0U);
    apl_key_log("KEY2 long: screen lock toggle\r\n");
    apl_key_screen_lock((int)g_apl_key_state.screen_locked);
}

static void apl_key_on_combo(void)
{
    g_apl_key_state.combo_count++;
    g_apl_key_state.maintenance_requested = 1U;
    apl_key_log("combo 5s: maintenance request\r\n");
    apl_key_maintenance_request();
}

/* 下标就是事件码；[0] 是 FML_KEY_EVENT_NONE，留空（NULL 表示"不是事件"）。 */
static const apl_key_action_t s_apl_key_actions[FML_KEY_EVENT_COUNT] = {
#define APL_KEY_ENTRY(event, handler) [event] = handler,
    APL_KEY_EVENT_TABLE(APL_KEY_ENTRY)
#undef APL_KEY_ENTRY
};

/* fml 加了事件却没在这里补表项时，这条断言在编译期失败（不是等现场丢事件）。 */
_Static_assert(APL_KEY_EVENT_COUNT == (FML_KEY_EVENT_COUNT - 1),
               "fml_key 的事件集变了：apl_key 的分发表必须同步，否则新事件会被静默丢掉");

static void apl_key_dispatch(fml_key_event_t event)
{
    unsigned index = (unsigned)event;

    if (index == 0U || index >= (unsigned)FML_KEY_EVENT_COUNT) {
        return; /* NONE 与越界值都当"没有事件" */
    }
    if (s_apl_key_actions[index] != NULL) {
        s_apl_key_actions[index]();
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
        /* 每个循环都重采一次：入口那次只覆盖初始化峰值，`mark` 只保留更小的值，
         * 所以在这采到的是"运行至今的真实最低"，而不是"刚进任务的读数"。 */
        osl_health_stack_mark(OSL_HEALTH_SLOT_KEY);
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