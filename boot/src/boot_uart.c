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

void boot_uart_putc(char c)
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
    USART3->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
}

/* boot 没有 SysTick（app 的 HAL 才会起），协议超时只能空转近似。
 * 16 MHz 下每圈约 4 个周期，750 圈 ≈ 1 ms——只在"等 'C'/等包"这种 1 s 量级
 * 的超时里用，±20% 的误差不影响判据。 */
void boot_uart_delay_ms(uint32_t ms)
{
    while (ms-- != 0U) {
        volatile uint32_t spin;

        for (spin = 0U; spin < 750U; spin++) {
            __NOP();
        }
    }
}

int boot_uart_getc(void)
{
    if ((USART3->SR & USART_SR_RXNE) == 0U) {
        return -1;
    }
    return (int)(USART3->DR & 0xFFU);
}

/* 收字节必须"贴身盯 RXNE"：115200 下一个字节只隔 87 µs，DR 又只有一个字节深，
 * 中间插一次 1 ms 延时就会连丢十几个字节（实测：SOH 收到了、后面的 seq/数据
 * 全错位，CRC 也对不上）。所以超时用空转圈数计，而不是用 delay_ms(1) 去等。 */
int boot_uart_getc_timeout(uint32_t *out, uint32_t timeout_ms)
{
    uint32_t budget = timeout_ms * 2000U; /* 16 MHz 下约 2000 圈 / ms */

    while (budget != 0U) {
        if ((USART3->SR & USART_SR_RXNE) != 0U) {
            *out = (uint32_t)(USART3->DR & 0xFFU);
            return 0;
        }
        budget--;
    }
    return -1;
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
