/* 应用层电容触摸键（PA5）：apl_tpad.h
 * 定位是"第三颗按键"——只做一件事：按下 → 短按唤醒。不做悬停/接近档位，
 * fml 侧只回一个"按下"布尔量。
 *
 * 为什么不给它开任务：触摸只有一个动作、一次采样要在 bsl 里忙等放电
 * （DTB discharge-ms = 5），为它单开一个默认栈（1.5 KB）的任务不划算。
 * 采样节拍直接搭在 key 任务的 20 ms 循环上，再 3:1 分频成 60 ms 一次，
 * 放电开销约占 8%，唤醒延迟 60~120 ms。
 *
 * 关掉 TPAD 模块时 apl_tpad.c 不参与编译，此时 apl_tpad_poll 由 apl_key.c
 * 里的 weak 空实现兜底（与 apl_key_screen_* 同一手法），key 任务照常跑。
 */

#ifndef APL_TPAD_H
#define APL_TPAD_H

#include <stdint.h>

/* key 任务 20 ms 一拍，3 拍采一次样（每拍放电 5 ms，采太密只是在烧 CPU）。 */
#define APL_TPAD_SAMPLE_DIV 3U

typedef struct {
    volatile uint32_t touch_short_count;
    volatile uint8_t ready;
    volatile uint8_t pressed;
} apl_tpad_state_t;

extern volatile apl_tpad_state_t g_apl_tpad_state;

/* 由 key 任务每拍调用；自己分频、自己做沿检测。
 * 关掉 TPAD 模块时本函数没有定义（整个 apl_tpad.c 不进编译），调用方按
 * weak 未定义引用处理——先判空再调，见 apl_key.c。这里不加 weak 属性：
 * 属性会传染给 apl_tpad.c 里的定义，把真实现也变成弱符号。 */
void apl_tpad_poll(void);

#endif /* APL_TPAD_H */