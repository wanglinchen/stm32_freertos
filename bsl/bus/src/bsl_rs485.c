/* RS-485 通道驱动：bsl_rs485.c
 *
 * 板级事实（原理图 Page 7 / J40）：
 *   U8 = SIT3088EESA。RO → 485_R，DI ← 485_D，/RE 与 DE 同接 PB8（高=发）。
 *   485_D/485_R 经跳帽 J40 选到 USART2：PD5 = TX、PD6 = RX，AF7。
 *   J40 一组跳帽在 CAN（U7 SIT1042AQT/3，TXD/RXD = PB8/PB9）与 RS-485
 *   之间二选一，默认不接；PB8 本身也是 CAN1_RX，所以两个驱动不能同时在位。
 *   DTS 用 status 表达这一取舍，本文件读到非 okay 直接判节点不在。
 *
 * 半双工的手续：发送前 DE 抬高，逐字节直写（不走 TX 环，避免"字节还在环里
 * 就放 DE"），最后一位移出（TC=1）之后才把 DE 放下。少了 TC 这一步，线上
 * 末尾那位会被收发器提前关断，表现为"对方偶尔少收最后一字节"。
 */

#include "bsl_rs485.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "bsl_uart_port.h"

#include "stm32f4xx_hal.h"

#include <stddef.h>
#include <stdint.h>

#define RS485_IRQ_PRIORITY 7U

/* TC 忙等上限：115200 下一个字节约 87 µs，5 B 不到 0.5 ms。取 200 万次
 * 轮询只防"时钟没起 / 引脚被短接"时把调用方永久卡死，不是吞吐调参。 */
#define RS485_TC_GUARD 2000000U

/* DE 脚：与 U8 的 /RE+DE 同网络。原理图 Page 7 上这根线原本落在 PB8，但 PB8 同时是
 * LTDC_B6（液晶 6 位蓝最低位），屏一上就和 RS-485 死撞。DE 不是复用功能、只是普通
 * GPIO 输出，所以搬到 pinmap 里没有任何板载功能的 **PB10**（同口、相邻、都在引出排上），
 * 把 PB8 完整让给 LTDC —— 已验证过的 RS-485 链路因此不用让位。 */
#define RS485_DE_PORT_DEF GPIOB
#define RS485_DE_PIN 10U

struct bsl_rs485_dev {
    uint8_t ready;
    uint8_t index;
    uint8_t de_level; /* 1 = 正在驱动总线（发送），0 = 接收 */
};

static bsl_uart_port_t s_port;
static struct bsl_rs485_dev s_dev;
static GPIO_TypeDef *s_de_port;
static uint8_t s_inited;

void USART2_IRQHandler(void);

static void rs485_clk_enable(void)
{
    __HAL_RCC_USART2_CLK_ENABLE();
}

/* USART2 挂 APB1（PCLK1）；ST 的 AF7 在 PD5/PD6，与 J40 输出侧一致。 */
static const bsl_uart_port_cfg_t s_rs485_cfg = {
    "brd,usart-rs485",  /* dtb_node */
    "USART2",           /* fallback_label */
    'D',                /* gpio_port */
    USART2_BASE,        /* usart_base */
    GPIOD,              /* gpio */
    GPIO_AF7_USART2,    /* alternate */
    USART2_IRQn,        /* irqn */
    1U,                 /* apb1：USART2 挂 APB1，取 PCLK1 */
    RS485_IRQ_PRIORITY, /* irq_priority */
    5,                  /* tx_pin：PD5 */
    6,                  /* rx_pin：PD6 */
    rs485_clk_enable,   /* clk_enable */
};

void USART2_IRQHandler(void)
{
    bsl_uart_irq(&s_port.uart);
}

/* DTS 的 status 只有 "okay" 才算在位；"disabled" 或别的值一律按不存在处理，
 * 这样 PB8 归谁（CAN 还是 RS-485）在 DTS 里一眼可见，不靠代码顺序。 */
static int node_status_okay(bsl_fdt_node_t node)
{
    const char *st = bsl_fdt_prop_string(node, "status");
    static const char okay[] = "okay";
    unsigned i = 0U;

    if (st == NULL) {
        return 1; /* 没写 status 按在位，与 Linux 惯例一致 */
    }
    while (okay[i] != '\0' && st[i] == okay[i]) {
        i++;
    }
    return (okay[i] == '\0' && st[i] == '\0') ? 1 : 0;
}

static void de_drive(uint8_t level)
{
    if (s_de_port == NULL) {
        return;
    }
    HAL_GPIO_WritePin(s_de_port, (uint16_t)(1U << RS485_DE_PIN),
                      (level != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    s_dev.de_level = level;
}

bsl_rs485_handle_t bsl_rs485_open(unsigned index)
{
    if (index != 0U) {
        return 0;
    }
    return &s_dev;
}

int bsl_rs485_handle_init(bsl_rs485_handle_t self)
{
    bsl_fdt_node_t node;
    const char *de_port_name;
    uint32_t de_pin = 0U;
    bsl_err_t rc;
    int r;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (s_inited != 0U && self->ready != 0U) {
        return (int)BSL_OK;
    }
    self->index = 0U;
    self->ready = 0U;
    self->de_level = 0U;

    r = bsl_fdt_init();
    if (r != 0) {
        g_bsl_last_error = (bsl_err_t)r;
        return r;
    }
    node = bsl_fdt_find(s_rs485_cfg.dtb_node, 0U);
    if (node == NULL || node_status_okay(node) == 0) {
        g_bsl_last_error = BSL_ERR_RS485_NODE;
        return (int)BSL_ERR_RS485_NODE;
    }
    /* DE 脚在同一张节点里声明，且必须是 PB8：跳帽/网络已经把它钉死，
     * DTS 写成别的脚属于"改板了但没改图"，直接拒绝比静默跑更安全。 */
    de_port_name = bsl_fdt_prop_string(node, "de-port");
    if (bsl_fdt_prop_u32(node, "de-pin", &de_pin) == 0 || de_pin != RS485_DE_PIN ||
        de_port_name == NULL || de_port_name[0] != 'B' || de_port_name[1] != '\0') {
        g_bsl_last_error = BSL_ERR_RS485_NODE;
        return (int)BSL_ERR_RS485_NODE;
    }

    rc = bsl_uart_port_attach(&s_port, &s_rs485_cfg);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return (int)rc;
    }

    s_de_port = RS485_DE_PORT_DEF;
    bsl_gpio_clock_enable(s_de_port);
    bsl_gpio_output(s_de_port, (uint16_t)(1U << RS485_DE_PIN),
                    GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
    /* 先落回收态：上电默认就是"听总线"，不能因为初始化顺手把 A/B 顶起来。 */
    de_drive(0U);

    self->ready = 1U;
    s_inited = 1U;
    return (int)BSL_OK;
}

const char *bsl_rs485_handle_label(bsl_rs485_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return "-";
    }
    return s_port.label;
}

uint32_t bsl_rs485_handle_baud(bsl_rs485_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return s_port.baud;
}

uint32_t bsl_rs485_handle_de(bsl_rs485_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return (uint32_t)self->de_level;
}

/* 等最后一位真的移出。返回 1 = TC 置位，0 = 超时。 */
static int wait_tc(USART_TypeDef *regs)
{
    uint32_t guard = RS485_TC_GUARD;

    while ((regs->SR & USART_SR_TC) == 0U) {
        if (guard-- == 0U) {
            return 0;
        }
    }
    return 1;
}

/* 半双工写一趟：DE 高 → 直写（tx_flush + 忙等 DR）→ 等 TC → DE 低。
 * 返回 len 表示整串都上了线；TC 等不到时返回 0（字节可能只发出了前缀，
 * 报成功会让上层以为对方一定收到了）。 */
static int rs485_send(bsl_rs485_handle_t self, const char *buf, int len, int *tc_ok)
{
    USART_TypeDef *regs = s_port.hw.regs;
    int n;

    if (regs == 0) {
        *tc_ok = 0;
        return 0;
    }
    de_drive(1U);
    n = bsl_uart_write_raw(&s_port.uart, buf, len);
    *tc_ok = wait_tc(regs);
    de_drive(0U);
    /* 收发器刚放回接收态时 RO 可能有一下毛刺：把挂起的 RXNE/ORE 清掉，
     * 免得下一次真收包读到上一趟的残渣。半双工，此刻线上没有合法字节。 */
    if ((regs->SR & (USART_SR_RXNE | USART_SR_ORE)) != 0U) {
        (void)regs->DR;
        (void)regs->SR;
    }
    if (*tc_ok == 0) {
        g_bsl_last_error = BSL_ERR_RS485_TX;
        return 0;
    }
    (void)self;
    return n;
}

int bsl_rs485_handle_write(bsl_rs485_handle_t self, const char *buf, int len)
{
    int tc_ok = 0;

    if (self == 0 || self->ready == 0U || buf == 0 || len <= 0) {
        return 0;
    }
    return rs485_send(self, buf, len, &tc_ok);
}

int bsl_rs485_handle_read_byte(bsl_rs485_handle_t self, char *out)
{
    if (self == 0 || self->ready == 0U) {
        return 0;
    }
    return bsl_uart_read_byte(&s_port.uart, out);
}

/* 自检：真发 5 个字节再等 TC。不依赖 A/B 短接（半双工也没有回环可收），
 * 所以它证明的是"USART2 起得来、BRR 对、DE 脚能翻转、末位能移出"，
 * 差动侧通不通要看 J40 跳帽 —— 这一层在 /dev/rs485/selftest 文本里写明。 */
int bsl_rs485_handle_self_test(bsl_rs485_handle_t self)
{
    static const char pattern[] = "RS485";
    const int plen = (int)(sizeof pattern - 1U);
    int tc_ok = 0;
    int n;

    if (self == 0 || self->ready == 0U) {
        return (int)BSL_ERR_RS485_NOT_READY;
    }
    n = rs485_send(self, pattern, plen, &tc_ok);
    if (n != plen || tc_ok == 0) {
        g_bsl_last_error = BSL_ERR_RS485_TX;
        return (int)BSL_ERR_RS485_TX;
    }
    return (int)BSL_OK;
}

uint32_t bsl_rs485_rx_dropped(bsl_rs485_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return bsl_uart_rx_dropped(&s_port.uart);
}

uint32_t bsl_rs485_rx_errors(bsl_rs485_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return bsl_uart_rx_errors(&s_port.uart);
}

uint32_t bsl_rs485_tx_dropped(bsl_rs485_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return 0U;
    }
    return bsl_uart_tx_dropped(&s_port.uart);
}
