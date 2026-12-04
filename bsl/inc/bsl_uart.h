/* UART 通道驱动：bsl_uart.h
 * 目标板：野火 F429 挑战者 V2，两路串口（USART1 板载 CH340 / USART3 外接 FT232）。
 *
 * 只做"一个 UART 口怎么开、怎么收发"：GPIO 复用、BRR、CR1、NVIC、RX 环。
 * 谁是 AT、谁是 shell、日志开不开、label 叫什么，都在 bsl_serial / bsl_shell 里 ——
 * 那两处是策略，本文件是寄存器动作，两者原先各抄一份，改一处漏一处就哑一个口。
 * 本层不 include fml / osl。
 */

#ifndef BSL_UART_H
#define BSL_UART_H

#include <stdint.h>

#include "stm32f4xx_hal.h"

#define BSL_UART_RX_RING_SIZE 128U
/* TX 环 256 B：一次写入最长的是日志整行（≈96 B 的 `[层][模块] 正文`）与
 * shell 回显，取 2 倍余量。256 是 2 的幂，取下标用掩码。 */
#define BSL_UART_TX_RING_SIZE 256U
/* TXE 忙等上限：115200 下一个字节约 87 µs，0xFFFFF 次轮询远超一个字节周期，
 * 只是防止 TX 引脚被人为短接之类的情形把调用方永久卡死。 */
#define BSL_UART_TXE_GUARD 0xFFFFFUL

/* 一个 UART 口的硬件事实。引脚号与复用号显式给出，不从名字猜：
 * 同是 AF7，USART1 在 PA9/10，USART3 在 PC10/11，猜错就是"初始化成功但没波形"。 */
typedef struct {
    USART_TypeDef *regs;
    GPIO_TypeDef *port;
    uint32_t tx_pin;
    uint32_t rx_pin;
    uint32_t alternate;
    IRQn_Type irqn;
    /* USART1/6 挂 APB2(PCLK2)，USART2/3 挂 APB1(PCLK1)。
     * 取错时钟域 BRR 就差 2 倍，症状是"能通电、全是乱码"。 */
    uint8_t apb1;
    uint8_t irq_priority;
} bsl_uart_hw_t;

typedef struct {
    const bsl_uart_hw_t *hw;
    char ring[BSL_UART_RX_RING_SIZE];
    volatile uint32_t head;
    volatile uint32_t tail;
    volatile uint32_t dropped;
    volatile uint32_t errors;
    /* 发送走"入环 + TXE 中断"，不逐字节忙等：多个任务同时打日志时，谁
     * 都不必持有长临界区，行与行在环里天然成串，不会字节级交错。 */
    char tx[BSL_UART_TX_RING_SIZE];
    volatile uint32_t tx_head;
    volatile uint32_t tx_tail;
    volatile uint32_t tx_dropped;
    uint8_t ready;
} bsl_uart_t;

/* 绑定硬件描述并清空运行时状态；不碰寄存器（open 才碰）。 */
void bsl_uart_bind(bsl_uart_t *u, const bsl_uart_hw_t *hw);

/* GPIO 复用 + BRR + CR1 + NVIC。外设时钟（RCC USARTxEN）由调用方开，
 * 因为 __HAL_RCC_USARTx_CLK_ENABLE 是编译期宏，没法按运行期实例选。
 * 返回 BSL_OK / BSL_ERR_INVAL（pclk 还没配好、引脚号越界）。 */
int bsl_uart_open(bsl_uart_t *u, uint32_t baud);

/* 在 USARTx_IRQHandler 里调；收字节压 RX 环、发字节从 TX 环取。 */
void bsl_uart_irq(bsl_uart_t *u);

/* 入 TX 环（非阻塞、不丢 tick），发字节由 TXE 中断完成。
 * 环满时超出部分被丢掉并计入 tx_dropped —— 静默丢弃是不允许的。 */
void bsl_uart_puts(bsl_uart_t *u, const char *s);
int bsl_uart_write_bytes(bsl_uart_t *u, const char *buf, int len);

/* 忙等直写，绕过 TX 环；给 panic 倒环与 AT 应答这类"必须按调用顺序
 * 立刻出现在线上"的出口用。调用前先 bsl_uart_tx_flush() 排空环，
 * 否则直写的字节会插到环里残留之前。返回真正写出的字节数：
 * 全是它，或 0（TXE 卡死超时）。 */
int bsl_uart_write_poll(bsl_uart_t *u, const char *buf, int len);

/* 把 TX 环里剩下的字节用忙等发完（不依赖中断）。中断被关时也能用，
 * 这是 panic 路径能保证"环里已有的日志不丢"的原因。 */
void bsl_uart_tx_flush(bsl_uart_t *u);

int bsl_uart_read_byte(bsl_uart_t *u, char *out);

uint32_t bsl_uart_rx_dropped(const bsl_uart_t *u);
uint32_t bsl_uart_rx_errors(const bsl_uart_t *u);
uint32_t bsl_uart_tx_dropped(const bsl_uart_t *u);

#endif /* BSL_UART_H */
