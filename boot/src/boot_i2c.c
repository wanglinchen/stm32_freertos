/* 最小 I2C + AT24C02 访问：boot_i2c.c
 *
 * 为什么 boot 自带一份、不复用 bsl_i2c / bsl_eeprom：那两个模块按 DTB 取引脚，
 * 而整板 DTB 是 82 KB，装不进 64 KB 的 boot 槽。boot 只需要 "PB6/PB7 位bang
 * 读 256 B EEPROM"，为此链入 FDT 解析 + 整板 DTB 不划算，也不可控。
 *
 * 代价：引脚在这里出现第二份。它们必须与 project/dts/fire_board.dtsi 的
 * brd,i2c-gpio（PB6=SCL、PB7=SDA、100 kHz）一致；见 boot_cfg.h 顶部的同一条
 * 提醒。app 侧仍以 DTB 为唯一来源，这里只是 boot 的极窄通道。
 *
 * 时序：不做速率自适应，按 16 MHz HSI 的循环延时给出 ≈5 µs 半周期（100 kHz）。
 * boot 只在 HSI 16 MHz 下跑，app 起来后如何改主频与这里无关。
 */

#include "boot_i2c.h"

#include "stm32f4xx.h"

#define BOOT_I2C_SCL_PIN 6U
#define BOOT_I2C_SDA_PIN 7U
#define BOOT_I2C_ADDR 0x50U /* AT24C02 7 位地址 */
#define BOOT_EEPROM_PAGE 8U
#define BOOT_EEPROM_WRITE_MS 6U

static void boot_i2c_delay(void)
{
    for (volatile unsigned i = 0U; i < 24U; i++) {
        __asm volatile("nop");
    }
}

static void boot_i2c_scl(unsigned level)
{
    if (level != 0U) {
        GPIOB->BSRR = (1UL << BOOT_I2C_SCL_PIN);
    } else {
        GPIOB->BSRR = (1UL << (BOOT_I2C_SCL_PIN + 16U));
    }
}

static void boot_i2c_sda(unsigned level)
{
    if (level != 0U) {
        GPIOB->BSRR = (1UL << BOOT_I2C_SDA_PIN);
    } else {
        GPIOB->BSRR = (1UL << (BOOT_I2C_SDA_PIN + 16U));
    }
}

static unsigned boot_i2c_sda_read(void)
{
    return (GPIOB->IDR & (1UL << BOOT_I2C_SDA_PIN)) != 0U ? 1U : 0U;
}

void boot_i2c_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    (void)RCC->AHB1ENR;
    /* 开漏 + 上拉：板上已有外部上拉，内部上拉只是兜底。 */
    GPIOB->MODER = (GPIOB->MODER & ~((3UL << (BOOT_I2C_SCL_PIN * 2U)) |
                                    (3UL << (BOOT_I2C_SDA_PIN * 2U)))) |
                   ((1UL << (BOOT_I2C_SCL_PIN * 2U)) | (1UL << (BOOT_I2C_SDA_PIN * 2U)));
    GPIOB->OTYPER |= (1UL << BOOT_I2C_SCL_PIN) | (1UL << BOOT_I2C_SDA_PIN);
    GPIOB->PUPDR = (GPIOB->PUPDR & ~((3UL << (BOOT_I2C_SCL_PIN * 2U)) |
                                    (3UL << (BOOT_I2C_SDA_PIN * 2U)))) |
                   ((1UL << (BOOT_I2C_SCL_PIN * 2U)) | (1UL << (BOOT_I2C_SDA_PIN * 2U)));
    boot_i2c_scl(1U);
    boot_i2c_sda(1U);
}

static void boot_i2c_start(void)
{
    boot_i2c_sda(1U);
    boot_i2c_delay();
    boot_i2c_scl(1U);
    boot_i2c_delay();
    boot_i2c_sda(0U);
    boot_i2c_delay();
    boot_i2c_scl(0U);
    boot_i2c_delay();
}

static void boot_i2c_stop(void)
{
    boot_i2c_sda(0U);
    boot_i2c_delay();
    boot_i2c_scl(1U);
    boot_i2c_delay();
    boot_i2c_sda(1U);
    boot_i2c_delay();
}

/* 返回 0 = 从机 ACK，1 = NACK。 */
static int boot_i2c_write_byte(uint8_t value)
{
    unsigned bit;
    unsigned nak;

    for (bit = 0U; bit < 8U; bit++) {
        boot_i2c_sda((value & 0x80U) != 0U ? 1U : 0U);
        boot_i2c_delay();
        boot_i2c_scl(1U);
        boot_i2c_delay();
        boot_i2c_scl(0U);
        value = (uint8_t)(value << 1);
    }
    boot_i2c_sda(1U); /* 释放 SDA 让从机拉低应答 */
    boot_i2c_delay();
    boot_i2c_scl(1U);
    boot_i2c_delay();
    nak = boot_i2c_sda_read();
    boot_i2c_scl(0U);
    boot_i2c_delay();
    return (nak != 0U) ? 1 : 0;
}

/* ack=1 表示收完这一字节给应答；最后一字节必须给 NAK。 */
static uint8_t boot_i2c_read_byte(unsigned ack)
{
    uint8_t value = 0U;
    unsigned bit;

    boot_i2c_sda(1U);
    for (bit = 0U; bit < 8U; bit++) {
        boot_i2c_delay();
        boot_i2c_scl(1U);
        boot_i2c_delay();
        value = (uint8_t)((value << 1) | (boot_i2c_sda_read() != 0U ? 1U : 0U));
        boot_i2c_scl(0U);
        boot_i2c_delay();
    }
    boot_i2c_sda(ack != 0U ? 0U : 1U);
    boot_i2c_delay();
    boot_i2c_scl(1U);
    boot_i2c_delay();
    boot_i2c_scl(0U);
    boot_i2c_sda(1U);
    boot_i2c_delay();
    return value;
}

int boot_eeprom_read(uint16_t offset, uint8_t *buf, unsigned len)
{
    unsigned i;

    if (buf == 0 || len == 0U || offset > 255U) {
        return -1;
    }
    boot_i2c_start();
    if (boot_i2c_write_byte((uint8_t)(BOOT_I2C_ADDR << 1)) != 0) {
        boot_i2c_stop();
        return -1;
    }
    if (boot_i2c_write_byte((uint8_t)(offset & 0xFFU)) != 0) {
        boot_i2c_stop();
        return -1;
    }
    boot_i2c_start();
    if (boot_i2c_write_byte((uint8_t)((BOOT_I2C_ADDR << 1) | 1U)) != 0) {
        boot_i2c_stop();
        return -1;
    }
    for (i = 0U; i < len; i++) {
        buf[i] = boot_i2c_read_byte((i + 1U < len) ? 1U : 0U);
    }
    boot_i2c_stop();
    return 0;
}

int boot_eeprom_write(uint16_t offset, const uint8_t *buf, unsigned len)
{
    unsigned done = 0U;

    if (buf == 0 || len == 0U) {
        return -1;
    }
    while (done < len) {
        unsigned span = BOOT_EEPROM_PAGE - ((offset + done) % BOOT_EEPROM_PAGE);
        unsigned i;

        if (span > len - done) {
            span = len - done;
        }
        boot_i2c_start();
        if (boot_i2c_write_byte((uint8_t)(BOOT_I2C_ADDR << 1)) != 0 ||
            boot_i2c_write_byte((uint8_t)((offset + done) & 0xFFU)) != 0) {
            boot_i2c_stop();
            return -1;
        }
        for (i = 0U; i < span; i++) {
            if (boot_i2c_write_byte(buf[done + i]) != 0) {
                boot_i2c_stop();
                return -1;
            }
        }
        boot_i2c_stop();
        /* 页写要等自擦写窗口（最大 5 ms），这期间不发任何事务。 */
        for (volatile unsigned ms = 0U; ms < BOOT_EEPROM_WRITE_MS; ms++) {
            for (volatile unsigned spin = 0U; spin < 1600U; spin++) {
                __asm volatile("nop");
            }
        }
        done += span;
    }
    return 0;
}

int boot_eeprom_probe(void)
{
    int nak;

    boot_i2c_start();
    nak = boot_i2c_write_byte((uint8_t)(BOOT_I2C_ADDR << 1));
    boot_i2c_stop();
    return (nak == 0) ? 0 : -1;
}
