/* bsl 板级串口：bsl_serial.c
 * 目标板：野火 F429 挑战者 V2，USART1 (PA9/PA10, AF7, 115200 8N1)。
 *
 * 只做字节传输与 panic 用的最后若干行缓冲；日志级别/前缀/格式化在 fml_log。
 * 实例、波特率、TX/RX 引脚都从 DTB 的 `brd,usart-ch340` 节点取，不写第二份板级常量。
 */

#include "bsl_serial.h"

#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#define SERIAL_RING_SIZE 256U
#define SERIAL_TXE_GUARD 0xFFFFFUL

static USART_TypeDef *s_uart;
static char s_ring[SERIAL_RING_SIZE];
static char s_label[16] = "USART1";
static uint32_t s_baud = 115200U;
static unsigned s_ring_head;
static unsigned s_ring_count;
static uint8_t s_ready;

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

static void ring_put(char c)
{
    s_ring[s_ring_head] = c;
    s_ring_head = (s_ring_head + 1U) % SERIAL_RING_SIZE;
    if (s_ring_count < SERIAL_RING_SIZE) {
        s_ring_count++;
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
        /* DTB 的 label 是 `USART1_CH340`；banner 只报外设实例名，所以截到 `_`。 */
        for (i = 0U; i + 1U < sizeof(s_label) && label[i] != '\0' && label[i] != '_'; i++) {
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
    brr = (pclk + (baud / 2U)) / baud;
    s_uart->CR1 = 0U;
    s_uart->CR2 = 0U;
    s_uart->CR3 = 0U;
    s_uart->BRR = brr;
    s_uart->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;

    s_ready = 1U;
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

void bsl_serial_write(const char *s)
{
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        ring_put(*s);
        uart_putc(*s);
        s++;
    }
}

void bsl_serial_dump_ring(void)
{
    unsigned i;
    unsigned idx;

    if (s_ready == 0U || s_ring_count == 0U) {
        return;
    }
    idx = (s_ring_head + SERIAL_RING_SIZE - s_ring_count) % SERIAL_RING_SIZE;
    for (i = 0U; i < s_ring_count; i++) {
        uart_putc(s_ring[idx]);
        idx = (idx + 1U) % SERIAL_RING_SIZE;
    }
    s_ring_count = 0U;
}

/*
 * newlib `_write` 的强符号覆盖：`osl_boot.c` 里是 weak 空桩。放在 bsl 是因为
 * 只有这一层知道 debug UART 的寄存器地址；osl 不 include bsl。
 */
int osl_debug_uart_write(const char *buf, int len);
int osl_debug_uart_write(const char *buf, int len)
{
    int i;

    if (s_ready == 0U || buf == NULL || len <= 0) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        uart_putc(buf[i]);
    }
    return len;
}
