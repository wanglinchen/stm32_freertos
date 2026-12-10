/* 内部 flash 擦写（boot 自用）：boot_flash.h
 *
 * 只覆盖 bootloader 真正需要的两件事：按槽擦除（S4–S7 或 S8–S11）、按 4 字节
 * 编程。不做读保护/选项字节/双 bank（F429 单 bank），也不做坏块管理。
 */

#ifndef BOOT_FLASH_H
#define BOOT_FLASH_H

#include <stdint.h>

/* 擦除 [addr, addr+len) 覆盖到的所有扇区（按 F429 的扇区边界向上取整）。
 * 成功 0，失败 -1（写保护 / 编程错误 / 目标里有非 flash 地址）。 */
int boot_flash_erase(uint32_t addr, uint32_t len);

/* 编程 [addr, addr+len)，addr 必须 4 字节对齐、len 必须是 4 的倍数。
 * 写入前不擦除，调用方负责。成功 0，失败 -1。 */
int boot_flash_program(uint32_t addr, const uint8_t *data, uint32_t len);

#endif /* BOOT_FLASH_H */
