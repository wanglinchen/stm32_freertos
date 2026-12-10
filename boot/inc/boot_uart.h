/* Bootloader 的串口输出：boot_uart.h
 * 只用 USART1（PA9/PA10，CH340，COM6），轮询发送、不带缓冲。boot 阶段没有
 * SysTick、没有 HAL 时基，也不该有中断：日志就是"把一条路径写出去"，写不动
 * 就丢，不阻塞决策。
 */

#ifndef BOOT_UART_H
#define BOOT_UART_H

#include <stdint.h>

void boot_uart_init(void);
void boot_uart_puts(const char *text);
void boot_uart_u32(uint32_t value);
void boot_uart_hex32(uint32_t value);

#endif /* BOOT_UART_H */
