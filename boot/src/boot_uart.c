/* Boot 串口输出：boot_uart.c
 * USART3（PC10=TX / PC11=RX，AF7），也就是 app 的 shell 口（FT232 → COM5）：
 * 选它而不是 USART1 的 CH340，是因为这块板的 CH340 走 J80/J81 跳帽，跳帽不在时
 * 整条链路是死的，而 shell 口一定连着了才能看到后续 app 的输出——boot 日志和
 * app banner 落在同一个口上，一条时间线不跨两个串口工具。
 * 16 MHz HSI 下 APB1 也是 16 MHz，BRR=0x8B（USARTDIV≈8.69，实际 115107 bps）。
 */

#include "boot_uart.h"

#include "stm32f4xx.h"

#define BOOT_UART_BRR 0x8BU

static void boot_uart_putc(char c)
{
    while ((USART3->SR & USART_SR_TXE) == 0U) {
    }
    USART3->DR = (uint32_t)(unsigned char)c;
}

void boot_uart_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART3EN;
    (void)RCC->AHB1ENR;
    (void)RCC->APB1ENR;
    GPIOC->MODER = (GPIOC->MODER & ~((3UL << (10U * 2U)) | (3UL << (11U * 2U)))) |
                   ((2UL << (10U * 2U)) | (2UL << (11U * 2U))); /* 10 = 复用 */
    GPIOC->AFR[1] = (GPIOC->AFR[1] & ~((0xFUL << 8U) | (0xFUL << 12U))) |
                    ((7UL << 8U) | (7UL << 12U)); /* AF7 = USART3 */
    USART3->BRR = BOOT_UART_BRR;
    USART3->CR1 = USART_CR1_TE | USART_CR1_UE;
}

void boot_uart_puts(const char *text)
{
    if (text == 0) {
        return;
    }
    while (*text != '\0') {
        boot_uart_putc(*text++);
    }
}

void boot_uart_u32(uint32_t value)
{
    char buf[12];
    unsigned i = 0U;

    if (value == 0U) {
        boot_uart_putc('0');
        return;
    }
    while (value != 0U && i < sizeof buf) {
        buf[i++] = (char)('0' + (value % 10U));
        value /= 10U;
    }
    while (i > 0U) {
        boot_uart_putc(buf[--i]);
    }
}

void boot_uart_hex32(uint32_t value)
{
    unsigned shift = 28U;

    boot_uart_puts("0x");
    for (; shift < 32U; shift -= 4U) {
        unsigned nib = (value >> shift) & 0xFU;

        boot_uart_putc((char)(nib < 10U ? ('0' + nib) : ('a' + (nib - 10U))));
    }
}
