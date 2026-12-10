/* CRC32（zlib 多项式，半字节表）：boot_crc32.c
 * 与 host 侧 zlib.crc32 完全一致，刷机脚本算一次、boot 每次上电再算一次，
 * 两边不同就说明镜像在 flash 里被改过/没写完。
 */

#include "boot_crc32.h"

/* 反射式 0xEDB88320 的半字节表：16 项 × 4 B = 64 B。 */
static const uint32_t s_boot_crc32_nibble[16] = {
    0x00000000UL, 0x1DB71064UL, 0x3B6E20C8UL, 0x26D930ACUL,
    0x76DC4190UL, 0x6B6B51F4UL, 0x4DB26158UL, 0x5005713CUL,
    0xEDB88320UL, 0xF00F9344UL, 0xD6D6A3E8UL, 0xCB61B38CUL,
    0x9B64C2B0UL, 0x86D3D2D4UL, 0xA00AE278UL, 0xBDBDF21CUL,
};

uint32_t boot_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len)
{
    uint32_t i;

    for (i = 0U; i < len; i++) {
        uint8_t byte = data[i];

        crc ^= (uint32_t)(byte & 0x0FU);
        crc = (crc >> 4) ^ s_boot_crc32_nibble[crc & 0x0FU];
        crc ^= (uint32_t)(byte >> 4);
        crc = (crc >> 4) ^ s_boot_crc32_nibble[crc & 0x0FU];
    }
    return crc;
}

uint32_t boot_crc32_flash(uint32_t base, uint32_t len)
{
    const volatile uint8_t *p = (const volatile uint8_t *)base;
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t i;

    for (i = 0U; i < len; i++) {
        uint8_t byte = p[i];

        crc ^= (uint32_t)(byte & 0x0FU);
        crc = (crc >> 4) ^ s_boot_crc32_nibble[crc & 0x0FU];
        crc ^= (uint32_t)(byte >> 4);
        crc = (crc >> 4) ^ s_boot_crc32_nibble[crc & 0x0FU];
    }
    return ~crc;
}
