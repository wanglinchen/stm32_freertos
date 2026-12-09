/* 应用层电容触摸键：apl_tpad.c
 * fml_tpad 只给出"当前是否按下"（pressed），本模块把它变成一次短按事件：
 * 上升沿 → 唤醒。动作与 KEY1 短按共用 apl_key_notify_wake()，所以屏幕状态
 * 只有一条写入口，不会出现"按键唤醒亮屏、触摸唤醒只亮钩子"的两套语义。
 *
 * 首拍懒初始化：key 任务已经在跑，此时做 5 次基线采样的 ~30 ms 忙等只压住
 * 一次按键轮询，不会拖慢启动。初始化失败只打日志、ready 置 0、不改
 * g_boot_stage（触摸键是可裁剪的辅助输入，坏了不该把整机标成启动失败）。
 */

#include "apl_tpad.h"

#include "apl_key.h"
#include "apl_log.h"
#include "fml_tpad.h"
#include "osl_thread.h"

/* 一次触摸事件后的静默窗：手指按下/抬起时接触面在收缩，60 ms 采样会把一次
 * "按一下"拆成好几组 按/松 边沿（实测一颗手指点一下能记出十几条事件、
 * 连响十几声）。事件动作是幂等的（唤醒+回主页），所以 250 ms 内的第二个
 * 上升沿直接丢掉，不算事件、不响。 */
#define APL_TPAD_EVENT_GAP_MS 250U

volatile apl_tpad_state_t g_apl_tpad_state;

static fml_tpad_handle_t s_tpad;
static uint8_t s_opened;
static uint8_t s_div;
static uint8_t s_prev_pressed;
static uint8_t s_last_event_valid;
static osl_tick_t s_last_event;

static void apl_tpad_open(void)
{
    s_opened = 1U;
    s_tpad = fml_tpad_open();
    if (s_tpad == NULL || fml_tpad_handle_init(s_tpad) != 0) {
        g_apl_tpad_state.ready = 0U;
        APL_LOG_ERROR(APL_LOG_SUB_HMI, "probe failed: touch key disabled\r\n");
        return;
    }
    g_apl_tpad_state.ready = 1U;
    APL_LOG_INFO(APL_LOG_SUB_HMI, "third key ready: tap to wake + beep\r\n");
}

void apl_tpad_poll(void)
{
    uint32_t raw = 0U;
    int pressed = 0;

    if (s_opened == 0U) {
        apl_tpad_open();
    }
    if (g_apl_tpad_state.ready == 0U) {
        return;
    }

    if (++s_div < APL_TPAD_SAMPLE_DIV) {
        return;
    }
    s_div = 0U;

    if (fml_tpad_handle_read(s_tpad, &raw, &pressed) != 0) {
        return;
    }
    g_apl_tpad_state.pressed = (uint8_t)(pressed != 0 ? 1U : 0U);

    /* 只认上升沿：按着实测余量（静止 +6、贴近 +29、触摸 +693，按下门限 65），
     * 单次采样就够判定，不需要多拍确认；手一直搭在焊盘上不会连发。
     * 抬起时接触面收缩会让 60 ms 采样反复穿过滞回，一次点按能拆出多个边沿，
     * 由 APL_TPAD_EVENT_GAP_MS 把 250 ms 内的后续边沿压掉。 */
    if (g_apl_tpad_state.pressed != 0U && s_prev_pressed == 0U) {
        osl_tick_t now = osl_tick_now();

        if (s_last_event_valid == 0U ||
            (uint32_t)(now - s_last_event) >= APL_TPAD_EVENT_GAP_MS) {
            s_last_event = now;
            s_last_event_valid = 1U;
            g_apl_tpad_state.touch_short_count++;
            APL_LOG_INFO(APL_LOG_SUB_HMI, "touch short: wake + home + beep\r\n");
            apl_key_notify_wake();
            /* 与 KEY1/KEY2 一声 60 ms 同口径：三颗键"按一下响一下"必须一致，
             * 否则触摸键按下去没反馈，现场会以为这颗键是坏的。 */
            apl_key_beep();
        }
    }
    s_prev_pressed = g_apl_tpad_state.pressed;
}
