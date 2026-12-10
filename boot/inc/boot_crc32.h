/* Bootloader 的 CRC32：boot_crc32.h
 * 多项式用 zlib 的反射式 0xEDB88320，与刷机脚本的 zlib.crc32 逐位一致；
 * 表只留 16 项（半字节法），64 B 换掉 1 KB 全表——boot 的 64 KB 槽要省着用。
 */

#ifndef BOOT_CRC32_H
#define BOOT_CRC32_H

#include <stdint.h>

/* 对 [base, base+len) 的内部 flash 做 CRC32（按字节读，不要求对齐）。 */
uint32_t boot_crc32_flash(uint32_t base, uint32_t len);

/* 流式版本：crc 传 0xFFFFFFFF 开始，最后一次返回前要取反——
 * 即 `~boot_crc32_update(0xFFFFFFFF, p, n)` 才等于 zlib.crc32。OTA 边收边算用。 */
uint32_t boot_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len);

#endif /* BOOT_CRC32_H */
