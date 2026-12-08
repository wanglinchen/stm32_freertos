/* 片内 bxCAN（CAN1）控制器总线驱动：bsl_can.c
 * 目标板：野火 F429 挑战者 V2，CAN1_RX = PB8、CAN1_TX = PB9（AF9），引脚与位速率
 * 全部来自 DTB，本文件不写引脚常量、也不写死 APB1 频率。
 *
 * 只用 CMSIS 的 CAN_TypeDef 直接操作寄存器，不走 HAL_CAN：本工程对 CAN 的需求就是
 * "初始化 / 改位速率 / 发一帧 / 收一帧 / 进出自检回环"，HAL 的句柄、状态机和中断回调
 * 在这五件事上只增加一层没有消费者的中间态。
 */

#include "bsl_can.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "bsl_i2c.h" /* 复用 DWT 忙等延时 */
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define CAN_NODE_COMPATIBLE "brd,bxcan"
#define CAN_DEFAULT_BITRATE 500000U
#define CAN_TIMEOUT_US 2000U

struct bsl_can_dev {
    CAN_TypeDef *regs;
    uint32_t bitrate;
    uint8_t loopback;
    uint8_t ready;
    uint8_t index;
};

static struct bsl_can_dev s_can_devs[BSL_CAN_MAX_INSTANCES];

static bsl_err_t can_parse_gpio(bsl_fdt_node_t node, const char *prop,
                                GPIO_TypeDef **port, uint16_t *pin)
{
    uint32_t cells[3];
    bsl_fdt_node_t port_node;
    uint32_t base = 0U;

    if (bsl_fdt_prop_cells(node, prop, cells, 3U) != 3U) {
        g_bsl_last_error = BSL_ERR_CAN_GPIO;
        return BSL_ERR_CAN_GPIO;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0 ||
        cells[1] > 15U) {
        g_bsl_last_error = BSL_ERR_CAN_GPIO;
        return BSL_ERR_CAN_GPIO;
    }
    *port = bsl_gpio_port_from_base(base);
    if (*port == NULL) {
        g_bsl_last_error = BSL_ERR_CAN_GPIO;
        return BSL_ERR_CAN_GPIO;
    }
    *pin = (uint16_t)(1U << cells[1]);
    return BSL_OK;
}

static int can_wait_inak(struct bsl_can_dev *d, int want_set)
{
    uint32_t elapsed = 0U;

    while (elapsed < CAN_TIMEOUT_US) {
        int is_set = ((d->regs->MSR & CAN_MSR_INAK) != 0U) ? 1 : 0;

        if (is_set == want_set) {
            return 0;
        }
        bsl_i2c_delay_us(1U);
        elapsed++;
    }
    return -1;
}

static bsl_err_t can_enter_init(struct bsl_can_dev *d)
{
    d->regs->MCR |= CAN_MCR_INRQ;
    if (can_wait_inak(d, 1) != 0) {
        g_bsl_last_error = BSL_ERR_CAN_TIMEOUT;
        return BSL_ERR_CAN_TIMEOUT;
    }
    return BSL_OK;
}

static bsl_err_t can_leave_init(struct bsl_can_dev *d)
{
    d->regs->MCR &= ~CAN_MCR_INRQ;
    if (can_wait_inak(d, 0) != 0) {
        g_bsl_last_error = BSL_ERR_CAN_TIMEOUT;
        return BSL_ERR_CAN_TIMEOUT;
    }
    return BSL_OK;
}

/* 位定时：tq 是"一个位时间里有多少个时间量子"，**含同步段那 1 tq**。
 * 采样点放在 4 tq 之前（1+TS1 落在 80% 左右）。不整除就换下一个候选——
 * 硬凑小数分频会让实际波特率静默偏移，那是最难查的错。
 * 表里 21 排第一是因为 PCLK1 = 42 MHz（HSE 25 → 168 MHz → APB1 /4）时，
 * 125k/250k/500k/1M 四档全靠它整除：42/21、42/10.5、42/5.25、42/2.625。
 * 曾经的错：把 tq 当"不含同步段"，12 tq 实际算出 13 段 → 500k 变 461.5k。 */
static bsl_err_t can_program_bitrate(struct bsl_can_dev *d, uint32_t bitrate)
{
    static const uint8_t tq_table[] = {21U, 20U, 18U, 16U, 15U, 14U, 12U, 10U, 8U};
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
    unsigned i;

    if (bitrate == 0U) {
        return BSL_ERR_INVAL;
    }
    for (i = 0U; i < (unsigned)(sizeof tq_table); i++) {
        uint32_t tq = tq_table[i];
        uint32_t prescaler = pclk1 / (bitrate * tq);
        uint32_t ts2 = 4U;
        uint32_t ts1 = tq - ts2 - 1U; /* 减去同步段 */
        uint32_t btr;

        if (pclk1 % (bitrate * tq) != 0U) {
            continue;
        }
        if (prescaler == 0U || prescaler > 1024U) {
            continue;
        }
        if (ts1 < 2U || ts1 > 16U || ts2 < 2U || ts2 > 8U) {
            continue;
        }
        btr = ((prescaler - 1U) & 0x3FFU) |
              (((ts1 - 1U) & 0x0FU) << 16) |
              (((ts2 - 1U) & 0x07U) << 20);
        if (d->loopback != 0U) {
            btr |= CAN_BTR_LBKM;
        }
        d->regs->BTR = btr;
        d->bitrate = bitrate;
        return BSL_OK;
    }
    g_bsl_last_error = BSL_ERR_CAN_BITRATE;
    return BSL_ERR_CAN_BITRATE;
}

/* 过滤器全通过：CAN 应用层在本工程还不存在，先别假装知道要收哪些 ID。
 * 32 位掩码模式、掩码全 0、挂 FIFO0、bank0 使能。 */
static void can_setup_filters(struct bsl_can_dev *d)
{
    d->regs->FMR |= CAN_FMR_FINIT;
    d->regs->FM1R &= ~1U;      /* bank0：掩码模式 */
    d->regs->FS1R |= 1U;       /* bank0：32 位 */
    d->regs->FFA1R &= ~1U;     /* bank0 → FIFO0 */
    d->regs->sFilterRegister[0].FR1 = 0U;
    d->regs->sFilterRegister[0].FR2 = 0U;
    d->regs->FA1R |= 1U;       /* 使能 bank0 */
    d->regs->FMR &= ~CAN_FMR_FINIT;
}

/* DTS 的 status 只有 "okay" 才算在位（不写按在位）。CAN 与 RS-485 争同一对
 * PB8/PB9 网络，谁在位由 DTS 说了算，不靠两个驱动谁先 init。 */
static int can_node_status_okay(bsl_fdt_node_t node)
{
    static const char okay[] = "okay";
    const char *st = bsl_fdt_prop_string(node, "status");
    unsigned i = 0U;

    if (st == NULL) {
        return 1;
    }
    while (okay[i] != '\0' && st[i] == okay[i]) {
        i++;
    }
    return (okay[i] == '\0' && st[i] == '\0') ? 1 : 0;
}

static bsl_err_t can_dev_init(struct bsl_can_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t base = 0U;
    uint32_t bitrate = CAN_DEFAULT_BITRATE;
    GPIO_TypeDef *rx_port = NULL;
    GPIO_TypeDef *tx_port = NULL;
    uint16_t rx_pin = 0U;
    uint16_t tx_pin = 0U;
    GPIO_InitTypeDef gpio;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    node = bsl_fdt_find(CAN_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == NULL || bsl_fdt_prop_u32(node, "reg", &base) == 0) {
        g_bsl_last_error = BSL_ERR_CAN_NODE;
        return BSL_ERR_CAN_NODE;
    }
    /* status != "okay" 表示本板这一路不归 CAN 用（PB8 被 RS-485 的 /RE+DE
     * 占用，J40 跳帽也只在两者之间选一个）。此时一个脚都不许碰，否则
     * 后初始化的那个会把前一个的复用顶掉，症状是"两路都配成功、都不通"。 */
    if (can_node_status_okay(node) == 0) {
        g_bsl_last_error = BSL_ERR_CAN_NODE;
        return BSL_ERR_CAN_NODE;
    }
    if (bsl_fdt_prop_u32(node, "bitrate", &bitrate) == 0 || bitrate == 0U) {
        bitrate = CAN_DEFAULT_BITRATE;
    }
    rc = can_parse_gpio(node, "rx-gpios", &rx_port, &rx_pin);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = can_parse_gpio(node, "tx-gpios", &tx_port, &tx_pin);
    if (rc != BSL_OK) {
        return rc;
    }

    d->regs = (CAN_TypeDef *)base;
    if (d->index == 0U) {
        __HAL_RCC_CAN1_CLK_ENABLE();
    } else {
        __HAL_RCC_CAN2_CLK_ENABLE();
    }

    gpio.Pin = rx_pin;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF9_CAN1;
    HAL_GPIO_Init(rx_port, &gpio);
    gpio.Pin = tx_pin;
    HAL_GPIO_Init(tx_port, &gpio);

    /* 醒来 → 进初始化 → 位定时 → 过滤器 → 出初始化。顺序反了就会在 INAK 上死等。 */
    d->regs->MCR &= ~CAN_MCR_SLEEP;
    rc = can_enter_init(d);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = can_program_bitrate(d, bitrate);
    if (rc != BSL_OK) {
        return rc;
    }
    can_setup_filters(d);
    rc = can_leave_init(d);
    if (rc != BSL_OK) {
        return rc;
    }
    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_err_t bsl_can_handle_init(bsl_can_handle_t self)
{
    if (self == 0) {
        return BSL_ERR_INVAL;
    }
    return can_dev_init((struct bsl_can_dev *)self);
}

bsl_err_t bsl_can_handle_set_loopback(bsl_can_handle_t self, int enable)
{
    struct bsl_can_dev *d = self;
    uint32_t bitrate;
    bsl_err_t rc;

    if (d == 0 || d->regs == 0) {
        return BSL_ERR_CAN_NOT_READY;
    }
    if (((d->loopback != 0U) ? 1 : 0) == ((enable != 0) ? 1 : 0)) {
        return BSL_OK;
    }
    d->loopback = (uint8_t)((enable != 0) ? 1U : 0U);
    bitrate = d->bitrate;
    rc = can_enter_init(d);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = can_program_bitrate(d, bitrate); /* LBKM 只在 BTR 里，必须重写一遍 */
    if (rc != BSL_OK) {
        return rc;
    }
    return can_leave_init(d);
}

bsl_err_t bsl_can_handle_send(bsl_can_handle_t self, const bsl_can_frame_t *f)
{
    struct bsl_can_dev *d = self;
    uint32_t mailbox;
    uint32_t elapsed;

    if (d == 0 || d->regs == 0 || f == 0 || f->dlc > 8U || f->id > 0x7FFU) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_CAN_NOT_READY;
    }
    /* 找空邮箱：TSR 的 TME0..2 各对应一个发送邮箱。三个都满说明控制器的发送
     * 队列已经堵住，此时阻塞等待没有意义，直接报错让上层决定丢帧还是等。 */
    mailbox = 0xFFFFFFFFU;
    if ((d->regs->TSR & CAN_TSR_TME0) != 0U) {
        mailbox = 0U;
    } else if ((d->regs->TSR & CAN_TSR_TME1) != 0U) {
        mailbox = 1U;
    } else if ((d->regs->TSR & CAN_TSR_TME2) != 0U) {
        mailbox = 2U;
    }
    if (mailbox == 0xFFFFFFFFU) {
        g_bsl_last_error = BSL_ERR_CAN_BUSY;
        return BSL_ERR_CAN_BUSY;
    }

    d->regs->sTxMailBox[mailbox].TDTR = (uint32_t)f->dlc;
    d->regs->sTxMailBox[mailbox].TDLR =
        ((uint32_t)f->data[0]) |
        ((uint32_t)f->data[1] << 8) |
        ((uint32_t)f->data[2] << 16) |
        ((uint32_t)f->data[3] << 24);
    d->regs->sTxMailBox[mailbox].TDHR =
        ((uint32_t)f->data[4]) |
        ((uint32_t)f->data[5] << 8) |
        ((uint32_t)f->data[6] << 16) |
        ((uint32_t)f->data[7] << 24);
    d->regs->sTxMailBox[mailbox].TIR =
        ((f->id & 0x7FFU) << 21) | CAN_TI0R_TXRQ;

    elapsed = 0U;
    while (elapsed < CAN_TIMEOUT_US) {
        if ((d->regs->TSR & (CAN_TSR_RQCP0 << (mailbox * 8U))) != 0U) {
            /* 写 1 清标志（RQCP 是 rc_w1 位），否则下一次发送看到的是旧状态。 */
            d->regs->TSR = (CAN_TSR_RQCP0 << (mailbox * 8U));
            return BSL_OK;
        }
        bsl_i2c_delay_us(1U);
        elapsed++;
    }
    g_bsl_last_error = BSL_ERR_CAN_TIMEOUT;
    return BSL_ERR_CAN_TIMEOUT;
}

bsl_err_t bsl_can_handle_recv(bsl_can_handle_t self, bsl_can_frame_t *f)
{
    struct bsl_can_dev *d = self;
    uint32_t rir;
    uint32_t rdlr;
    uint32_t rdhr;
    unsigned i;

    if (d == 0 || d->regs == 0 || f == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_CAN_NOT_READY;
    }
    if ((d->regs->RF0R & CAN_RF0R_FMP0) == 0U) {
        return BSL_ERR_CAN_EMPTY;
    }
    rir = d->regs->sFIFOMailBox[0].RIR;
    f->id = (rir >> 21) & 0x7FFU;
    f->dlc = (uint8_t)(d->regs->sFIFOMailBox[0].RDTR & 0x0FU);
    if (f->dlc > 8U) {
        f->dlc = 8U;
    }
    rdlr = d->regs->sFIFOMailBox[0].RDLR;
    rdhr = d->regs->sFIFOMailBox[0].RDHR;
    for (i = 0U; i < 4U; i++) {
        f->data[i] = (uint8_t)((rdlr >> (i * 8U)) & 0xFFU);
        f->data[i + 4U] = (uint8_t)((rdhr >> (i * 8U)) & 0xFFU);
    }
    d->regs->RF0R |= CAN_RF0R_RFOM0; /* 释放输出邮箱，否则 FMP0 永远不清 */
    return BSL_OK;
}

uint32_t bsl_can_handle_bitrate(bsl_can_handle_t self)
{
    struct bsl_can_dev *d = self;

    return (d != 0) ? d->bitrate : 0U;
}

int bsl_can_handle_is_loopback(bsl_can_handle_t self)
{
    struct bsl_can_dev *d = self;

    return (d != 0 && d->loopback != 0U) ? 1 : 0;
}

/* MSR 的 RX 位是 CAN1_RX 引脚电平的实时镜像：1 = 隐性（总线空闲），0 = 显性。
 * 退出初始化必须先在 RX 上收到 11 个连续隐性位，所以这根线被外部拉住时，
 * INAK 永远不落——本板 PB8 与 RS-485 的 RE 共网、常态被下拉，就是这种情况。 */
int bsl_can_handle_rx_dominant(bsl_can_handle_t self)
{
    struct bsl_can_dev *d = self;

    if (d == 0 || d->regs == 0) {
        return 0;
    }
    return ((d->regs->MSR & CAN_MSR_RX) != 0U) ? 0 : 1;
}

static bsl_node_t s_bsl_can_node = {
    "can",
    &s_can_devs[0],
    0,
};

void bsl_can_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_can_node);
}

static void __attribute__((constructor)) bsl_can_register_node_ctor(void)
{
    bsl_can_register_node();
}

bsl_can_handle_t bsl_can_open(unsigned index)
{
    if (index >= BSL_CAN_MAX_INSTANCES) {
        return 0;
    }
    s_can_devs[index].index = (uint8_t)index;
    bsl_can_register_node();
    return &s_can_devs[index];
}
