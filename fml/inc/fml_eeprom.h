#ifndef FML_EEPROM_H
#define FML_EEPROM_H

#include "bsl_eeprom.h"

/*
 * EEPROM 功能层：把 bsl_eeprom 的字节读写包成 /dev 节点，并提供上电自检。
 *
 * 三个节点：
 *   /dev/eeprom/info      at24c02 256B | absent      —— 器件在不在（型号与容量来自 DTB）
 *   /dev/eeprom/dump      前 24 字节的十六进制转储    —— 看一眼真实内容
 *   /dev/eeprom/selftest  1 | 0                      —— 写-回读-还原
 *
 * selftest 会临时占用末尾 8 字节（24C02 是 0xF8–0xFF）并原值还原；如果这 8 字节里
 * 存了必须保真的参数，调用前要自己先备份。
 *
 * 本层只驱动 DTB 里第 0 片（bsl_eeprom_open(0)）；第二片要用的话在 bsl 层直接
 * open(1)，fml 再按需补一组 /dev 节点。
 */

typedef struct fml_eeprom_dev *fml_eeprom_handle_t;

int fml_eeprom_handle_init(fml_eeprom_handle_t self);

fml_eeprom_handle_t fml_eeprom_open(void);
void fml_eeprom_register_node(void);

/* 上电自检：初始化 + 探测，结果写日志；返回 0 表示器件可用。 */
int fml_eeprom_selftest(void);

#endif /* FML_EEPROM_H */
