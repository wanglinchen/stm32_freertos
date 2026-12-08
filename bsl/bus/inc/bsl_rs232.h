/* RS-232 通道驱动：bsl_rs232.h
 * 目标板：野火 F429 挑战者 V2，RS-232 侧 MAX3232 经 J59/J70 跳帽接到
 * UART6_TX = PC6 / UART6_RX = PC7（AF8，115200 8N1）。
 *
 * 这一路没有方向控制脚：收发器常开，MCU 只管 USART6。与 RS-485（PB8 控向）
 * 不同，本文件不需要任何 GPIO 输出。引脚/波特率/基址全由 DTB 的
 * `brd,usart-rs232` 节点给，本文件不写第二份板级常量。
 *
 * 自检靠 USART 的 HDSEL 单引脚模式：内部把 TX 与 RX 接在一起，不必插
 * DB9 回环线也能证明"发得出去、收得回来、GPIO 复用对"。
 *
 * 本层不 include fml / osl。
 */

#ifndef BSL_RS232_H
#define BSL_RS232_H

#include <stdint.h>

typedef struct bsl_rs232_dev *bsl_rs232_handle_t;

/* 按 DTB 里的第 index 个 brd,usart-rs232 节点开一路；失败返回 0。
 * 同一索引重复调用返回同一个句柄，内部做幂等 init。 */
bsl_rs232_handle_t bsl_rs232_open(unsigned index);

/* 真正碰寄存器（GPIO 复用 + BRR + NVIC）。可重复调用。 */
int bsl_rs232_handle_init(bsl_rs232_handle_t self);

const char *bsl_rs232_handle_label(bsl_rs232_handle_t self);
uint32_t bsl_rs232_handle_baud(bsl_rs232_handle_t self);

/* 入 TX 环，异步发出；返回交给驱动的字节数。 */
int bsl_rs232_handle_write(bsl_rs232_handle_t self, const char *buf, int len);

/* 从 RX 环取一个字节；没有数据返回 0。 */
int bsl_rs232_handle_read_byte(bsl_rs232_handle_t self, char *out);

/* HDSEL 内部回环：发 pattern 再原样收回。0 = 通过，负 = 失败原因。
 * 测试期间临时关 RXNEIE/TXEIE，结束后恢复，不改波特率与引脚。 */
int bsl_rs232_handle_self_test(bsl_rs232_handle_t self);

uint32_t bsl_rs232_rx_dropped(bsl_rs232_handle_t self);
uint32_t bsl_rs232_rx_errors(bsl_rs232_handle_t self);
uint32_t bsl_rs232_tx_dropped(bsl_rs232_handle_t self);

#endif /* BSL_RS232_H */
