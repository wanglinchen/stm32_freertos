#ifndef APL_KEY_H
#define APL_KEY_H

#include <stdint.h>

/*
 * 三个按键的全局功能：
 *   KEY1 短按：唤醒屏幕并回主页；长按：息屏/待机。
 *   KEY2 短按：报警消音/确认；长按：锁屏/解锁。
 *   双键 5 秒：维护模式请求（恢复出厂等动作由后续维护流程消费）。
 *   PA5 电容触摸键（第三颗键）短按：唤醒屏幕并回主页，采样由 apl_tpad 挂在
 *   本任务节拍上，动作走 apl_key_notify_wake()，与 KEY1 短按同一条路径。
 *
 * 屏幕的确认/返回仍由屏幕自身处理，不从这里发“确认/返回”事件。
 * 屏幕/报警实现尚未恢复时，本模块只维护系统状态并通过 weak 钩子留接口；
 * 后续显示层用强符号覆盖 apl_key_screen_* / apl_key_alarm_ack 即可。
 */

typedef struct {
    volatile uint32_t key1_short_count;
    volatile uint32_t key1_long_count;
    volatile uint32_t key2_short_count;
    volatile uint32_t key2_long_count;
    volatile uint32_t combo_count;
    volatile uint8_t screen_awake;
    volatile uint8_t screen_locked;
    volatile uint8_t alarm_muted;
    volatile uint8_t maintenance_requested;
    volatile uint8_t ready;
} apl_key_state_t;

extern volatile apl_key_state_t g_apl_key_state;

/* 唯一的“唤醒并回主页”入口：KEY1 短按与触摸键短按都走这里，屏幕状态只有一处写。 */
void apl_key_notify_wake(void);

/* 一次“嘀”（60 ms，阻塞延时）。按键事件派发后自动调用；触摸键等其它 HMI 输入
 * （apl_tpad 的按下沿）也直接调这里，全板只保留一个蜂鸣时长口径。 */
void apl_key_beep(void);

/* 屏幕/报警平台的扩展点；当前为 weak 空实现。 */
void apl_key_screen_wake(void);
void apl_key_screen_home(void);
void apl_key_screen_sleep(void);
void apl_key_screen_lock(int locked);
void apl_key_alarm_ack(void);
void apl_key_maintenance_request(void);

int apl_key_register_task(void);

#endif /* APL_KEY_H */
