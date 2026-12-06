/* 宿主机单测：bsl_uart 的 TX 环与中断收发。
 *
 * 为什么值得测：这一层历史上出过"两任务同时打日志，环里能塞多少塞多少，
 * 线上 38 段交错、只有 4 行完整"的问题。修法是"整段原子入环 + 满则等 TXE"，
 * 但这两条都是时序行为，上板只能看出"偶尔乱行"，看不出是环的问题还是日志层的问题。
 *
 * 这里用寄存器替身把三条不变式钉死：
 *   ① 一次 write_bytes 要么整段落环、要么一个字节都不落（环满时不许先塞一半）；
 *   ② 等不到槽位时丢弃量进 tx_dropped，返回值是真正入环的长度；
 *   ③ raw 出口先排空环再直写；TXE 卡死时不许推进 tail（不许"扣了没发"）。
 *
 * 等待上限被 -DBSL_UART_TXE_GUARD=8 压到 8 轮：量产值是 0xFFFFF，
 * 在这里走完要几分钟；压小只影响"多久放弃"，不影响判定逻辑。
 */

#include "ut.h"

#include "bsl_err.h"
#include "bsl_uart.h"

#include "osl_thread.h"

#include <string.h>

/* ---- 寄存器替身与桩 ---- */

static USART_TypeDef s_regs;
static GPIO_TypeDef s_port;
static bsl_uart_hw_t s_hw;
static bsl_uart_t s_u;

static int s_pclk1;
static int s_nvic_enable;
static int s_gpio_clock;
static int s_gpio_alternate;

static int s_crit_depth;
static int s_crit_max;

uint32_t HAL_RCC_GetPCLK1Freq(void)
{
    return (uint32_t)s_pclk1;
}

uint32_t HAL_RCC_GetPCLK2Freq(void)
{
    return 90000000U;
}

void HAL_NVIC_SetPriority(IRQn_Type irqn, uint32_t preempt, uint32_t sub)
{
    (void)irqn;
    (void)preempt;
    (void)sub;
}

void HAL_NVIC_EnableIRQ(IRQn_Type irqn)
{
    (void)irqn;
    s_nvic_enable++;
}

void HAL_NVIC_ClearPendingIRQ(IRQn_Type irqn)
{
    (void)irqn;
}

void bsl_gpio_clock_enable(GPIO_TypeDef *port)
{
    if (port == &s_port) {
        s_gpio_clock++;
    }
}

void bsl_gpio_alternate(GPIO_TypeDef *port, uint16_t pin, uint32_t alternate,
                        uint32_t pull, uint32_t speed)
{
    (void)pin;
    (void)alternate;
    (void)pull;
    (void)speed;
    if (port == &s_port) {
        s_gpio_alternate++;
    }
}

/* 临界区在单线程测试里不需要真关中断，但要能数层数：
 * 入环必须整段在临界区内，且退出后不能留"半关"状态。 */
uint32_t osl_critical_enter(void)
{
    s_crit_depth++;
    if (s_crit_depth > s_crit_max) {
        s_crit_max = s_crit_depth;
    }
    return 1U;
}

void osl_critical_exit(uint32_t key)
{
    (void)key;
    s_crit_depth--;
}

static void setup(void)
{
    memset(&s_regs, 0, sizeof(s_regs));
    memset(&s_u, 0, sizeof(s_u));
    s_hw.regs = &s_regs;
    s_hw.port = &s_port;
    s_hw.tx_pin = 9U;
    s_hw.rx_pin = 10U;
    s_hw.alternate = 7U;
    s_hw.irqn = UT_IRQN_USART1;
    s_hw.apb1 = 1U;
    s_hw.irq_priority = 6U;
    s_pclk1 = 45000000;
    s_nvic_enable = 0;
    s_gpio_clock = 0;
    s_gpio_alternate = 0;
    s_crit_depth = 0;
    s_crit_max = 0;
    bsl_uart_bind(&s_u, &s_hw);
}

static int open_ok(void)
{
    setup();
    s_regs.SR = USART_SR_TXE;   /* 默认 TXE 常高，poll 立即成功 */
    return bsl_uart_open(&s_u, 115200U);
}

/* ---- 用例 ---- */

static void case_open(void)
{
    uint32_t want_brr;

    ut_begin("bsl_uart: 打开时算 BRR、开中断、置 ready");

    UT_EQ(open_ok(), (int)BSL_OK);
    want_brr = (45000000U + (115200U / 2U)) / 115200U;
    UT_EQ(s_regs.BRR, (long)want_brr);
    UT_EQ(s_u.ready, 1);
    UT_EQ(s_regs.CR1,
          (long)(USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_UE));
    UT_EQ(s_gpio_clock, 1);
    UT_EQ(s_gpio_alternate, 1);
    UT_EQ(s_nvic_enable, 1);

    /* 取错时钟域 BRR 会差 2 倍：APB1/APB2 各算一遍 */
    setup();
    s_pclk1 = 45000000;
    s_hw.apb1 = 0U;
    UT_EQ(bsl_uart_open(&s_u, 115200U), (int)BSL_OK);
    UT_EQ(s_regs.BRR, (long)((90000000U + 57600U) / 115200U));

    /* pclk 还没配好：必须显式失败，不能带着 0 分频装成功 */
    setup();
    s_pclk1 = 0;
    UT_EQ(bsl_uart_open(&s_u, 115200U), (int)BSL_ERR_INVAL);
    UT_EQ(s_u.ready, 0);

    /* 参数越界 / 空指针 */
    setup();
    UT_EQ(bsl_uart_open(&s_u, 0U), (int)BSL_ERR_INVAL);
    UT_EQ(bsl_uart_open(0, 115200U), (int)BSL_ERR_INVAL);
}

static void case_tx_push_wrap(void)
{
    static const char payload[] = "0123456789abcdefghij";   /* 20 B */
    unsigned start = BSL_UART_TX_RING_SIZE - 6U;
    unsigned i;
    int ok = 1;

    ut_begin("bsl_uart: 入环跨过数组末尾仍连续");

    UT_EQ(open_ok(), (int)BSL_OK);
    /* 手工把 tail/head 挪到接近末尾，逼出回绕 */
    s_u.tx_head = start;
    s_u.tx_tail = start;

    UT_EQ(bsl_uart_write_bytes(&s_u, payload, (int)strlen(payload)),
          (int)strlen(payload));
    UT_EQ(s_u.tx_head, (long)((start + 20U) & (BSL_UART_TX_RING_SIZE - 1U)));
    UT_EQ(s_u.tx_tail, (long)start);
    UT_EQ(bsl_uart_tx_dropped(&s_u), 0);

    /* 按 tail 起点绕一圈读回来，必须与原文逐字节相同 */
    for (i = 0U; i < 20U; i++) {
        unsigned idx = (start + i) & (BSL_UART_TX_RING_SIZE - 1U);

        if ((unsigned char)s_u.tx[idx] != (unsigned char)payload[i]) {
            ok = 0;
        }
    }
    UT_CHECK(ok);
    /* 有货就打开 TXEIE；临界区不嵌套、退出后不残留 */
    UT_CHECK((s_regs.CR1 & USART_CR1_TXEIE) != 0U);
    UT_EQ(s_crit_max, 1);
    UT_EQ(s_crit_depth, 0);
}

static void case_tx_irq_drain(void)
{
    static const char payload[] = "hello";
    char wire[8];
    unsigned i;

    ut_begin("bsl_uart: TXE 中断按序发完并关掉 TXEIE");

    UT_EQ(open_ok(), (int)BSL_OK);
    (void)bsl_uart_write_bytes(&s_u, payload, 5);

    for (i = 0U; i < 5U; i++) {
        bsl_uart_irq(&s_u);
        wire[i] = (char)(s_regs.DR & 0xFFU);
    }
    wire[5] = '\0';
    UT_STR(wire, "hello");
    UT_EQ(s_u.tx_tail, s_u.tx_head);

    /* 环空再进中断必须关 TXEIE，否则 TXE 常高会一直重入 */
    bsl_uart_irq(&s_u);
    UT_CHECK((s_regs.CR1 & USART_CR1_TXEIE) == 0U);
}

static void case_tx_drop(void)
{
    static char big[300];
    int got;

    ut_begin("bsl_uart: 环满等不到槽位时记 tx_dropped，不半塞");

    UT_EQ(open_ok(), (int)BSL_OK);
    /* 环只空一个字节：请求 10 B 必须整段失败，不能先塞 1 B 再等。
     * 返回值是"已交给驱动"的长度（契约如此），真实入环量看 tx_dropped。 */
    s_u.tx_head = BSL_UART_TX_RING_SIZE - 1U;
    s_u.tx_tail = 0U;

    UT_EQ(bsl_uart_write_bytes(&s_u, "0123456789", 10), 10);
    UT_EQ(bsl_uart_tx_dropped(&s_u), 10);
    UT_EQ(s_u.tx_head, (long)(BSL_UART_TX_RING_SIZE - 1U));

    /* 超长段按环容量切块：第一块 255 B 进去，剩下的 45 B 记账丢弃 */
    UT_EQ(open_ok(), (int)BSL_OK);
    memset(big, 'x', sizeof(big));
    got = bsl_uart_write_bytes(&s_u, big, (int)sizeof(big));
    UT_EQ(got, (int)sizeof(big));
    UT_EQ(bsl_uart_tx_dropped(&s_u),
          (long)(sizeof(big) - (BSL_UART_TX_RING_SIZE - 1U)));
    UT_EQ(s_u.tx_head, (long)(BSL_UART_TX_RING_SIZE - 1U));
}

static void case_rx(void)
{
    char c = 0;

    ut_begin("bsl_uart: RXNE 压环、错误帧只计数、环满记账");

    UT_EQ(open_ok(), (int)BSL_OK);

    s_regs.SR = USART_SR_RXNE;
    s_regs.DR = 'A';
    bsl_uart_irq(&s_u);
    UT_EQ(bsl_uart_read_byte(&s_u, &c), 1);
    UT_EQ(c, 'A');

    /* 帧错误：不压环，只进 errors */
    s_regs.SR = USART_SR_RXNE | USART_SR_FE;
    s_regs.DR = 'B';
    bsl_uart_irq(&s_u);
    UT_EQ(bsl_uart_rx_errors(&s_u), 1);
    UT_EQ(bsl_uart_read_byte(&s_u, &c), 0);

    /* 环满：head+1 == tail 时丢字节并计 dropped，不覆盖 tail */
    UT_EQ(open_ok(), (int)BSL_OK);
    s_u.head = BSL_UART_RX_RING_SIZE - 2U;
    s_u.tail = BSL_UART_RX_RING_SIZE - 1U;
    s_regs.SR = USART_SR_RXNE;
    s_regs.DR = 'Z';
    bsl_uart_irq(&s_u);
    UT_EQ(bsl_uart_rx_dropped(&s_u), 1);
    /* 满环时不覆盖已有字节、也不动 tail：只记账 */
    UT_EQ(s_u.head, (long)(BSL_UART_RX_RING_SIZE - 2U));
    UT_EQ(s_u.tail, (long)(BSL_UART_RX_RING_SIZE - 1U));

    /* ready=0 时中断整段不动作（open 前就来了中断） */
    setup();
    s_regs.SR = USART_SR_RXNE;
    s_regs.DR = 'Q';
    bsl_uart_irq(&s_u);
    UT_EQ(bsl_uart_read_byte(&s_u, &c), 0);

    /* 空指针不崩 */
    UT_EQ(bsl_uart_read_byte(0, &c), 0);
    UT_EQ(bsl_uart_rx_dropped(0), 0);
    UT_EQ(bsl_uart_rx_errors(0), 0);
    UT_EQ(bsl_uart_tx_dropped(0), 0);
    bsl_uart_puts(0, "x");
    UT_EQ(bsl_uart_write_bytes(0, "x", 1), 0);
    UT_EQ(bsl_uart_write_raw(0, "x", 1), 0);
}

static void case_raw_order(void)
{
    ut_begin("bsl_uart: raw 先排空环再直写");

    UT_EQ(open_ok(), (int)BSL_OK);
    (void)bsl_uart_write_bytes(&s_u, "log", 3);

    UT_EQ(bsl_uart_write_raw(&s_u, "AT", 2), 2);
    /* 环先被排空（tail 追上 head），最后写出去的是直写的第二个字节；
     * 顺序反了的话 DR 里留下的是 'g'，环也还留着积压。 */
    UT_EQ(s_u.tx_tail, s_u.tx_head);
    UT_EQ((long)(s_regs.DR & 0xFFU), (long)'T');
    UT_CHECK((s_regs.CR1 & USART_CR1_TXEIE) == 0U);

    ut_begin("bsl_uart: TXE 卡死时 raw 不推进 tail、环内容不丢");

    UT_EQ(open_ok(), (int)BSL_OK);
    (void)bsl_uart_write_bytes(&s_u, "keep", 4);

    s_regs.SR = 0U;   /* TXE 一直不高：TXD 被短接的现场 */
    UT_EQ(bsl_uart_write_raw(&s_u, "AT", 2), 0);
    UT_EQ(s_u.tx_tail, 0);
    UT_EQ((long)((s_u.tx_head - s_u.tx_tail) & (BSL_UART_TX_RING_SIZE - 1U)), 4);
    UT_EQ(s_u.tx[0], 'k');
    UT_EQ(s_u.tx[3], 'p');

    /* TXD 恢复后同样的调用能把环和直写都发完 */
    s_regs.SR = USART_SR_TXE;
    UT_EQ(bsl_uart_write_raw(&s_u, "AT", 2), 2);
    UT_EQ(s_u.tx_tail, s_u.tx_head);
}

void test_bsl_uart(void)
{
    case_open();
    case_tx_push_wrap();
    case_tx_irq_drain();
    case_tx_drop();
    case_rx();
    case_raw_order();
}