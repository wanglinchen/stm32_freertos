/* Shell 串口：bsl_shell_uart.c
 * 目标板：野火 F429 挑战者 V2，USART3 (PC10/PC11, AF7, 115200 8N1)。
 *
 * 本口只给 fml_shell 使用：RX 中断 + 128 B 环形缓冲，TX 直接轮询。
 * 板级事实从 DTB 的 `brd,usart-shell` 节点读取；当前实现要求 USART3_BASE、
 * GPIOC 的 10/11，换板/换口必须改 DTS 和本文件的实例校验。
 */

#include "bsl_shell_uart.h"

#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SHELL_UART_TXE_GUARD 0xFFFFFUL
#define SHELL_UART_RX_RING_SIZE 128U
#define SHELL_UART_RX_RING_MASK (SHELL_UART_RX_RING_SIZE - 1U)
#define SHELL_UART_IRQ_PRIORITY 6U

static USART_TypeDef *s_uart;
static char s_label[16] = "USART3";
static uint32_t s_baud = 115200U;
static uint8_t s_ready;

static char s_rx_ring[SHELL_UART_RX_RING_SIZE];
static volatile uint32_t s_rx_head;
static volatile uint32_t s_rx_tail;
static volatile uint32_t s_rx_dropped;
static volatile uint32_t s_rx_errors;

_Static_assert((SHELL_UART_RX_RING_SIZE & SHELL_UART_RX_RING_MASK) == 0U,
               "shell UART RX ring size must be a power of two");

void USART3_IRQHandler(void);

static int port_is_c(const char *name)
{
    return (name != NULL) && (name[0] == 'C') && (name[1] == '\0');
}

static void shell_uart_putc(char c)
{
    uint32_t guard;

    if (s_ready == 0U || s_uart == NULL) {
        return;
    }
    guard = SHELL_UART_TXE_GUARD;
    while ((s_uart->SR & USART_SR_TXE) == 0U) {
        if (guard-- == 0U) {
            return;
        }
    }
    s_uart->DR = (uint16_t)(unsigned char)c;
}

static void shell_uart_rx_push(char c)
{
    uint32_t next = (s_rx_head + 1U) & SHELL_UART_RX_RING_MASK;

    if (next == (s_rx_tail & SHELL_UART_RX_RING_MASK)) {
        s_rx_dropped++;
        return;
    }
    s_rx_ring[s_rx_head & SHELL_UART_RX_RING_MASK] = c;
    s_rx_head = next;
}

void USART3_IRQHandler(void)
{
    uint32_t sr;

    if (s_ready == 0U || s_uart == NULL) {
        return;
    }

    sr = s_uart->SR;
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE |
               USART_SR_FE | USART_SR_PE)) == 0U) {
        return;
    }

    /* 读 SR 后再读 DR 清 RXNE / ORE；错误帧只计数、不压入缓冲。 */
    {
        uint32_t dr = s_uart->DR;

        if ((sr & (USART_SR_ORE | USART_SR_NE | USART_SR_FE |
                   USART_SR_PE)) != 0U) {
            s_rx_errors++;
        } else if ((sr & USART_SR_RXNE) != 0U) {
            shell_uart_rx_push((char)(dr & 0xFFU));
        }
    }
}

bsl_err_t bsl_shell_uart_init(void)
{
    bsl_fdt_node_t node;
    const char *label;
    const char *tx_port;
    const char *rx_port;
    uint32_t base = 0U;
    uint32_t baud = 0U;
    uint32_t tx_pin = 0U;
    uint32_t rx_pin = 0U;
    uint32_t pclk;
    uint32_t brr;
    GPIO_InitTypeDef gpio = {0};
    unsigned i;

    s_ready = 0U;
    s_uart = NULL;
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_rx_dropped = 0U;
    s_rx_errors = 0U;

    {
        int rc = bsl_fdt_init();
        if (rc != 0) {
            return (bsl_err_t)rc;
        }
    }
    node = bsl_fdt_find("brd,usart-shell", 0U);
    if (node == NULL) {
        return BSL_ERR_INVAL;
    }
    if (bsl_fdt_prop_u32(node, "reg", &base) == 0 ||
        bsl_fdt_prop_u32(node, "baud", &baud) == 0 ||
        bsl_fdt_prop_u32(node, "tx-pin", &tx_pin) == 0 ||
        bsl_fdt_prop_u32(node, "rx-pin", &rx_pin) == 0) {
        return BSL_ERR_INVAL;
    }
    tx_port = bsl_fdt_prop_string(node, "tx-port");
    rx_port = bsl_fdt_prop_string(node, "rx-port");
    if (!port_is_c(tx_port) || !port_is_c(rx_port) ||
        tx_pin != 10U || rx_pin != 11U) {
        return BSL_ERR_INVAL;
    }
    if (base != USART3_BASE || baud == 0U) {
        return BSL_ERR_INVAL;
    }

    label = bsl_fdt_prop_string(node, "label");
    s_label[0] = '\0';
    if (label != NULL) {
        for (i = 0U; i + 1U < sizeof(s_label) && label[i] != '\0'; i++) {
            s_label[i] = label[i];
        }
        s_label[i] = '\0';
    }
    if (s_label[0] == '\0') {
        for (i = 0U; i + 1U < sizeof(s_label) && i < 7U; i++) {
            s_label[i] = "USART3"[i];
        }
        s_label[i] = '\0';
    }
    s_baud = baud;

    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_USART3_CLK_ENABLE();

    gpio.Pin = (uint32_t)(1UL << tx_pin) | (uint32_t)(1UL << rx_pin);
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOC, &gpio);

    s_uart = (USART_TypeDef *)base;
    pclk = HAL_RCC_GetPCLK1Freq();
    if (pclk == 0U) {
        return BSL_ERR_INVAL;
    }
    brr = (pclk + (baud / 2U)) / baud;
    s_uart->CR1 = 0U;
    s_uart->CR2 = 0U;
    s_uart->CR3 = 0U;
    s_uart->BRR = brr;
    s_uart->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_UE;

    /*
     * 先置 ready 再开 NVIC：否则 NVIC 已使能、ISR 已进来时 s_ready 还是 0，
     * 中断直接返回不读 DR，RXNE 保持高但边沿不会再触发，第一个字节就丢了。
     */
    s_ready = 1U;

    /* 清掉上电/复位残留的 RXNE/ORE，再开 NVIC。 */
    (void)s_uart->SR;
    (void)s_uart->DR;
    HAL_NVIC_ClearPendingIRQ(USART3_IRQn);
    HAL_NVIC_SetPriority(USART3_IRQn, SHELL_UART_IRQ_PRIORITY, 0U);
    HAL_NVIC_EnableIRQ(USART3_IRQn);

    return BSL_OK;
}

const char *bsl_shell_uart_label(void)
{
    return s_label;
}

uint32_t bsl_shell_uart_baud(void)
{
    return s_baud;
}

void bsl_shell_uart_write(const char *s)
{
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        shell_uart_putc(*s);
        s++;
    }
}

int bsl_shell_uart_write_bytes(const char *buf, int len)
{
    int i;

    if (s_ready == 0U || buf == NULL || len <= 0) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        shell_uart_putc(buf[i]);
    }
    return len;
}

int bsl_shell_uart_read_byte(char *out)
{
    if (out == NULL || s_ready == 0U || s_rx_tail == s_rx_head) {
        return 0;
    }
    *out = s_rx_ring[s_rx_tail & SHELL_UART_RX_RING_MASK];
    s_rx_tail = (s_rx_tail + 1U) & SHELL_UART_RX_RING_MASK;
    return 1;
}

uint32_t bsl_shell_uart_rx_dropped(void)
{
    return s_rx_dropped;
}

uint32_t bsl_shell_uart_rx_errors(void)
{
    return s_rx_errors;
}
