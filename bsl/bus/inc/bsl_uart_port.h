/* UART 端口装配：bsl_uart_port.h
 *
 * 把 DTB 里的一个串口节点变成可收发的 bsl_uart_t：校验节点、拷 label、
 * 填 bsl_uart_hw_t、开外设时钟、open。板级策略（哪个节点、哪几个引脚、
 * NVIC 优先级、时钟域）由调用方给一张描述符，本文件不含任何具体端口常量。
 *
 * 加一个串口口 = 加一张描述符 + 一个 USARTx_IRQHandler。中断入口必须留在
 * 各端口自己的 .c 里：向量表按符号名绑定，不能在这里模板化成一个。
 *
 * 本层不 include fml / osl。
 */

#ifndef BSL_UART_PORT_H
#define BSL_UART_PORT_H

#include "bsl_err.h"
#include "bsl_uart.h"

#include <stdint.h>

/* 描述符里 tx_pin / rx_pin 填这个值表示"采用 DTB 给的值"；填具体引脚号
 * 表示该口硬约束在这两个脚上（USART3 的 PC10/PC11 就是这种）。 */
#define BSL_UART_PORT_PIN_ANY (-1)

/* 一个已装配端口的全部运行期状态。放静态存储，供 IRQHandler 直接取用。 */
typedef struct {
    bsl_uart_t uart;
    bsl_uart_hw_t hw;
    char label[16];
    uint32_t baud;
} bsl_uart_port_t;

/* 一个串口的板级事实。除 tx/rx 引脚可由 DTB 提供外，其余都必须在描述符
 * 里写死：gpio_port 用来校验 DTB 的 tx-port / rx-port 是否与硬件一致，
 * usart_base 用来校验 reg —— 两处都错就是"初始化成功但没波形"。 */
typedef struct {
    const char *dtb_node;
    const char *fallback_label; /* DTB 没给 label 时用的名字 */
    char gpio_port;             /* 'A' / 'C' 等，TX 与 RX 必须同口 */
    uint32_t usart_base;        /* USART1_BASE / USART3_BASE */
    GPIO_TypeDef *gpio;
    uint32_t alternate;
    IRQn_Type irqn;
    uint8_t apb1;               /* USART1/6 = 0（PCLK2），USART2/3 = 1（PCLK1） */
    uint8_t irq_priority;
    int16_t tx_pin;
    int16_t rx_pin;
    void (*clk_enable)(void);   /* __HAL_RCC_USARTx_CLK_ENABLE 是编译期宏，只能包成函数传进来 */
} bsl_uart_port_cfg_t;

/* 校验 DTB 并打开端口。失败时端口保持不可用（ready=0、环清空），
 * 调用方直接返回错误即可，不需要自己再清一次状态。 */
bsl_err_t bsl_uart_port_attach(bsl_uart_port_t *port, const bsl_uart_port_cfg_t *cfg);

/* 按 DTB 的实际引脚生成 "TX=PC10 RX=PC11" 这样的展示串。展示层不该有
 * 第二份板级常量，所以引脚串也在这里生成。dst 建议 >= 20 B。 */
void bsl_uart_pins_text(char *dst, unsigned cap, const char *tx_port,
                        uint32_t tx_pin, const char *rx_port, uint32_t rx_pin);

#endif /* BSL_UART_PORT_H */