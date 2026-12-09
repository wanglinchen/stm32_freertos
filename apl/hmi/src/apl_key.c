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
#include "apl_tpad.h"
#include "fml_beep.h"
#include "fml_key.h"
#include "osl_boot.h"
#include "osl_health.h"
#include "osl_thread.h"

/* 第三颗键（PA5 电容触摸）的采样钩子属于 TPAD 模块，可能整体被裁掉：
 * 这里只保留一个 weak 未定义引用，调用前判空。
 * 不要图省事写成 weak 空实现——"已经有一个 weak 定义"会让链接器认定符号
 * 已解决，归档里 apl_tpad.o 的真实现永远不会被抽出来，镜像里留个空桩，
 * build 全绿、上板却是"触摸完全没反应"。现在由 makefile 的条件化链接根
 * （generate.py 的 _MODULE_EXTRA_LINK_ROOTS → -u apl_tpad_poll）强制拉入。 */
extern void apl_tpad_poll(void) __attribute__((weak));

#define APL_KEY_TASK_NAME "key"
#define APL_KEY_TASK_PRIORITY 1U
#define APL_KEY_POLL_MS 20U
/* 每次有效按压（短按/长按/组合）响一声，时长取 60 ms：
 * 短于 fml_key 的 20 ms 轮询粒度不会让人听漏，长于 200 ms 又会盖掉下一次按压。 */
#define APL_KEY_BEEP_MS 60U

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
    APL_LOG_INF(APL_LOG_SUB_HMI, msg);
}

/* 一次事件一声"嘀"。beep 模块被裁掉时 fml_beep_open() 返回 NULL，整段自然跳过。
 * 60 ms 用阻塞延时：调用方就是 20 ms 节拍的 key 任务，晚 60 ms 采下一拍
 * 对按键判定毫无影响（消抖窗 100 ms、长按门限 2 s），换来的是不必给蜂鸣器
 * 再开一个任务/定时器。对外公开：apl_tpad 在触摸按下沿也调这一个，保持同一口径。 */
void apl_key_beep(void)
{
    fml_beep_handle_t beep = fml_beep_open();

    if (beep == 0) {
        return;
    }
    (void)fml_beep_handle_set(beep, 1);
    osl_thread_delay_ms(APL_KEY_BEEP_MS);
    (void)fml_beep_handle_set(beep, 0);
}

static void apl_key_on_key1_short(void)
{
    g_apl_key_state.key1_short_count++;
    apl_key_log("KEY1 short: wake + home\r\n");
    apl_key_notify_wake();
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
        /* 只在按键事件上响：NONE/越界在上面已经返回，所以这里一次派发=一次"嘀"。
         * 放在动作之后——动作里可能 panic 或复位，那就不该再响一声"成功"。 */
        apl_key_beep();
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
        /* 第三颗键（PA5 电容触摸）搭同一节拍采样，自己再分频；TPAD 裁掉时钩子为空。 */
        if (apl_tpad_poll != NULL) {
            apl_tpad_poll();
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

void apl_key_notify_wake(void)
{
    g_apl_key_state.screen_awake = 1U;
    apl_key_screen_wake();
    apl_key_screen_home();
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
