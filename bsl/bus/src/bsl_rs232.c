/* RS-232 通道驱动：bsl_rs232.c
 *
 * 板级事实（原理图 Page 7 / J59 J70）：MAX3232 的 T1IN/R1OUT 经跳帽分别接
 * PC6(UART6_TX) 与 PC7(UART6_RX)，AF8。收发器没有使能脚，软件只有一个
 * USART6 要开，所以这里全部复用 bsl_uart_port / bsl_uart，不再抄第二份
 * 寄存器动作 —— 抄一份就会在"改一个口漏另一个口"时哑掉。
 *
 * 自检用 HDSEL：F4 的 USART 在单引脚模式里把 TX 与 RX 内部短接，发出去的
 * 字节会立刻进接收端。板上没有 DB9 回环线时，这是唯一能证明"引脚复用、
 * 波特率、TE/RE 都成立"的办法。
 */

#include "bsl_rs232.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_uart_port.h"

#include "stm32f4xx_hal.h"

#include <stdint.h>

#define RS232_IRQ_PRIORITY 7U

/* HDSEL 自检的忙等上限：115200 下一个字节约 87 µs，168 MHz 下约 1.5 万
 * 个内核周期。取 200 万次轮询（≈数毫秒），只防"时钟没起、引脚被短接"时
 * 把调用方永久卡死，不是吞吐调参。 */
#define RS232_ECHO_GUARD 2000000U

struct bsl_rs232_dev {
    uint8_t ready;
    uint8_t index;
};

static bsl_uart_port_t s_port;
static struct bsl_rs232_dev s_dev;
static uint8_t s_inited;

void USART6_IRQHandler(void);

static void rs232_clk_enable(void)
{
    __HAL_RCC_USART6_CLK_ENABLE();
}

/* USART6 挂 APB2（PCLK2）；引脚按 J59/J70 跳帽事实硬约束在 PC6/PC7，
 * DTB 若写成别的脚直接拒绝，避免"跳帽在一处、DTS 写另一处"的哑口。 */
static const bsl_uart_port_cfg_t s_rs232_cfg = {
    "brd,usart-rs232",  /* dtb_node */
    "USART6",           /* fallback_label */
    'C',                /* gpio_port */
    USART6_BASE,        /* usart_base */
    GPIOC,              /* gpio */
    GPIO_AF8_USART6,    /* alternate */
    USART6_IRQn,        /* irqn */
    0U,                 /* apb1：USART6 挂 APB2，取 PCLK2 */
    RS232_IRQ_PRIORITY, /* irq_priority */
    6,                  /* tx_pin */
    7,                  /* rx_pin */
    rs232_clk_enable,   /* clk_enable */
};

void USART6_IRQHandler(void)
{
    bsl_uart_irq(&s_port.uart);
}

bsl_rs232_handle_t bsl_rs232_open(unsigned index)
{
    if (index != 0U) {
        return 0;
    }
    return &s_dev;
}

/* DTS 的 status 只有 "okay" 才算在位。这一条在液晶落地后变成硬需求：
 * PC7 同时是 LCD 的 G6，RS-232 只要还去配 PC7 就会把液晶的绿最低位抢回来。 */
static int rs232_status_okay(bsl_fdt_node_t node)
{
    const char *st = bsl_fdt_prop_string(node, "status");
    static const char okay[] = "okay";
    unsigned i = 0U;

    if (st == NULL) {
        return 1;
    }
    while (okay[i] != '\0' && st[i] == okay[i]) {
        i++;
    }
    return (okay[i] == '\0' && st[i] == '\0') ? 1 : 0;
}

int bsl_rs232_handle_init(bsl_rs232_handle_t self)
{
    bsl_err_t rc;
    bsl_fdt_node_t node;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (s_inited != 0U && self->ready != 0U) {
        return (int)BSL_OK;
    }
    self->index = 0U;
    self->ready = 0U;
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return (int)rc;
    }
    node = bsl_fdt_find(s_rs232_cfg.dtb_node, 0U);
    if (node != NULL && rs232_status_okay(node) == 0) {
        g_bsl_last_error = BSL_ERR_RS232_DISABLED;
        return (int)BSL_ERR_RS232_DISABLED;
    }
    rc = bsl_uart_port_attach(&s_port, &s_rs232_cfg);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return (int)rc;
    }
    self->ready = 1U;
    s_inited = 1U;
    return (int)BSL_OK;
}

const char *bsl_rs232_handle_label(bsl_rs232_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return "-";
    }
    return s_port.label;
}

uint32_t bsl_rs232_handle_baud(bsl_rs232_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return s_port.baud;
}

int bsl_rs232_handle_write(bsl_rs232_handle_t self, const char *buf, int len)
{
    if (self == 0 || self->ready == 0U || buf == 0 || len <= 0) {
        return 0;
    }
    /* 走 TX 环：调用方（shell / 上层协议）不该为一个慢速串口阻塞。
     * 返回 len 只表示"已交给驱动"，实际丢弃量看 tx_dropped。 */
    return bsl_uart_write_bytes(&s_port.uart, buf, len);
}

int bsl_rs232_handle_read_byte(bsl_rs232_handle_t self, char *out)
{
    if (self == 0 || self->ready == 0U) {
        return 0;
    }
    return bsl_uart_read_byte(&s_port.uart, out);
}

/* HDSEL 内部回环。要点：
 * 1. 先把 RXNEIE / TXEIE 关掉，否则 ISR 会把回环字节搬进 RX 环，本函数
 *    再轮询 DR 就只能读到 0；测完按原值恢复 CR1。
 * 2. HDSEL 只动 CR3 的 HDSEL 位，TX/RX 引脚复用不变，测完清位即可。
 * 3. 收字节前先把 SR/DR 读一遍，清掉上一次自检或外部噪声留下的残留。 */
int bsl_rs232_handle_self_test(bsl_rs232_handle_t self)
{
    static const char pattern[] = "RS232";
    const unsigned plen = (unsigned)(sizeof pattern - 1U);
    USART_TypeDef *regs;
    uint32_t cr1_saved;
    unsigned i;
    int ok = 1;

    if (self == 0 || self->ready == 0U) {
        return (int)BSL_ERR_RS232_NOT_READY;
    }
    regs = s_port.hw.regs;
    if (regs == 0) {
        return (int)BSL_ERR_RS232_NOT_READY;
    }

    cr1_saved = regs->CR1;
    regs->CR1 = (cr1_saved & ~(USART_CR1_RXNEIE | USART_CR1_TXEIE)) |
                USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    regs->CR3 |= USART_CR3_HDSEL;
    (void)regs->SR;
    (void)regs->DR;

    for (i = 0U; i < plen; i++) {
        uint32_t guard = RS232_ECHO_GUARD;

        while ((regs->SR & USART_SR_TXE) == 0U) {
            if (guard-- == 0U) {
                ok = 0;
                break;
            }
        }
        if (ok == 0) {
            break;
        }
        regs->DR = (uint16_t)(unsigned char)pattern[i];
    }

    for (i = 0U; ok != 0 && i < plen; i++) {
        uint32_t guard = RS232_ECHO_GUARD;

        while ((regs->SR & USART_SR_RXNE) == 0U) {
            if (guard-- == 0U) {
                ok = 0;
                break;
            }
        }
        if (ok == 0) {
            break;
        }
        if ((char)(regs->DR & 0xFFU) != pattern[i]) {
            ok = 0;
        }
    }

    /* 把可能多出来的回环字节吃掉，免得下一次真实收包读到测试残留。 */
    regs->CR3 &= ~USART_CR3_HDSEL;
    while ((regs->SR & USART_SR_RXNE) != 0U) {
        (void)regs->DR;
    }
    regs->CR1 = cr1_saved;

    if (ok == 0) {
        g_bsl_last_error = BSL_ERR_RS232_ECHO;
        return (int)BSL_ERR_RS232_ECHO;
    }
    return (int)BSL_OK;
}

uint32_t bsl_rs232_rx_dropped(bsl_rs232_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return bsl_uart_rx_dropped(&s_port.uart);
}

uint32_t bsl_rs232_rx_errors(bsl_rs232_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return bsl_uart_rx_errors(&s_port.uart);
}

uint32_t bsl_rs232_tx_dropped(bsl_rs232_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return bsl_uart_tx_dropped(&s_port.uart);
}
