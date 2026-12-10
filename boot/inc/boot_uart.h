/* Bootloader 自己的串口：boot_uart.h
 * USART3（PC10/PC11，AF7），与 app 的 shell 同口（FT232 → COM5）。
 * 只做轮询收发，不带缓冲、不开中断：boot 阶段还没有 SysTick，也没有"重入"
 * 的诉求——一次只跑一条路径，读一个字节就处理一个字节。
 */

#ifndef BOOT_UART_H
#define BOOT_UART_H

#include <stdint.h>

void boot_uart_init(void);
void boot_uart_putc(char c);
void boot_uart_puts(const char *text);
void boot_uart_u32(uint32_t value);
void boot_uart_hex32(uint32_t value);

/* 非阻塞取一个字节：没数据返回 -1。 */
int boot_uart_getc(void);

/* 带超时的取字节（ms 为粗粒度，boot 无 SysTick，用空转近似）。
 * 超时返回 -1；收到返回 0，字节写进 *out。 */
int boot_uart_getc_timeout(uint32_t *out, uint32_t timeout_ms);

/* 粗粒度毫秒延时（同上，空转近似，只用于协议超时，不用于精确定时）。 */
void boot_uart_delay_ms(uint32_t ms);

#endif /* BOOT_UART_H */
