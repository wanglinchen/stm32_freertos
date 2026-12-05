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

/* 定义在文件后半：改波特率要先排空 TX 环，顺序上必须是"先发完再换"。 */
static void tx_flush(bsl_uart_t *u);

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

/* 环里放不下时给 TXE 中断留出发字节的时间：开中断空转一小段（约 12 µs）。
 * 忙等期间中断是开的，tick 与 RX 都不会丢；不自己写 DR，是因为 raw 出口
 * （AT 应答、panic 倒环）也在写 DR，两边同时写会吞字节、线上直接错位。 */
#define TX_WAIT_SPINS 2048U

static void tx_wait_slot(void)
{
    volatile unsigned i;

    for (i = 0U; i < TX_WAIT_SPINS; i++) {
        __NOP();
    }
}

/* 把一段字节整段放进 TX 环，返回入环的字节数。
 *
 * 一次调用要么整段落环、要么一个字节都不落，绝不"先塞一半再等"：
 * 塞进去的那一半和后来的那一半之间会放开锁，另一个任务的行正好插进来，
 * 线上就成了两行咬在一起。上板实测（两任务各打 40 行、每行 96 B）：
 * 旧的"能塞多少塞多少"切出 38 段交错、只有 4 行完整。
 *
 * 空间不够就开中断等 TXE 中断把积压发掉（TXEIE 在，环非空，中断一直在跑），
 * 等够了再整段落环。一整环装不下超过 255 B 的段，超长段按环容量切块，
 * 块内仍是原子的。上限 BSL_UART_TXE_GUARD 轮约为数十毫秒：TX 引脚被短接
 * 或 TXEIE 被关时不会永久卡死，剩下的按 tx_dropped 记账，不假装写成了。 */
static unsigned tx_push(bsl_uart_t *u, const char *buf, unsigned len)
{
    unsigned off = 0U;
    uint32_t guard = BSL_UART_TXE_GUARD;

    while (off < len) {
        unsigned chunk = len - off;
        unsigned i;

        if (chunk > TX_MASK) {
            chunk = TX_MASK;
        }
        for (;;) {
            uint32_t primask = tx_lock();
            uint32_t used = (u->tx_head - u->tx_tail) & TX_MASK;

            if (TX_MASK - used >= chunk) {
                for (i = 0U; i < chunk; i++) {
                    u->tx[(u->tx_head + i) & TX_MASK] = buf[off + i];
                }
                u->tx_head = (u->tx_head + chunk) & TX_MASK;
                /* 有货就开 TXEIE：TXE 为 1 时该使能位会立刻触发中断。 */
                u->hw->regs->CR1 |= USART_CR1_TXEIE;
                tx_unlock(primask);
                break;
            }
            tx_unlock(primask);
            if (guard-- == 0U) {
                primask = tx_lock();
                u->tx_dropped += (len - off);
                tx_unlock(primask);
                return off;
            }
            tx_wait_slot();
        }
        off += chunk;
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

/* 等最后一个字节也移位出门（TC=1）。TXE 只表示"DR 还能再写"，此时那个
 * 字节还在移位寄存器里；这一脚没等就关 UE 换 BRR，线上会留下半帧。
 * 上限与 TXE 忙等同一个 guard：链路已经不动了就按超时放行，调用方仍会换
 * 波特率——卡在这里等于把一个诊断动作变成死机。 */
static void tx_wait_tc(bsl_uart_t *u)
{
    uint32_t guard = BSL_UART_TXE_GUARD;

    while ((u->hw->regs->SR & USART_SR_TC) == 0U) {
        if (guard-- == 0U) {
            return;
        }
    }
}

int bsl_uart_set_baud(bsl_uart_t *u, uint32_t baud)
{
    const bsl_uart_hw_t *hw;
    uint32_t pclk;
    uint32_t brr;
    uint32_t primask;
    uint32_t pending;

    if (u == NULL || u->hw == NULL || u->ready == 0U || baud == 0U) {
        return BSL_ERR_INVAL;
    }
    hw = u->hw;
    pclk = (hw->apb1 != 0U) ? HAL_RCC_GetPCLK1Freq() : HAL_RCC_GetPCLK2Freq();
    if (pclk == 0U) {
        return BSL_ERR_INVAL;
    }
    /* BRR 是 12.4 定点，整数商就是 16×USARTDIV：小于 16 表示要求的速度
     * 超过本时钟域的 pclk/16（45 MHz 下 4 Mbaud 就落到这里），写进去是
     * 0 分频，线上全乱；大于 0xFFFF 装不下，对应约 1.4 kbaud 以下。
     * 两种情况都显式拒绝，不"就近取一个能写的值"。 */
    brr = (pclk + (baud / 2U)) / baud;
    if (brr < 16U || brr > 0xFFFFU) {
        return BSL_ERR_INVAL;
    }

    /* 顺序不能反：环里已有的字节必须按旧速率出门，否则它们会带着新速率
     * 把线上打成乱码；最后一个字节的移位也要等完才关 UE。 */
    tx_flush(u);
    tx_wait_tc(u);

    primask = tx_lock();
    (void)hw->regs->SR;
    (void)hw->regs->DR; /* 清掉旧速率下挂着的 RXNE/ORE */
    /* 换速度期间没有发不出去的字节：环已在上面排空，残留按丢弃记账，
     * 不能留到新速率下当"还没发完的日志"——那只会变成一串乱码。 */
    pending = (u->tx_head - u->tx_tail) & TX_MASK;
    if (pending != 0U) {
        u->tx_dropped += pending;
        u->tx_head = u->tx_tail;
    }
    hw->regs->CR1 &= ~USART_CR1_UE;
    hw->regs->BRR = brr;
    /* 旧速率收进 RX 环的字节在新速率下是残帧：整环作废。累计计数不清，
     * 那是诊断量，不是状态。 */
    u->head = 0U;
    u->tail = 0U;
    hw->regs->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE |
                    USART_CR1_UE;
    tx_unlock(primask);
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

/* 把 TX 环里剩下的字节用忙等发完（不依赖中断）。只给 raw 出口用：
 * 中断被关时也能用，这是 panic 路径能保证"环里已有的日志不丢"的原因。 */
static void tx_flush(bsl_uart_t *u)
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

static int write_poll(bsl_uart_t *u, const char *buf, int len)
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
    /* 环里可能还有别人的积压：把中断放回去，否则它们永远卡在环里。 */
    if (u->tx_tail != u->tx_head) {
        u->hw->regs->CR1 |= USART_CR1_TXEIE;
    }
    tx_unlock(primask);
    /* 返回真正写进 DR 的字节数：中途卡死时是前缀长度，调用方据此回滚，
     * 不再把"半写"当成"全写"。 */
    return i;
}

int bsl_uart_write_raw(bsl_uart_t *u, const char *buf, int len)
{
    if (u == NULL || u->hw == NULL || u->ready == 0U || buf == NULL || len <= 0) {
        return 0;
    }
    /* 两步必须按这个顺序，所以合成一个函数：只调直写就丢了"先排空环"的
     * 前提，raw 的字节会插到已入环的日志字节之前，顺序被破坏。 */
    tx_flush(u);
    return write_poll(u, buf, len);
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
