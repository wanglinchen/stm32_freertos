/* UART 端口装配：bsl_uart_port.c
 *
 * 一份"DTB / 板级事实 → 可收发端口"的实现。bsl_serial 与 bsl_shell 原先各抄
 * 一份这段，改一处漏一处就哑一个口，现在只留这里一份；两个端口文件只负责
 * 给出自己的描述符和中断入口。
 */

#include "bsl_uart_port.h"

#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#include <stddef.h>
#include <stdint.h>

/* DTB 里 tx-port / rx-port 的取值必须与描述符声明的 GPIO 口一致。 */
static int port_matches(const char *name, char gpio_port)
{
    return (name != NULL) && (name[0] == gpio_port) && (name[1] == '\0');
}

/* 拷贝展示用 label；DTB 没给或给空时回落描述符里的名字。 */
static void label_copy(char *dst, unsigned cap, const char *src, const char *fallback)
{
    unsigned i = 0U;

    if (dst == NULL || cap == 0U) {
        return;
    }
    if (src != NULL) {
        while (i + 1U < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    if (i == 0U && fallback != NULL) {
        while (i + 1U < cap && fallback[i] != '\0') {
            dst[i] = fallback[i];
            i++;
        }
    }
    dst[i] = '\0';
}

/* 一个十进制引脚号（0..15）写成两位。 */
static unsigned pin_text(char *dst, unsigned n, unsigned cap, uint32_t pin)
{
    if (n + 1U < cap) {
        dst[n++] = (char)('0' + (pin / 10U));
    }
    if (n + 1U < cap) {
        dst[n++] = (char)('0' + (pin % 10U));
    }
    dst[n] = '\0';
    return n;
}

void bsl_uart_pins_text(char *dst, unsigned cap, const char *tx_port,
                        uint32_t tx_pin, const char *rx_port, uint32_t rx_pin)
{
    unsigned n = 0U;
    unsigned i;

    if (dst == NULL || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    for (i = 0U; i + 1U < cap && "TX=P"[i] != '\0'; i++) {
        dst[n++] = "TX=P"[i];
    }
    if (tx_port != NULL && n + 1U < cap) {
        dst[n++] = tx_port[0];
    }
    n = pin_text(dst, n, cap, tx_pin);
    for (i = 0U; i + 1U < cap && " RX=P"[i] != '\0'; i++) {
        dst[n++] = " RX=P"[i];
    }
    if (rx_port != NULL && n + 1U < cap) {
        dst[n++] = rx_port[0];
    }
    (void)pin_text(dst, n, cap, rx_pin);
}

bsl_err_t bsl_uart_port_attach(bsl_uart_port_t *port, const bsl_uart_port_cfg_t *cfg)
{
    bsl_fdt_node_t node;
    const char *tx_port;
    const char *rx_port;
    uint32_t base = 0U;
    uint32_t baud = 0U;
    uint32_t tx_pin = 0U;
    uint32_t rx_pin = 0U;
    int r;

    if (port == NULL || cfg == NULL) {
        return BSL_ERR_INVAL;
    }

    /* 先让端口不可用再校验 DTB：失败时不沿用上一次 init 留下的 ready 与
     * 环内残留，避免半截状态被后续调用当真。 */
    port->hw.regs = NULL;
    bsl_uart_bind(&port->uart, &port->hw);

    r = bsl_fdt_init();
    if (r != 0) {
        return (bsl_err_t)r;
    }
    node = bsl_fdt_find(cfg->dtb_node, 0U);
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
    if (!port_matches(tx_port, cfg->gpio_port) ||
        !port_matches(rx_port, cfg->gpio_port) ||
        tx_pin > 15U || rx_pin > 15U) {
        return BSL_ERR_INVAL;
    }
    /* 描述符写死的引脚是硬约束；填 PORT_PIN_ANY 则表示这个脚交给 DTB。 */
    if ((cfg->tx_pin != BSL_UART_PORT_PIN_ANY) && (tx_pin != (uint32_t)cfg->tx_pin)) {
        return BSL_ERR_INVAL;
    }
    if ((cfg->rx_pin != BSL_UART_PORT_PIN_ANY) && (rx_pin != (uint32_t)cfg->rx_pin)) {
        return BSL_ERR_INVAL;
    }
    if (base != cfg->usart_base || baud == 0U) {
        return BSL_ERR_INVAL;
    }

    label_copy(port->label, sizeof(port->label),
               bsl_fdt_prop_string(node, "label"), cfg->fallback_label);
    port->baud = baud;

    port->hw.regs = (USART_TypeDef *)base;
    port->hw.port = cfg->gpio;
    port->hw.tx_pin = tx_pin;
    port->hw.rx_pin = rx_pin;
    port->hw.alternate = cfg->alternate;
    port->hw.irqn = cfg->irqn;
    port->hw.apb1 = cfg->apb1;
    port->hw.irq_priority = cfg->irq_priority;

    /* 外设时钟用编译期宏，不能按运行期实例选，所以由描述符带一个函数进来。 */
    if (cfg->clk_enable != NULL) {
        cfg->clk_enable();
    }
    return (bsl_err_t)bsl_uart_open(&port->uart, baud);
}