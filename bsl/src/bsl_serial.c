/* 板级串口：bsl_serial.c
 * 目标板：野火 F429 挑战者 V2，USART1 (PA9/PA10, AF7, 115200 8N1)。
 *
 * 本文件只保留"这口串口是谁"的策略：DTB 校验、label、日志总开关与等级转发、
 * 把写口注册给 hal_log。寄存器动作（GPIO 复用 / BRR / NVIC / RX 环）在 bsl_uart，
 * 与 bsl_shell 共用同一份实现。
 *
 * 实例、波特率、TX/RX 引脚都从 DTB 的 `brd,usart-ch340` 节点取，不写第二份板级常量。
 */

#include "bsl_serial.h"

#include "bsl_fdt.h"
#include "bsl_uart.h"
#include "hal_log.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SERIAL_IRQ_PRIORITY 6U

static bsl_uart_hw_t s_hw;
static bsl_uart_t s_port;
static char s_label[16] = "USART1";
static uint32_t s_baud = 115200U;
static uint8_t s_log_enabled = (uint8_t)BSL_SERIAL_LOG_DEFAULT;

void USART1_IRQHandler(void);

static int port_is_a(const char *name)
{
    return (name != NULL) && (name[0] == 'A') && (name[1] == '\0');
}

void USART1_IRQHandler(void)
{
    bsl_uart_irq(&s_port);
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
    bsl_err_t rc;
    unsigned i;

    /* 与旧实现同序：先把端口置为不可用再校验 DTB，
     * 失败时不会沿用上一次初始化留下的 ready 与环内残留。 */
    s_hw.regs = NULL;
    bsl_uart_bind(&s_port, &s_hw);

    {
        int r = bsl_fdt_init();
        if (r != 0) {
            return (bsl_err_t)r;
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

    s_hw.regs = (USART_TypeDef *)base;
    s_hw.port = GPIOA;
    s_hw.tx_pin = tx_pin;
    s_hw.rx_pin = rx_pin;
    s_hw.alternate = GPIO_AF7_USART1;
    s_hw.irqn = USART1_IRQn;
    s_hw.apb1 = 0U; /* USART1 挂 APB2，取 PCLK2 */
    s_hw.irq_priority = SERIAL_IRQ_PRIORITY;

    /* 外设时钟用编译期宏，不能按运行期实例选，所以留在这里。 */
    __HAL_RCC_USART1_CLK_ENABLE();
    rc = (bsl_err_t)bsl_uart_open(&s_port, baud);
    if (rc != BSL_OK) {
        return rc;
    }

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

bsl_err_t bsl_serial_set_baud(uint32_t baud)
{
    int rc = bsl_uart_set_baud(&s_port, baud);

    if (rc != BSL_OK) {
        return (bsl_err_t)rc;
    }
    s_baud = baud;
    return BSL_OK;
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
    bsl_uart_puts(&s_port, s);
}

int bsl_serial_write_bytes(const char *buf, int len)
{
    if (s_log_enabled == 0U) {
        return 0;
    }
    return bsl_uart_write_bytes(&s_port, buf, len);
}

int bsl_serial_write_bytes_raw(const char *buf, int len)
{
    /* panic 倒环与 AT 应答共用：日志关了也必须出字节，否则故障现场只剩闪灯。
     * 这条出口不排队：先把 TX 环里残留的日志忙等发完，再忙等直写这段，
     * 保证"按调用顺序立刻出现在线上"。两步的顺序收在 bsl_uart_write_raw()
     * 里，这里不再自己拼——只调直写会丢掉"先排空环"的前提。 */
    return bsl_uart_write_raw(&s_port, buf, len);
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
    return bsl_uart_read_byte(&s_port, out);
}

uint32_t bsl_serial_rx_dropped(void)
{
    return bsl_uart_rx_dropped(&s_port);
}

uint32_t bsl_serial_rx_errors(void)
{
    return bsl_uart_rx_errors(&s_port);
}

uint32_t bsl_serial_tx_dropped(void)
{
    return bsl_uart_tx_dropped(&s_port);
}
