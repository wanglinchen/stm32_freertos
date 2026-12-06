/* 宿主机单测用的最小 HAL 替身：stm32f4xx_hal.h
 *
 * 只在 scripts/test/unit 的 UART 用例里被 include 到（run_unit.py 把这个目录
 * 排在其它 -I 之前）。目的不是"模拟 HAL"，而是让 bsl_uart.c 这份纯逻辑
 * （环、临界区、原子入环、TXE 中断取字节）能在 PC 上编过：
 *   · USART_TypeDef 保留 SR/DR/BRR/CR1..CR3 的相对位置和 volatile；
 *   · 位掩码与 RM0090 一致（SR: PE/FE/NE/ORE/RXNE/TXE；CR1: RE/TE/RXNEIE/TXEIE/UE）；
 *   · RCC/NVIC 只给声明，由 test_bsl_uart.c 提供可断言的桩。
 *
 * 任何一处掩码写错，测试里"发完关 TXEIE""错误帧不计数据"这类断言会直接红，
 * 所以这层替身本身也是被校验的对象。
 */

#ifndef UT_SHIM_STM32F4XX_HAL_H
#define UT_SHIM_STM32F4XX_HAL_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    volatile uint32_t SR;
    volatile uint32_t DR;
    volatile uint32_t BRR;
    volatile uint32_t CR1;
    volatile uint32_t CR2;
    volatile uint32_t CR3;
} USART_TypeDef;

typedef struct {
    volatile uint32_t MODER;
    volatile uint32_t ODR;
} GPIO_TypeDef;

typedef enum {
    UT_IRQN_USART1 = 37,
    UT_IRQN_USART3 = 39,
} IRQn_Type;

/* 位掩码：与 stm32f429xx.h 的定义逐位对齐 */
#define USART_SR_PE 0x0001U
#define USART_SR_FE 0x0002U
#define USART_SR_NE 0x0004U
#define USART_SR_ORE 0x0008U
#define USART_SR_RXNE 0x0020U
#define USART_SR_TXE 0x0080U

#define USART_CR1_RE 0x0004U
#define USART_CR1_TE 0x0008U
#define USART_CR1_RXNEIE 0x0020U
#define USART_CR1_TXEIE 0x0080U
#define USART_CR1_UE 0x2000U

#define GPIO_PULLUP 1U
#define GPIO_SPEED_FREQ_VERY_HIGH 3U

#define __NOP() ((void)0)

uint32_t HAL_RCC_GetPCLK1Freq(void);
uint32_t HAL_RCC_GetPCLK2Freq(void);
void HAL_NVIC_SetPriority(IRQn_Type irqn, uint32_t preempt, uint32_t sub);
void HAL_NVIC_EnableIRQ(IRQn_Type irqn);
void HAL_NVIC_ClearPendingIRQ(IRQn_Type irqn);

#endif /* UT_SHIM_STM32F4XX_HAL_H */