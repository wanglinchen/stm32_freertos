/* Boot 的极窄 EEPROM 通道：boot_i2c.h
 * 只做 AT24C02 的"按偏移读一段/写一段"，容量与页大小固定，引脚固定，
 * 不解析 DTB（理由见 boot_cfg.h 顶部）。
 */

#ifndef BOOT_I2C_H
#define BOOT_I2C_H

#include <stdint.h>

/* 配好 PB6/PB7（开漏 + 上拉）并释放总线。 */
void boot_i2c_init(void);

/* 只发地址看 ACK：0 = 器件在，-1 = 不在。 */
int boot_eeprom_probe(void);

/* 从 offset 读 len 字节。成功 0，NACK/越界 -1。 */
int boot_eeprom_read(uint16_t offset, uint8_t *buf, unsigned len);

/* 从 offset 写 len 字节（内部按 8 B 页切分并等写周期）。成功 0，失败 -1。 */
int boot_eeprom_write(uint16_t offset, const uint8_t *buf, unsigned len);

#endif /* BOOT_I2C_H */
