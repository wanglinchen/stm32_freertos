/* UART 通道驱动：bsl_uart.c
 * 两路串口原先各自实现一份 putc / rx_push / IRQ / read_byte：同一段
 * "读 SR、判 RXNE/ORE、压环" 抄了两遍。抄错一份的症状是"一个口能用，
 * 另一个口丢首字节或把错误帧当数据"，而两份代码逐行看又都对。
 * 本文件是唯一一份寄存器动作，实例差异（端口/引脚/复用/时钟域）全在
 * bsl_uart_hw_t 里。
 */

#include "bsl_uart.h"

#include "bsl_err.h"
#include "bsl_gpio.h"

_Static_assert((BSL_UART_RX_RING_SIZE & (BSL_UART_RX_RING_SIZE - 1U)) == 0U,
               "UART RX ring size must be a power of two");

void bsl_uart_bind(bsl_uart_t *u, const bsl_uart_hw_t *hw)
{
    u->hw = hw;
    u->head = 0U;
    u->tail = 0U;
    u->dropped = 0U;
    u->errors = 0U;
    u->ready = 0U;
}

int bsl_uart_open(bsl_uart_t *u, uint32_t baud)
{
    const bsl_uart_hw_t *hw;
    uint32_t pclk;
    uint32_t brr;
    uint16_t pins;

    if (u == NULL || u->hw == NULL) {
        return BSL_ERR_INVAL;
    }
    hw = u->hw;
    if (hw->regs == NULL || hw->port == NULL || baud == 0U ||
        hw->tx_pin > 15U || hw->rx_pin > 15U) {
        return BSL_ERR_INVAL;
    }

    u->ready = 0U;
    bsl_gpio_clock_enable(hw->port);
    pins = (uint16_t)((1UL << hw->tx_pin) | (1UL << hw->rx_pin));
    /* RX 上拉：外接线悬空时不做上拉，一个噪声就能凑出一帧假数据。 */
    bsl_gpio_alternate(hw->port, pins, hw->alternate, GPIO_PULLUP,
                       GPIO_SPEED_FREQ_VERY_HIGH);

    pclk = (hw->apb1 != 0U) ? HAL_RCC_GetPCLK1Freq() : HAL_RCC_GetPCLK2Freq();
    /* pclk 为 0 说明时钟还没配好，BRR 会算成 0：串口"初始化成功"却一个
     * 字节都发不出去。必须显式失败，不能带着 0 分频继续跑。 */
    if (pclk == 0U) {
        return BSL_ERR_INVAL;
    }
    brr = (pclk + (baud / 2U)) / baud;
    hw->regs->CR1 = 0U;
    hw->regs->CR2 = 0U;
    hw->regs->CR3 = 0U;
    hw->regs->BRR = brr;
    hw->regs->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE |
                    USART_CR1_UE;

    /*
     * 先置 ready 再开 NVIC：否则 NVIC 已使能、ISR 已进来时 ready 还是 0，
     * 中断直接返回不读 DR，RXNE 保持高但边沿不会再触发，第一个字节就丢了。
     */
    u->ready = 1U;

    /* 先清掉上电/复位残留的 RXNE/ORE，再开 NVIC；否则第一个中断可能没有数据。 */
    (void)hw->regs->SR;
    (void)hw->regs->DR;
    HAL_NVIC_ClearPendingIRQ(hw->irqn);
    HAL_NVIC_SetPriority(hw->irqn, hw->irq_priority, 0U);
    HAL_NVIC_EnableIRQ(hw->irqn);
    return BSL_OK;
}

void bsl_uart_irq(bsl_uart_t *u)
{
    const bsl_uart_hw_t *hw;
    uint32_t sr;
    uint32_t dr;
    uint32_t next;

    if (u == NULL || u->hw == NULL || u->ready == 0U) {
        return;
    }
    hw = u->hw;
    sr = hw->regs->SR;
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE | USART_SR_FE |
               USART_SR_PE)) == 0U) {
        return;
    }

    /* 读 SR 后再读 DR 清 RXNE / ORE；错误帧只计数、不压入缓冲。 */
    dr = hw->regs->DR;
    if ((sr & (USART_SR_ORE | USART_SR_NE | USART_SR_FE | USART_SR_PE)) != 0U) {
        u->errors++;
        return;
    }
    if ((sr & USART_SR_RXNE) == 0U) {
        return;
    }

    next = (u->head + 1U) & (BSL_UART_RX_RING_SIZE - 1U);
    if (next == (u->tail & (BSL_UART_RX_RING_SIZE - 1U))) {
        u->dropped++;
        return;
    }
    u->ring[u->head & (BSL_UART_RX_RING_SIZE - 1U)] = (char)(dr & 0xFFU);
    u->head = next;
}

void bsl_uart_putc(bsl_uart_t *u, char c)
{
    const bsl_uart_hw_t *hw;
    uint32_t guard;

    if (u == NULL || u->hw == NULL || u->ready == 0U) {
        return;
    }
    hw = u->hw;
    guard = BSL_UART_TXE_GUARD;
    while ((hw->regs->SR & USART_SR_TXE) == 0U) {
        if (guard-- == 0U) {
            return;
        }
    }
    hw->regs->DR = (uint16_t)(unsigned char)c;
}

void bsl_uart_puts(bsl_uart_t *u, const char *s)
{
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        bsl_uart_putc(u, *s);
        s++;
    }
}

int bsl_uart_write_bytes(bsl_uart_t *u, const char *buf, int len)
{
    int i;

    if (u == NULL || u->ready == 0U || buf == NULL || len <= 0) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        bsl_uart_putc(u, buf[i]);
    }
    return len;
}

int bsl_uart_read_byte(bsl_uart_t *u, char *out)
{
    if (u == NULL || out == NULL || u->ready == 0U || u->tail == u->head) {
        return 0;
    }
    *out = u->ring[u->tail & (BSL_UART_RX_RING_SIZE - 1U)];
    u->tail = (u->tail + 1U) & (BSL_UART_RX_RING_SIZE - 1U);
    return 1;
}

uint32_t bsl_uart_rx_dropped(const bsl_uart_t *u)
{
    return (u == NULL) ? 0U : u->dropped;
}

uint32_t bsl_uart_rx_errors(const bsl_uart_t *u)
{
    return (u == NULL) ? 0U : u->errors;
}
