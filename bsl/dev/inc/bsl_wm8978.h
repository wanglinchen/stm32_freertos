#ifndef BSL_WM8978_H
#define BSL_WM8978_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板载音频编解码 WM8978（compatible = "wolfson,wm8978"，I2C 从机 0x1A）。
 *
 * **这颗片子只能写不能读**：datasheet「2-WIRE SERIAL CONTROL MODE」一节写明
 * "The WM8978 interface can be written to only and cannot be read back"，
 * 地址位 R/W=1 时它直接回 idle、不应答。所以本层没有 reg_read，
 * 也不做"写进去读回来"那种自证——那是把不可能当判据。
 *
 * 在位判据因此只有一条：**固定地址 0x1A 的写事务被 ACK**。7 位地址是硅片定死的
 * 0011010（datasheet 原文），加上板上确实有一笔写事务被回应，"这颗件在这"是可下的结论；
 * 至于寄存器里到底存了什么，读不回来就是读不回来，不假装知道。
 *
 * **9 位协议**：第一字节 = 7 位寄存器地址 + 9 位数据的最高位（放在 LSB），
 * 第二字节 = 数据低 8 位。
 *
 * 总线：与 EEPROM / MPU6050 / AP3216C 共用 DTB 那条 "brd,i2c-gpio"（PB6/PB7）。
 */

#define BSL_WM8978_MAX_INSTANCES 2U

#define BSL_WM8978_ADDR 0x1AU
#define BSL_WM8978_REG_RESET 0x00U

typedef struct bsl_wm8978_dev *bsl_wm8978_handle_t;

bsl_err_t bsl_wm8978_handle_init(bsl_wm8978_handle_t self);

/* 9 位数据写入：值的高位走第一字节的 LSB。reg 是 7 位地址。
 * 这也是唯一的在位证据来源：写事务被 ACK，说明 0x1A 上有器件应答。 */
bsl_err_t bsl_wm8978_handle_reg_write(bsl_wm8978_handle_t self, uint8_t reg,
                                      uint16_t value);

bsl_wm8978_handle_t bsl_wm8978_open(unsigned index);
void bsl_wm8978_register_node(void);

#endif /* BSL_WM8978_H */
