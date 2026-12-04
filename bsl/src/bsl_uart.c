/* UART 通道驱动：bsl_uart.c
 * 两路串口原先各自实现一份 putc / rx_push / IRQ / read_byte：同一段
 * "读 SR、判 RXNE/ORE、压环" 抄了两遍。抄错一份的症状是"一个口能用，
 * 另一个口丢首字节或把错误帧当数据"，而两份代码逐行看又都对。
 * 本文件是唯一一份寄存器动作，实例差异（端口/引脚/复用/时钟域）全在
 * bsl_uart_hw_t 里。
 */

#include "bsl_uart.h"

#include "bsl_err.h"
#include "bsl_gpio.h"

_Static_assert((BSL_UART_RX_RING_SIZE & (BSL_UART_RX_RING_SIZE - 1U)) == 0U,
               "UART RX ring size must be a power of two");
_Static_assert((BSL_UART_TX_RING_SIZE & (BSL_UART_TX_RING_SIZE - 1U)) == 0U,
               "UART TX ring size must be a power of two");

#define TX_MASK (BSL_UART_TX_RING_SIZE - 1U)

/* bsl 只依赖 hal，用不了 osl 的临界区；这里直接操作 PRIMASK。
 * 关中断只包"挪下标 + 拷字节"，不包任何等待，所以不会丢 tick。 */
static uint32_t tx_lock(void)
{
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    return primask;
}

static void tx_unlock(uint32_t primask)
{
    if (primask == 0U) {
        __enable_irq();
    }
}

/* 忙等一个字节出去。只给 poll 直写与 flush 用 —— 它们已经决定放弃
 * "不阻塞"的代价，换取"按顺序、确定发生"。
 * 1 = 已写进 DR，0 = 等到上限 TXE 仍为 0（引脚短接 / 时钟没配）。
 * 返回值必须往上传：`fml_log_dump_ring()` 靠它判断"这段到底出去没有"，
 * 吞掉就变成静默半写——环被扣掉，线上却没有字节。 */
static int poll_byte(bsl_uart_t *u, char c)
{
    uint32_t guard = BSL_UART_TXE_GUARD;

    while ((u->hw->regs->SR & USART_SR_TXE) == 0U) {
        if (guard-- == 0U) {
            return 0;
        }
    }
    u->hw->regs->DR = (uint16_t)(unsigned char)c;
    return 1;
}

/* 把一段字节放进 TX 环，返回入环的字节数。
 *
 * 正常路径不阻塞：环里有空位就在锁里拷完，写者从不忙等。
 * 只有环满（一次写超过 256 B，比如 `ls /dev` 整块回显）才退化成
 * "自己忙等发一个字节再继续"——忙等期间中断是开的，所以不丢 tick，
 * 也不会有第二个写者插进来（tail 只在锁内推进）。
 * 上限 BSL_UART_TXE_GUARD/16 轮约为数百毫秒：TX 引脚被短接或时钟没配时
 * 不会永久卡死，剩下的一半以上按 tx_dropped 记账。 */
static unsigned tx_push(bsl_uart_t *u, const char *buf, unsigned len)
{
    unsigned off = 0U;
    uint32_t guard = BSL_UART_TXE_GUARD / 16U;

    while (off < len) {
        unsigned n = 0U;
        uint32_t primask = tx_lock();

        while (off + n < len) {
            uint32_t next = (u->tx_head + 1U) & TX_MASK;

            if (next == u->tx_tail) {
                break;
            }
            u->tx[u->tx_head & TX_MASK] = buf[off + n];
            u->tx_head = next;
            n++;
        }
        if (n != 0U) {
            /* 有货就开 TXEIE：TXE 为 1 时该使能位会立刻触发中断。 */
            u->hw->regs->CR1 |= USART_CR1_TXEIE;
            tx_unlock(primask);
            off += n;
            continue;
        }

        /* 环满：借出最老的一个字节，在关中断状态下自己发出去再回锁里拷。
         * 先清 TXEIE 独占 DR（否则中断同时写 DR 会丢字节）；关中断只持续
         * 一个字节的时间（115200 下约 87 µs，短于 1 ms tick），不丢 tick。
         * 这一段是唯一会阻塞调用方的地方，只在单次写入超过 256 B 时发生。 */
        if (u->tx_head == u->tx_tail) {
            tx_unlock(primask);
            break;
        }
        u->hw->regs->CR1 &= ~USART_CR1_TXEIE;
        if (poll_byte(u, u->tx[u->tx_tail & TX_MASK]) == 0) {
            /* 一个字节都出不去：剩下的按丢弃记账，别让调用方以为写成了。 */
            u->tx_dropped += (len - off);
            tx_unlock(primask);
            break;
        }
        u->tx_tail = (u->tx_tail + 1U) & TX_MASK;
        tx_unlock(primask);
        if (guard-- == 0U) {
            u->tx_dropped += (len - off);
            break;
        }
    }
    return off;
}

void bsl_uart_bind(bsl_uart_t *u, const bsl_uart_hw_t *hw)
{
    u->hw = hw;
    u->head = 0U;
    u->tail = 0U;
    u->dropped = 0U;
    u->errors = 0U;
    u->tx_head = 0U;
    u->tx_tail = 0U;
    u->tx_dropped = 0U;
    u->ready = 0U;
}

int bsl_uart_open(bsl_uart_t *u, uint32_t baud)
{
    const bsl_uart_hw_t *hw;
    uint32_t pclk;
    uint32_t brr;
    uint16_t pins;

    if (u == NULL || u->hw == NULL) {
        return BSL_ERR_INVAL;
    }
    hw = u->hw;
    if (hw->regs == NULL || hw->port == NULL || baud == 0U ||
        hw->tx_pin > 15U || hw->rx_pin > 15U) {
        return BSL_ERR_INVAL;
    }

    u->ready = 0U;
    bsl_gpio_clock_enable(hw->port);
    pins = (uint16_t)((1UL << hw->tx_pin) | (1UL << hw->rx_pin));
    /* RX 上拉：外接线悬空时不做上拉，一个噪声就能凑出一帧假数据。 */
    bsl_gpio_alternate(hw->port, pins, hw->alternate, GPIO_PULLUP,
                       GPIO_SPEED_FREQ_VERY_HIGH);

    pclk = (hw->apb1 != 0U) ? HAL_RCC_GetPCLK1Freq() : HAL_RCC_GetPCLK2Freq();
    /* pclk 为 0 说明时钟还没配好，BRR 会算成 0：串口"初始化成功"却一个
     * 字节都发不出去。必须显式失败，不能带着 0 分频继续跑。 */
    if (pclk == 0U) {
        return BSL_ERR_INVAL;
    }
    brr = (pclk + (baud / 2U)) / baud;
    hw->regs->CR1 = 0U;
    hw->regs->CR2 = 0U;
    hw->regs->CR3 = 0U;
    hw->regs->BRR = brr;
    hw->regs->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE |
                    USART_CR1_UE;

    /*
     * 先置 ready 再开 NVIC：否则 NVIC 已使能、ISR 已进来时 ready 还是 0，
     * 中断直接返回不读 DR，RXNE 保持高但边沿不会再触发，第一个字节就丢了。
     */
    u->ready = 1U;

    /* 先清掉上电/复位残留的 RXNE/ORE，再开 NVIC；否则第一个中断可能没有数据。 */
    (void)hw->regs->SR;
    (void)hw->regs->DR;
    HAL_NVIC_ClearPendingIRQ(hw->irqn);
    HAL_NVIC_SetPriority(hw->irqn, hw->irq_priority, 0U);
    HAL_NVIC_EnableIRQ(hw->irqn);
    return BSL_OK;
}

void bsl_uart_irq(bsl_uart_t *u)
{
    const bsl_uart_hw_t *hw;
    uint32_t sr;
    uint32_t dr;
    uint32_t next;

    if (u == NULL || u->hw == NULL || u->ready == 0U) {
        return;
    }
    hw = u->hw;
    sr = hw->regs->SR;

    /* 发送：TXE 且有货就送下一个；环空就关掉 TXEIE，否则 TXE 为 1 会让
     * 这个中断一直挂着重进，把 CPU 全吃掉。 */
    if ((sr & USART_SR_TXE) != 0U) {
        if (u->tx_tail == u->tx_head) {
            hw->regs->CR1 &= ~USART_CR1_TXEIE;
        } else {
            hw->regs->DR = (uint16_t)(unsigned char)u->tx[u->tx_tail & TX_MASK];
            u->tx_tail = (u->tx_tail + 1U) & TX_MASK;
        }
        /* 重读 SR：写 DR 后 TXE 会短暂落下，不能拿旧值去判 RXNE。 */
        sr = hw->regs->SR;
    }

    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE | USART_SR_FE |
               USART_SR_PE)) == 0U) {
        return;
    }

    /* 读 SR 后再读 DR 清 RXNE / ORE；错误帧只计数、不压入缓冲。 */
    dr = hw->regs->DR;
    if ((sr & (USART_SR_ORE | USART_SR_NE | USART_SR_FE | USART_SR_PE)) != 0U) {
        u->errors++;
        return;
    }
    if ((sr & USART_SR_RXNE) == 0U) {
        return;
    }

    next = (u->head + 1U) & (BSL_UART_RX_RING_SIZE - 1U);
    if (next == (u->tail & (BSL_UART_RX_RING_SIZE - 1U))) {
        u->dropped++;
        return;
    }
    u->ring[u->head & (BSL_UART_RX_RING_SIZE - 1U)] = (char)(dr & 0xFFU);
    u->head = next;
}

void bsl_uart_puts(bsl_uart_t *u, const char *s)
{
    unsigned len = 0U;

    if (u == NULL || u->hw == NULL || u->ready == 0U || s == NULL) {
        return;
    }
    while (s[len] != '\0') {
        len++;
    }
    (void)tx_push(u, s, len);
}

int bsl_uart_write_bytes(bsl_uart_t *u, const char *buf, int len)
{
    if (u == NULL || u->hw == NULL || u->ready == 0U || buf == NULL || len <= 0) {
        return 0;
    }
    /* 返回 len 表示"已交给驱动"，不代表已在线上；环满的丢弃量看 tx_dropped。
     * 这样调用方（hal_log / newlib 出口）不必为一次拥塞报错。 */
    (void)tx_push(u, buf, (unsigned)len);
    return len;
}

void bsl_uart_tx_flush(bsl_uart_t *u)
{
    uint32_t primask;

    if (u == NULL || u->hw == NULL || u->ready == 0U) {
        return;
    }
    for (;;) {
        char c;

        primask = tx_lock();
        /* 独占发送：先关 TXEIE，再在关中断状态下逐字节忙等，
         * 否则中断会同时写 DR，把字节盖掉。 */
        u->hw->regs->CR1 &= ~USART_CR1_TXEIE;
        if (u->tx_tail == u->tx_head) {
            tx_unlock(primask);
            return;
        }
        c = u->tx[u->tx_tail & TX_MASK];
        if (poll_byte(u, c) == 0) {
            /* 发不出去就不许推进 tail：否则这个字节被扣掉、线上却没有。 */
            tx_unlock(primask);
            return;
        }
        u->tx_tail = (u->tx_tail + 1U) & TX_MASK;
        tx_unlock(primask);
    }
}

int bsl_uart_write_poll(bsl_uart_t *u, const char *buf, int len)
{
    int i;
    uint32_t primask;

    if (u == NULL || u->hw == NULL || u->ready == 0U || buf == NULL || len <= 0) {
        return 0;
    }
    /* raw 出口要"按调用顺序完整出现在线上"，所以整段在关中断状态下忙等：
     * 一旦开中断，TXE 中断就会插进来写 DR，把这几个字节顶掉。
     * 代价是这段时间不响应中断——AT 应答只有几字节（<0.5 ms），
     * panic 倒环最多 256 B（约 22 ms，此时本来就该死等）。 */
    primask = tx_lock();
    u->hw->regs->CR1 &= ~USART_CR1_TXEIE;
    for (i = 0; i < len; i++) {
        if (poll_byte(u, buf[i]) == 0) {
            break;
        }
    }
    tx_unlock(primask);
    /* 返回真正写进 DR 的字节数：中途卡死时是前缀长度，调用方据此回滚，
     * 不再把"半写"当成"全写"。 */
    return i;
}

int bsl_uart_read_byte(bsl_uart_t *u, char *out)
{
    if (u == NULL || out == NULL || u->ready == 0U || u->tail == u->head) {
        return 0;
    }
    *out = u->ring[u->tail & (BSL_UART_RX_RING_SIZE - 1U)];
    u->tail = (u->tail + 1U) & (BSL_UART_RX_RING_SIZE - 1U);
    return 1;
}

uint32_t bsl_uart_rx_dropped(const bsl_uart_t *u)
{
    return (u == NULL) ? 0U : u->dropped;
}

uint32_t bsl_uart_rx_errors(const bsl_uart_t *u)
{
    return (u == NULL) ? 0U : u->errors;
}

uint32_t bsl_uart_tx_dropped(const bsl_uart_t *u)
{
    return (u == NULL) ? 0U : u->tx_dropped;
}
