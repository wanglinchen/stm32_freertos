/* Shell 串口：bsl_shell.c
 * 目标板：野火 F429 挑战者 V2，USART3 (PC10/PC11, AF7, 115200 8N1)。
 *
 * 本文件只保留"这口串口是谁"的策略：一张描述符、一个中断入口、一枚不带
 * 日志开关的裸写口。DTB 校验与端口装配在 bsl_uart_port，寄存器动作在
 * bsl_uart，两者都只有一份实现；板级事实仍从 DTB 的 `brd,usart-shell` 节点读。
 */

#include "bsl_shell.h"

#include "bsl_uart_port.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SHELL_IRQ_PRIORITY 6U

static bsl_uart_port_t s_port;
static char s_pins[20] = "TX=PC10 RX=PC11";

void USART3_IRQHandler(void);

static void shell_clk_enable(void)
{
    __HAL_RCC_USART3_CLK_ENABLE();
}

/* 这块板的 shell 口：USART3 挂 APB1；PC10/PC11 是硬约束，不跟随 DTB 漂移
 * （PC10/PC11 同时是 SD 卡的 DATA2/DATA3，选错脚现场是"能通电、全是乱码"）。 */
static const bsl_uart_port_cfg_t s_shell_cfg = {
    "brd,usart-shell",  /* dtb_node */
    "USART3",           /* fallback_label */
    'C',                /* gpio_port */
    USART3_BASE,        /* usart_base */
    GPIOC,              /* gpio */
    GPIO_AF7_USART3,    /* alternate */
    USART3_IRQn,        /* irqn */
    1U,                 /* apb1：USART3 挂 APB1，取 PCLK1 */
    SHELL_IRQ_PRIORITY, /* irq_priority */
    10,                 /* tx_pin：硬约束 PC10 */
    11,                 /* rx_pin：硬约束 PC11 */
    shell_clk_enable,   /* clk_enable */
};

void USART3_IRQHandler(void)
{
    bsl_uart_irq(&s_port.uart);
}

bsl_err_t bsl_shell_init(void)
{
    bsl_err_t rc = bsl_uart_port_attach(&s_port, &s_shell_cfg);

    if (rc != BSL_OK) {
        return rc;
    }
    /* 引脚展示串按 DTB 生成：换板换口时只改 DTB，展示层不做第二份板级常量。 */
    bsl_uart_pins_text(s_pins, sizeof(s_pins), "C", s_port.hw.tx_pin,
                       "C", s_port.hw.rx_pin);
    return BSL_OK;
}

const char *bsl_shell_label(void)
{
    return s_port.label;
}

uint32_t bsl_shell_baud(void)
{
    return s_port.baud;
}

const char *bsl_shell_pins(void)
{
    return s_pins;
}

void bsl_shell_write(const char *s)
{
    if (s == NULL) {
        return;
    }
    bsl_uart_puts(&s_port.uart, s);
}

int bsl_shell_write_bytes(const char *buf, int len)
{
    return bsl_uart_write_bytes(&s_port.uart, buf, len);
}

int bsl_shell_read_byte(char *out)
{
    return bsl_uart_read_byte(&s_port.uart, out);
}

uint32_t bsl_shell_rx_dropped(void)
{
    return bsl_uart_rx_dropped(&s_port.uart);
}

uint32_t bsl_shell_rx_errors(void)
{
    return bsl_uart_rx_errors(&s_port.uart);
}

uint32_t bsl_shell_tx_dropped(void)
{
    return bsl_uart_tx_dropped(&s_port.uart);
}