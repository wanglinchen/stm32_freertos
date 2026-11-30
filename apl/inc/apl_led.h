#ifndef APL_LED_H
#define APL_LED_H

/*
 * 应用层 LED 组合入口：
 *   - 只注册 LED app 任务，不再提供句柄或颜色包装；颜色/亮度/呼吸/渐变都在 fml_led。
 *   - 任务入口用 fml_led_handle_t 直接初始化，并把 osl_thread_delay_ms 作为效果节拍。
 */

int apl_led_register_task(void);

#endif
