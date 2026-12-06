/* 板级 GPIO 公共配置：bsl_gpio.h
 * 目标板：野火 F429 挑战者 V2。
 * 只提供"给端口开时钟 + 按模式填 GPIO_InitTypeDef"两件事；
 * 不解析 DTB、不决定极性/初值 —— 那是设备语义（共阳低亮、按下为高）。
 * 本层不 include fml / osl。
 */

#ifndef BSL_GPIO_H
#define BSL_GPIO_H

#include <stdint.h>

#include "stm32f4xx_hal.h"

/* 使能 port 所属组的 GPIO 时钟；NULL 或 A–K 之外什么也不做。
 * led/key/beep 原先各抄一份 A–K 的 if-else 链，本函数是唯一一份：
 * 换板增删端口时漏改一处，就是"别的口都通、就这个口没反应"。 */
void bsl_gpio_clock_enable(GPIO_TypeDef *port);

/* DTB 的 gpios 引用给的是端口基址（&gpiob），设备文件要的是 GPIO_TypeDef*。
 * beep/key/led/tpad 原先各有一份完全相同的 20 行 switch，本函数是唯一一份：
 * 新增一个 A–K 之外的端口时漏改其中一份，症状是该设备单独失效。 */
GPIO_TypeDef *bsl_gpio_port_from_base(uint32_t base);

/* 数字输出，推挽/开漏由 mode 给。不在这里写初值：蜂鸣器高有效、
 * LED 共阳低亮，统一按 0 写会把蜂鸣器拉响。 */
void bsl_gpio_output(GPIO_TypeDef *port, uint16_t pin, uint32_t mode,
                     uint32_t pull);

/* 数字输入。pull 由调用方按 DTB 算好（按下为高→下拉，反之→上拉），
 * 本函数不替设备猜极性。 */
void bsl_gpio_input(GPIO_TypeDef *port, uint16_t pin, uint32_t pull);

/* 复用推挽（PWM / USART）。speed 由调用方给：PWM 低频够用，
 * 串口在 115200 下仍需更高翻转率；pull 也是调用方的：串口 RX 要上拉，
 * PWM 则不能带上下拉。 */
void bsl_gpio_alternate(GPIO_TypeDef *port, uint16_t pin, uint32_t alternate,
                        uint32_t pull, uint32_t speed);

#endif /* BSL_GPIO_H */
