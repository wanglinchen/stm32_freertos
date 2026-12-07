/* 自动生成，勿手改（入库保存，refcheck 会复算比对）：python scripts/build/build.py update
 * 源：project/dts/fire_board.dtsi 的 leds / beep 节点（合成进 out/dts/fire.dts）
 *
 * 只给 panic 停机环用：panic 时栈可能已经崩了，不能遍历 FDT、也不能走 bsl
 * 驱动，只能拿编译期常量直写 GPIO 寄存器。值由 update 从 DTS 现算，
 * 所以「板级事实唯一真源 = DTS」在这里同样成立，不再需要人工同步。 */
#ifndef BOARD_PANIC_HW_H
#define BOARD_PANIC_HW_H

#include <stdint.h>

/* 三灯：fire.dts 的 leds 节点（active-low，共阳低电平点亮），同一口 GPIOH */
#define PANIC_LED_GPIO GPIOH
#define PANIC_LED_PIN_COUNT 3
#define PANIC_LED_MASK 0x1C00U
#define PANIC_LED_MODE_MASK 0x03F00000U
#define PANIC_LED_MODE_OUT 0x01500000U
static const uint8_t panic_led_pin[PANIC_LED_PIN_COUNT] = {10U, 11U, 12U};
#define PANIC_LED_RCC_CLK_ENABLE() __HAL_RCC_GPIOH_CLK_ENABLE()

/* 蜂鸣器：fire.dts 的 beep 节点（高电平响），GPIOI11 */
#define PANIC_BEEP_GPIO GPIOI
#define PANIC_BEEP_PIN 11U
#define PANIC_BEEP_MODE_MASK 0x00C00000U
#define PANIC_BEEP_MODE_OUT 0x00400000U
#define PANIC_BEEP_RCC_CLK_ENABLE() __HAL_RCC_GPIOI_CLK_ENABLE()

#endif /* BOARD_PANIC_HW_H */
