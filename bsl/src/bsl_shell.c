/* Shell 串口：bsl_shell.c
 * 目标板：野火 F429 挑战者 V2，USART3 (PC10/PC11, AF7, 115200 8N1)。
 *
 * 本文件只保留"这口串口是谁"的策略：DTB 校验、label、不带日志开关的裸写。
 * 寄存器动作（GPIO 复用 / BRR / NVIC / RX 环）在 bsl_uart，与 bsl_serial
 * 共用同一份实现；板级事实仍从 DTB 的 `brd,usart-shell` 节点读。
 */

#include "bsl_shell.h"

#include "bsl_fdt.h"
#include "bsl_uart.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SHELL_IRQ_PRIORITY 6U

static bsl_uart_hw_t s_hw;
static bsl_uart_t s_port;
static char s_label[16] = "USART3";
static char s_pins[20] = "TX=PC10 RX=PC11";
static uint32_t s_baud = 115200U;

void USART3_IRQHandler(void);

/* 引脚展示串也在 init 时按 DTB 生成一份，别在 fml 里写死 PC10/PC11：
 * 这个口现在是硬校验 PC10/PC11，但换板或换口时只改 DTB 才是对的路径，
 * 展示层不该是第二份板级常量。 */
static void pins_text(char *dst, char tx_port, uint32_t tx_pin,
                      char rx_port, uint32_t rx_pin)
{
    unsigned n = 0U;
    static const char head[4] = { 'T', 'X', '=', 'P' };
    static const char mid[5] = { ' ', 'R', 'X', '=', 'P' };
    unsigned i;

    for (i = 0U; i < sizeof(head); i++) {
        dst[n++] = head[i];
    }
    dst[n++] = tx_port;
    if (tx_pin >= 10U) {
        dst[n++] = (char)('0' + (tx_pin / 10U));
    }
    dst[n++] = (char)('0' + (tx_pin % 10U));
    for (i = 0U; i < sizeof(mid); i++) {
        dst[n++] = mid[i];
    }
    dst[n++] = rx_port;
    if (rx_pin >= 10U) {
        dst[n++] = (char)('0' + (rx_pin / 10U));
    }
    dst[n++] = (char)('0' + (rx_pin % 10U));
    dst[n] = '\0';
}

static int port_is_c(const char *name)
{
    return (name != NULL) && (name[0] == 'C') && (name[1] == '\0');
}

void USART3_IRQHandler(void)
{
    bsl_uart_irq(&s_port);
}

bsl_err_t bsl_shell_init(void)
{
    bsl_fdt_node_t node;
    const char *label;
    const char *tx_port;
    const char *rx_port;
    uint32_t base = 0U;
    uint32_t baud = 0U;
    uint32_t tx_pin = 0U;
    uint32_t rx_pin = 0U;
    unsigned i;

    /* 与旧实现同序：先让端口不可用再校验 DTB，失败不沿用上次的 ready。 */
    s_hw.regs = NULL;
    bsl_uart_bind(&s_port, &s_hw);

    {
        int r = bsl_fdt_init();
        if (r != 0) {
            return (bsl_err_t)r;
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
    pins_text(s_pins, tx_port[0], tx_pin, rx_port[0], rx_pin);

    s_hw.regs = (USART_TypeDef *)base;
    s_hw.port = GPIOC;
    s_hw.tx_pin = tx_pin;
    s_hw.rx_pin = rx_pin;
    s_hw.alternate = GPIO_AF7_USART3;
    s_hw.irqn = USART3_IRQn;
    s_hw.apb1 = 1U; /* USART3 挂 APB1，取 PCLK1 */
    s_hw.irq_priority = SHELL_IRQ_PRIORITY;

    __HAL_RCC_USART3_CLK_ENABLE();
    return (bsl_err_t)bsl_uart_open(&s_port, baud);
}

const char *bsl_shell_label(void)
{
    return s_label;
}

uint32_t bsl_shell_baud(void)
{
    return s_baud;
}

bsl_err_t bsl_shell_set_baud(uint32_t baud)
{
    int rc = bsl_uart_set_baud(&s_port, baud);

    if (rc != BSL_OK) {
        return (bsl_err_t)rc;
    }
    s_baud = baud;
    return BSL_OK;
}

const char *bsl_shell_pins(void)
{
    return s_pins;
}

void bsl_shell_write(const char *s)
{
    bsl_uart_puts(&s_port, s);
}

int bsl_shell_write_bytes(const char *buf, int len)
{
    return bsl_uart_write_bytes(&s_port, buf, len);
}

int bsl_shell_read_byte(char *out)
{
    return bsl_uart_read_byte(&s_port, out);
}

uint32_t bsl_shell_rx_dropped(void)
{
    return bsl_uart_rx_dropped(&s_port);
}

uint32_t bsl_shell_rx_errors(void)
{
    return bsl_uart_rx_errors(&s_port);
}

uint32_t bsl_shell_tx_dropped(void)
{
    return bsl_uart_tx_dropped(&s_port);
}
