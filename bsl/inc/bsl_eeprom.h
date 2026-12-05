#ifndef BSL_EEPROM_H
#define BSL_EEPROM_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板载 EEPROM（AT24C02 / 24C02，2 Kbit = 256 字节，8 字节页）。
 *
 * 挂在 bsl_i2c 的 I2C1 总线上；本层只实现"按字节偏移读/写"这一层协议：
 * 随机地址读 = 写偏移 + 重复起始 + 读；写 = 页写 + 等写周期。
 * 校验、格式化、参数分区属于上层，不在本驱动里。
 *
 * 容量固定 256 B：AT24C02 只有 8 位偏移，换 24C32 以上（16 位偏移）要另写。
 */

#define BSL_EEPROM_SIZE 256U
#define BSL_EEPROM_PAGE 8U

typedef struct bsl_eeprom_dev *bsl_eeprom_handle_t;

/* 从 DTB 的 atmel,24c02 节点取 reg 作为 7 位地址，并打开底层 I2C 总线。 */
bsl_err_t bsl_eeprom_handle_init(bsl_eeprom_handle_t self);

/* 器件在不在：只发地址看 ACK，不读写数据。 */
bsl_err_t bsl_eeprom_handle_probe(bsl_eeprom_handle_t self);

/* 从 offset 起读 len 字节，支持整片一次读完（offset+len 不得超过 256）。 */
bsl_err_t bsl_eeprom_handle_read(bsl_eeprom_handle_t self, uint16_t offset,
                                 uint8_t *buf, unsigned len);

/* 从 offset 起写 len 字节，内部按 8 字节页边界切分，每页后等 5 ms 写周期。
 * 整片重写约 160 ms，不要放在高频路径里。 */
bsl_err_t bsl_eeprom_handle_write(bsl_eeprom_handle_t self, uint16_t offset,
                                  const uint8_t *buf, unsigned len);

bsl_eeprom_handle_t bsl_eeprom_open(void);
void bsl_eeprom_register_node(void);

#endif /* BSL_EEPROM_H */
