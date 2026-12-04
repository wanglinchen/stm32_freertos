/* 板级串口：bsl_serial.c
 * 目标板：野火 F429 挑战者 V2，USART1 (PA9/PA10, AF7, 115200 8N1)。
 *
 * 只做字节传输；运行期等级阈值在 hal_log，前缀/格式化/banner 与 panic 环形缓冲在 fml_log。
 * 实例、波特率、TX/RX 引脚都从 DTB 的 `brd,usart-ch340` 节点取，不写第二份板级常量。
 *
 * RX 走 USART1 中断 + 本地环形缓冲：AT 控制通道不能靠 20 ms 轮询摸 DR，
 * 否则两个字节就可能把 DR 覆盖掉。中断只做“收字节、压环形”，解析在 fml_at。
 */

#include "bsl_serial.h"

#include "bsl_fdt.h"
#include "hal_log.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SERIAL_TXE_GUARD 0xFFFFFUL
#define SERIAL_RX_RING_SIZE 128U
#define SERIAL_RX_RING_MASK (SERIAL_RX_RING_SIZE - 1U)
#define SERIAL_IRQ_PRIORITY 6U

static USART_TypeDef *s_uart;
static char s_label[16] = "USART1";
static uint32_t s_baud = 115200U;
static uint8_t s_ready;
static uint8_t s_log_enabled = (uint8_t)BSL_SERIAL_LOG_DEFAULT;

static char s_rx_ring[SERIAL_RX_RING_SIZE];
static volatile uint32_t s_rx_head;
static volatile uint32_t s_rx_tail;
static volatile uint32_t s_rx_dropped;
static volatile uint32_t s_rx_errors;

_Static_assert((SERIAL_RX_RING_SIZE & SERIAL_RX_RING_MASK) == 0U,
               "RX ring size must be a power of two");

void USART1_IRQHandler(void);

static int port_is_a(const char *name)
{
    return (name != NULL) && (name[0] == 'A') && (name[1] == '\0');
}

static void uart_putc(char c)
{
    uint32_t guard;

    if (s_ready == 0U || s_uart == NULL) {
        return;
    }
    guard = SERIAL_TXE_GUARD;
    while ((s_uart->SR & USART_SR_TXE) == 0U) {
        if (guard-- == 0U) {
            return;
        }
    }
    s_uart->DR = (uint16_t)(unsigned char)c;
}

static void rx_push(char c)
{
    uint32_t next = (s_rx_head + 1U) & SERIAL_RX_RING_MASK;

    if (next == (s_rx_tail & SERIAL_RX_RING_MASK)) {
        s_rx_dropped++;
        return;
    }
    s_rx_ring[s_rx_head & SERIAL_RX_RING_MASK] = c;
    s_rx_head = next;
}

void USART1_IRQHandler(void)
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
            rx_push((char)(dr & 0xFFU));
        }
    }
}

bsl_err_t bsl_serial_init(void)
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
    node = bsl_fdt_find("brd,usart-ch340", 0U);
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
    if (!port_is_a(tx_port) || !port_is_a(rx_port) || tx_pin > 15U || rx_pin > 15U) {
        return BSL_ERR_INVAL;
    }
    if (base != USART1_BASE || baud == 0U) {
        return BSL_ERR_INVAL;
    }

    label = bsl_fdt_prop_string(node, "label");
    s_label[0] = '\0';
    if (label != NULL) {
        /* 保留 DTB 原始 label（如 `USART1_CH340`）；展示裁剪由 fml_log 负责。 */
        for (i = 0U; i + 1U < sizeof(s_label) && label[i] != '\0'; i++) {
            s_label[i] = label[i];
        }
        s_label[i] = '\0';
    }
    if (s_label[0] == '\0') {
        for (i = 0U; i + 1U < sizeof(s_label) && i < 7U; i++) {
            s_label[i] = "USART1"[i];
        }
        s_label[i] = '\0';
    }
    s_baud = baud;

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();

    gpio.Pin = (uint32_t)(1UL << tx_pin) | (uint32_t)(1UL << rx_pin);
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &gpio);

    s_uart = (USART_TypeDef *)base;
    pclk = HAL_RCC_GetPCLK2Freq();
    /* 与 bsl_shell 同一口径：pclk 为 0 说明时钟还没配好，此时 BRR 算出来是 0，
     * 串口会“初始化成功”却一个字节都发不出去 —— 必须显式失败。 */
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

    /* 先清掉上电/复位残留的 RXNE/ORE，再开 NVIC；否则第一个中断可能没有数据。 */
    (void)s_uart->SR;
    (void)s_uart->DR;
    HAL_NVIC_ClearPendingIRQ(USART1_IRQn);
    HAL_NVIC_SetPriority(USART1_IRQn, SERIAL_IRQ_PRIORITY, 0U);
    HAL_NVIC_EnableIRQ(USART1_IRQn);

    /* HAL 是叶子层，日志写口由 bsl 注册；hal_log 不反向 include bsl。 */
    hal_log_set_writer(bsl_serial_write_bytes);
    return BSL_OK;
}

const char *bsl_serial_label(void)
{
    return s_label;
}

uint32_t bsl_serial_baud(void)
{
    return s_baud;
}

void bsl_serial_set_log_enabled(int enabled)
{
    s_log_enabled = (uint8_t)(enabled != 0);
}

int bsl_serial_log_enabled(void)
{
    return (s_log_enabled != 0U);
}

void bsl_serial_set_log_level(uint8_t level)
{
    hal_log_set_level(level);
}

uint8_t bsl_serial_log_level(void)
{
    return hal_log_level();
}

void bsl_serial_write(const char *s)
{
    if (s == NULL || s_log_enabled == 0U) {
        return;
    }
    while (*s != '\0') {
        uart_putc(*s);
        s++;
    }
}

static int serial_write_bytes(const char *buf, int len, int gated)
{
    int i;

    if (s_ready == 0U || buf == NULL || len <= 0) {
        return 0;
    }
    if (gated != 0 && s_log_enabled == 0U) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        uart_putc(buf[i]);
    }
    return len;
}

int bsl_serial_write_bytes(const char *buf, int len)
{
    return serial_write_bytes(buf, len, 1);
}

int bsl_serial_write_bytes_raw(const char *buf, int len)
{
    /* panic 倒环与 AT 应答共用：日志关了也必须出字节，否则故障现场只剩闪灯。 */
    return serial_write_bytes(buf, len, 0);
}

void bsl_serial_write_raw(const char *s)
{
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        uart_putc(*s);
        s++;
    }
}

int bsl_serial_read_byte(char *out)
{
    if (out == NULL || s_ready == 0U || s_rx_tail == s_rx_head) {
        return 0;
    }
    *out = s_rx_ring[s_rx_tail & SERIAL_RX_RING_MASK];
    s_rx_tail = (s_rx_tail + 1U) & SERIAL_RX_RING_MASK;
    return 1;
}

uint32_t bsl_serial_rx_dropped(void)
{
    return s_rx_dropped;
}

uint32_t bsl_serial_rx_errors(void)
{
    return s_rx_errors;
}
