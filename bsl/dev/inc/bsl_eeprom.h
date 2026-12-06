#ifndef BSL_EEPROM_H
#define BSL_EEPROM_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * AT24Cxx 系列 I2C EEPROM（24C02 / 24C32 / 24C64 / 24C256 / 24C512）。
 *
 * 挂在 bsl_i2c 的某一条模拟总线上；本层只实现"按字节偏移读/写"这一层协议：
 * 随机地址读 = 写偏移 + 重复起始 + 读；写 = 页写 + 等写周期。
 * 校验、格式化、参数分区属于上层，不在本驱动里。
 *
 * 容量、页大小、偏移字节数来自 DTB 的 size / page-size / addr-bytes，三者
 * 全缺省时按 24C02（256 B / 8 B 页 / 1 字节偏移）。24C32 以上是 2 字节偏移，
 * 只改这三个属性，不另写驱动。offset 是 16 位，最大覆盖到 24C512（64 KB）。
 *
 * 多片：DTB 里每个 "atmel,at24" 节点是一片，按出现顺序编 index（0 起），
 * bsl_eeprom_open(index) 取第 index 片；每片用 bus-index 属性指定挂在哪条
 * 总线上（缺省 0）。fml 层目前只挂了 0 号，第二片要接 /dev 需另加节点组。
 */

/* 同时可驱动的片数与单片上限。页缓冲按最大页开在栈上（130 B），
 * 写操作本身含毫秒级写周期等待，本来就不能在中断里调用。 */
#define BSL_EEPROM_MAX_INSTANCES  2U
#define BSL_EEPROM_MAX_PAGE       128U
#define BSL_EEPROM_MAX_ADDR_BYTES 2U

#define BSL_EEPROM_DEFAULT_SIZE   256U
#define BSL_EEPROM_DEFAULT_PAGE   8U

typedef struct bsl_eeprom_dev *bsl_eeprom_handle_t;

/* 从 DTB 第 self 片 "atmel,at24" 节点取 reg / size / page-size / addr-bytes，
 * 并按 bus-index 打开底层 I2C 总线。重复调用幂等。 */
bsl_err_t bsl_eeprom_handle_init(bsl_eeprom_handle_t self);

/* 器件在不在：只发地址看 ACK，不读写数据。 */
bsl_err_t bsl_eeprom_handle_probe(bsl_eeprom_handle_t self);

/* 从 offset 起读 len 字节，支持整片一次读完（offset+len 不得超过实际容量）。 */
bsl_err_t bsl_eeprom_handle_read(bsl_eeprom_handle_t self, uint16_t offset,
                                 uint8_t *buf, unsigned len);

/* 从 offset 起写 len 字节，内部按实际页大小切分，每页后等 5 ms 写周期。
 * 整片重写 24C02 约 160 ms，不要放在高频路径里。 */
bsl_err_t bsl_eeprom_handle_write(bsl_eeprom_handle_t self, uint16_t offset,
                                  const uint8_t *buf, unsigned len);

/* 实际容量（字节），来自 DTB。上层用它定位末尾区或做分区。 */
unsigned bsl_eeprom_handle_size(bsl_eeprom_handle_t self);

/* compatible 派生的型号串（"at24c02"），只用于日志与节点描述，不做解析。 */
const char *bsl_eeprom_handle_model(bsl_eeprom_handle_t self);

/* 取第 index 片（0 起，对应 DTB 里第 index 个 "atmel,at24" 节点）。越界返回 0。 */
bsl_eeprom_handle_t bsl_eeprom_open(unsigned index);
void bsl_eeprom_register_node(void);

#endif /* BSL_EEPROM_H */
