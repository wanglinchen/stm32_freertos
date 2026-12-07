#ifndef BSL_HMC5883L_H
#define BSL_HMC5883L_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板载三轴磁力计 HMC5883L（compatible = "honeywell,hmc5883l"，I2C 从机 0x1E）。
 *
 * 本层只做"寄存器级事实"：识别寄存器对表（0x0A..0x0C 必须拼出 "H43"）、
 * 配增益与测量模式、一次 6 字节突发读（三轴原始 int16）。磁偏角标定、
 * 航向解算、软硬铁补偿全部留上层，本层不出现。
 *
 * 数据寄存器是 0x03 起 6 字节，但轴序不是 XYZ 而是 **X / Z / Y**——这是
 * 芯片的既有事实（datasheet 的 Data Output Register 表），驱动按真实顺序
 * 返回，不在这里替上层纠正，免得两份代码对同一事实认识不同。
 *
 * 总线：与 EEPROM / MPU6050 共用 DTB 那条 "brd,i2c-gpio"（PB6/PB7），
 * 按 bus-index 选总线（缺省 0）；本层不写任何引脚常量。
 */

/* 板上只有一颗，留 2 条给"再加一路"的板子；每条描述符约 20 B 静态占用。 */
#define BSL_HMC5883L_MAX_INSTANCES 2U

typedef struct bsl_hmc5883l_dev *bsl_hmc5883l_handle_t;

/* 从 DTB 第 index 个 "honeywell,hmc5883l" 节点取 reg 与 bus-index，初始化那条
 * 软 I2C，读识别寄存器并写 CRA/CRB/MODE。重复调用幂等。 */
bsl_err_t bsl_hmc5883l_handle_init(bsl_hmc5883l_handle_t self);

/* 只发地址看 ACK：判断器件在不在，不读寄存器。init 失败也返回非 0。 */
bsl_err_t bsl_hmc5883l_handle_probe(bsl_hmc5883l_handle_t self);

/* 识别寄存器 0x0A..0x0C 三个字节（正常是 'H''4''3'）。失败时 out 不清零。 */
bsl_err_t bsl_hmc5883l_handle_id(bsl_hmc5883l_handle_t self, uint8_t *out3);

/* 一次突发读 0x03..0x08：按芯片顺序返回 x / z / y，各为原始 int16（高字节在前）。
 * field 为空也允许，只跳过解读。 */
bsl_err_t bsl_hmc5883l_handle_read_field(bsl_hmc5883l_handle_t self,
                                         int16_t *field);

bsl_hmc5883l_handle_t bsl_hmc5883l_open(unsigned index);
void bsl_hmc5883l_register_node(void);

#endif /* BSL_HMC5883L_H */
