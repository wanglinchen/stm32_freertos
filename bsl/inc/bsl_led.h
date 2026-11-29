#ifndef BSL_LED_H
#define BSL_LED_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板级 LED（RGB 三色）驱动：三路 TIM5 PWM（当前板为 PH10/PH11/PH12，TIM5_CH1/2/3，
 * AF2，20 kHz，共阳低电平点亮）。
 *
 * 引脚、定时器和极性全部来自 DTB 的 `leds` 节点：
 *   compatible = "brd,gpio-leds"; active-low;
 *   timer = <&tim5>; pwm-frequency = <20000>;
 *   led-r/led-g/led-b 的 gpios = <&gpioh 10 1> ... 且 pwm-channel = <1|2|3>;
 * 通道按子节点名 `led-r`/`led-g`/`led-b` 映射，不按子节点顺序；每个名字必须
 * 恰好出现一次。`led-names` 只是生成侧的辅助描述，当前不参与匹配。
 *
 * `bsl_led_set()` 仍按位掩码表达 8 种组合色（等价于对应通道 0/100%）；
 * 需要亮度/渐变时用 `bsl_led_set_level()`，三路各 0–100%。
 */

#define BSL_LED_RED   (1U << 0)
#define BSL_LED_GREEN (1U << 1)
#define BSL_LED_BLUE  (1U << 2)
#define BSL_LED_MASK_ALL (BSL_LED_RED | BSL_LED_GREEN | BSL_LED_BLUE)

typedef struct {
    bsl_err_t (*init)(void);
    bsl_err_t (*set)(unsigned mask);
    bsl_err_t (*set_level)(uint8_t red, uint8_t green, uint8_t blue);
} bsl_led_ops_t;

/* 板级 LED 句柄：指向 bsl_core 节点链表里的静态设备对象。
 * 句柄由 bsl_led_open() 从 bsl_core 的节点链表取出，上层只保存句柄，不直接碰 bsl_led.c 的
 * 私有状态。句柄生命周期与固件相同，不需要 close/free。
 * 当前 s_pins/s_tim/s_ready 仍是文件级单实例状态，因此本句柄只封装 ops；
 * 要做多路 LED/多板变体时，需把这些状态移进 struct bsl_led_dev。 */
struct bsl_led_dev;
typedef const struct bsl_led_dev *bsl_led_handle_t;

/* 从 bsl_core 节点链表取 LED 设备；未注册返回 NULL。 */
bsl_led_handle_t bsl_led_open(void);

/* 由 bsl_led.c 的构造函数调用，向 bsl_core 链表登记 "led" 节点。 */
void bsl_led_register_node(void);

/* 通过句柄初始化/设色；空句柄返回 BSL_ERR_INVAL。 */
bsl_err_t bsl_led_handle_init(bsl_led_handle_t self);
bsl_err_t bsl_led_handle_set(bsl_led_handle_t self, unsigned mask);
bsl_err_t bsl_led_handle_set_level(bsl_led_handle_t self,
                                   uint8_t red, uint8_t green, uint8_t blue);

/* 兼容旧调用点：等价于 bsl_led_handle_* (bsl_led_open())。 */
bsl_err_t bsl_led_init(void);
bsl_err_t bsl_led_set(unsigned mask);
bsl_err_t bsl_led_set_level(uint8_t red, uint8_t green, uint8_t blue);

#endif
