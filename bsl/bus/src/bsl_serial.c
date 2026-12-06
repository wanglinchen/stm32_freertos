/* 板级串口：bsl_serial.c
 * 目标板：野火 F429 挑战者 V2，USART1 (PA9/PA10, AF7, 115200 8N1)。
 *
 * 本文件只保留"这口串口是谁"的策略：一张描述符、一个中断入口、日志总开关，
 * 以及把写口注册给 hal_log。DTB 校验与端口装配在 bsl_uart_port，
 * 寄存器动作在 bsl_uart，两者都只有一份实现。
 *
 * 实例、波特率、TX/RX 引脚都从 DTB 的 `brd,usart-ch340` 节点取，不写第二份板级常量。
 */

#include "bsl_serial.h"

#include "bsl_uart_port.h"
#include "hal_log.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SERIAL_IRQ_PRIORITY 6U

static bsl_uart_port_t s_port;
static uint8_t s_log_enabled = (uint8_t)BSL_SERIAL_LOG_DEFAULT;

void USART1_IRQHandler(void);

static void serial_clk_enable(void)
{
    __HAL_RCC_USART1_CLK_ENABLE();
}

/* 这块板的日志口：USART1 挂 APB2，引脚交给 DTB。 */
static const bsl_uart_port_cfg_t s_serial_cfg = {
    "brd,usart-ch340",     /* dtb_node */
    "USART1",              /* fallback_label */
    'A',                   /* gpio_port */
    USART1_BASE,           /* usart_base */
    GPIOA,                 /* gpio */
    GPIO_AF7_USART1,       /* alternate */
    USART1_IRQn,           /* irqn */
    0U,                    /* apb1：USART1 挂 APB2，取 PCLK2 */
    SERIAL_IRQ_PRIORITY,   /* irq_priority */
    BSL_UART_PORT_PIN_ANY, /* tx_pin：由 DTB 决定 */
    BSL_UART_PORT_PIN_ANY, /* rx_pin：由 DTB 决定 */
    serial_clk_enable,     /* clk_enable */
};

void USART1_IRQHandler(void)
{
    bsl_uart_irq(&s_port.uart);
}

bsl_err_t bsl_serial_init(void)
{
    bsl_err_t rc = bsl_uart_port_attach(&s_port, &s_serial_cfg);

    if (rc != BSL_OK) {
        return rc;
    }
    /* HAL 是叶子层，日志写口由 bsl 注册；hal_log 不反向 include bsl。 */
    hal_log_set_writer(bsl_serial_write_bytes);
    return BSL_OK;
}

const char *bsl_serial_label(void)
{
    return s_port.label;
}

uint32_t bsl_serial_baud(void)
{
    return s_port.baud;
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
    bsl_uart_puts(&s_port.uart, s);
}

int bsl_serial_write_bytes(const char *buf, int len)
{
    if (s_log_enabled == 0U) {
        return 0;
    }
    return bsl_uart_write_bytes(&s_port.uart, buf, len);
}

int bsl_serial_write_bytes_raw(const char *buf, int len)
{
    /* panic 倒环与 AT 应答共用：日志关了也必须出字节，否则故障现场只剩闪灯。
     * 这条出口不排队：先把 TX 环里残留的日志忙等发完，再忙等直写这段，
     * 保证"按调用顺序立刻出现在线上"。两步的顺序收在 bsl_uart_write_raw()
     * 里，这里不再自己拼——只调直写会丢掉"先排空环"的前提。 */
    return bsl_uart_write_raw(&s_port.uart, buf, len);
}

void bsl_serial_write_raw(const char *s)
{
    unsigned len = 0U;

    if (s == NULL) {
        return;
    }
    while (s[len] != '\0') {
        len++;
    }
    (void)bsl_serial_write_bytes_raw(s, (int)len);
}

int bsl_serial_read_byte(char *out)
{
    return bsl_uart_read_byte(&s_port.uart, out);
}

uint32_t bsl_serial_rx_dropped(void)
{
    return bsl_uart_rx_dropped(&s_port.uart);
}

uint32_t bsl_serial_rx_errors(void)
{
    return bsl_uart_rx_errors(&s_port.uart);
}

uint32_t bsl_serial_tx_dropped(void)
{
    return bsl_uart_tx_dropped(&s_port.uart);
}