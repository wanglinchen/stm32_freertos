/* 内部 flash 擦写：boot_flash.c
 *
 * 寄存器直写，不借 HAL（boot 不带 HAL 外设层）。三个前提：
 *   - F429IG 是单 bank 1 MB，扇区 S0–S3 16 KB，S4 64 KB，S5–S11 各 128 KB；
 *   - 从 S0–S3 执行的代码可以去擦写 S4–S11（不同扇区，擦除期间 CPU 取指会被
 *     总线仲裁挂住，所以 OTA 里每收到一包才写一次，协议本身靠 ACK 限流）；
 *   - 电压范围选 PSIZE=x32（板子 3.3 V，走 2.7–3.6 V 档没问题，编程更快）。
 */

#include "boot_flash.h"

#include "stm32f4xx.h"

#define BOOT_FLASH_KEY1 0x45670123UL
#define BOOT_FLASH_KEY2 0xCDEF89ABUL
#define BOOT_FLASH_BASE 0x08000000UL
#define BOOT_FLASH_END 0x08100000UL

/* F429 1 MB 的扇区起点表：查表比"按大小递减推"更直观，也不用管 64 KB 那档。 */
static const uint32_t s_boot_flash_sector[12] = {
    0x08000000UL, 0x08004000UL, 0x08008000UL, 0x0800C000UL,
    0x08010000UL, 0x08020000UL, 0x08040000UL, 0x08060000UL,
    0x08080000UL, 0x080A0000UL, 0x080C0000UL, 0x080E0000UL,
};

static void boot_flash_unlock(void)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0U) {
        FLASH->KEYR = BOOT_FLASH_KEY1;
        FLASH->KEYR = BOOT_FLASH_KEY2;
    }
}

static void boot_flash_lock(void)
{
    FLASH->CR |= FLASH_CR_LOCK;
}

/* 等 BSY 清零，顺带把错误标志清掉；返回 0 = 干净，-1 = 这次操作报错。 */
static int boot_flash_wait(void)
{
    uint32_t sr;
    int bad;

    while ((FLASH->SR & FLASH_SR_BSY) != 0U) {
    }
    sr = FLASH->SR;
    bad = ((sr & (FLASH_SR_PGSERR | FLASH_SR_PGPERR | FLASH_SR_PGAERR |
                  FLASH_SR_WRPERR | FLASH_SR_OPERR)) != 0U) ? 1 : 0;
    FLASH->SR = FLASH_SR_PGSERR | FLASH_SR_PGPERR | FLASH_SR_PGAERR |
                FLASH_SR_WRPERR | FLASH_SR_OPERR | FLASH_SR_EOP;
    return (bad != 0) ? -1 : 0;
}

static int boot_flash_sector_of(uint32_t addr, unsigned *out)
{
    unsigned i;

    if (addr < BOOT_FLASH_BASE || addr >= BOOT_FLASH_END) {
        return -1;
    }
    for (i = 0U; i < 12U; i++) {
        uint32_t next = (i + 1U < 12U) ? s_boot_flash_sector[i + 1U] : BOOT_FLASH_END;

        if (addr >= s_boot_flash_sector[i] && addr < next) {
            *out = i;
            return 0;
        }
    }
    return -1;
}

static int boot_flash_erase_sector(unsigned sector)
{
    int rc;

    FLASH->CR &= ~(FLASH_CR_SNB | FLASH_CR_PSIZE);
    FLASH->CR |= FLASH_CR_SER | ((uint32_t)sector << FLASH_CR_SNB_Pos) |
                 FLASH_CR_PSIZE_1; /* x32 */
    FLASH->CR |= FLASH_CR_STRT;
    rc = boot_flash_wait();
    FLASH->CR &= ~(FLASH_CR_SER | FLASH_CR_STRT);
    return rc;
}

int boot_flash_erase(uint32_t addr, uint32_t len)
{
    uint32_t pos = addr;
    uint32_t end = addr + len;
    int rc = 0;

    if (len == 0U || end > BOOT_FLASH_END) {
        return -1;
    }
    boot_flash_unlock();
    /* 逐扇区擦：erase 的最小单位就是扇区，跨扇区一次擦不掉。 */
    while (pos < end) {
        unsigned sector;

        if (boot_flash_sector_of(pos, &sector) != 0) {
            rc = -1;
            break;
        }
        if (boot_flash_erase_sector(sector) != 0) {
            rc = -1;
            break;
        }
        pos = (sector + 1U < 12U) ? s_boot_flash_sector[sector + 1U] : BOOT_FLASH_END;
    }
    boot_flash_lock();
    return rc;
}

int boot_flash_program(uint32_t addr, const uint8_t *data, uint32_t len)
{
    uint32_t i;
    int rc = 0;

    if ((addr & 3U) != 0U || (len & 3U) != 0U || data == 0) {
        return -1;
    }
    boot_flash_unlock();
    FLASH->CR &= ~(FLASH_CR_SER | FLASH_CR_SNB | FLASH_CR_PSIZE);
    FLASH->CR |= FLASH_CR_PG | FLASH_CR_PSIZE_1; /* x32 */
    for (i = 0U; i < len; i += 4U) {
        uint32_t word = (uint32_t)data[i] | ((uint32_t)data[i + 1U] << 8) |
                        ((uint32_t)data[i + 2U] << 16) |
                        ((uint32_t)data[i + 3U] << 24);

        *(volatile uint32_t *)(addr + i) = word;
        if (boot_flash_wait() != 0) {
            rc = -1;
            break;
        }
    }
    FLASH->CR &= ~FLASH_CR_PG;
    boot_flash_lock();
    return rc;
}
