/* 手写常量头（不再是构建期生成物）。
 *
 * panic 播报时栈可能已经崩了，不能再跑 FDT 遍历，也不该依赖 bsl；
 * 这里只能放编译期常量，直接写 GPIOH 的寄存器。
 *
 * 与 DTS 的一致性靠人工维护：本板为野火 F429 挑战者 V2，LED-R/G/B =
 * PH10/PH11/PH12（共阳、低电平点亮），蜂鸣器 = PI11（高电平响）。
 * 改 DTS 的 leds/beep 引脚后必须同步本文件的 PANIC_LED_MASK /
 * panic_led_pin / PANIC_BEEP_PIN，并在板上验证播报顺序。
 * 其余设备事实一律走 DTB（`bsl_fdt` 运行期解析）；设备运行时访问器已删除。 */
#ifndef OSL_PANIC_HW_H
#define OSL_PANIC_HW_H

/* 须在包含本头之前已 include stm32f4xx_hal.h（层级上 panic 路径不入 bsl）。 */

#define PANIC_LED_GPIO GPIOH
#define PANIC_LED_MASK 0x1C00U
#define PANIC_LED_MODE_MASK 0x03F00000U
#define PANIC_LED_MODE_OUT 0x01500000U
#define PANIC_LED_PIN_COUNT 3
static const uint8_t panic_led_pin[PANIC_LED_PIN_COUNT] = {10U, 11U, 12U};

#define PANIC_LED_RCC_CLK_ENABLE() __HAL_RCC_GPIOH_CLK_ENABLE()

#define PANIC_BEEP_GPIO GPIOI
#define PANIC_BEEP_PIN 11U
#define PANIC_BEEP_MODE_MASK (3U << (PANIC_BEEP_PIN * 2U))
#define PANIC_BEEP_MODE_OUT (1U << (PANIC_BEEP_PIN * 2U))
#define PANIC_BEEP_RCC_CLK_ENABLE() __HAL_RCC_GPIOI_CLK_ENABLE()

/* 实现在 osl/src/osl_panic.c：只写寄存器，避免 panic 时再进 bsl 驱动。 */
void osl_panic_beep_silence(void);

#endif /* OSL_PANIC_HW_H */
