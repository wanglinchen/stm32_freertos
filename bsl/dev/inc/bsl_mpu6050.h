#ifndef BSL_MPU6050_H
#define BSL_MPU6050_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板载六轴 MPU6050（compatible = "invensense,mpu6050"，I2C 从机 0x68）。
 *
 * 本层只做"寄存器级事实"：WHO_AM_I 对表、唤醒、量程/滤波/采样率配置、
 * 一次 14 字节突发读（三轴加速度 + 温度 + 三轴角速度）。姿态解算、零偏标定、
 * 融合、单位换算全部留在上层，不在本层出现。
 *
 * 总线：与 EEPROM 共用 DTB 里那条 "brd,i2c-gpio"（PB6/PB7），按节点的
 * bus-index 属性选总线（缺省 0）；本层不写任何引脚常量。
 *
 * 为什么读的是原始 int16：量程会变（ACCEL_CONFIG / GYRO_CONFIG 可写），
 * 把 LSB 换成人话是"当前配置"的函数，属于使用者的知识，不属于驱动。
 */

/* 板上只有一颗，留 2 条给"再加一路"的板子；每条描述符约 20 B 静态占用。 */
#define BSL_MPU6050_MAX_INSTANCES 2U

typedef struct bsl_mpu6050_dev *bsl_mpu6050_handle_t;

/* 从 DTB 第 index 个 "invensense,mpu6050" 节点取 reg 地址与 bus-index，
 * 初始化那条软 I2C，读 WHO_AM_I 并做一次配置写入。重复调用幂等。 */
bsl_err_t bsl_mpu6050_handle_init(bsl_mpu6050_handle_t self);

/* 只发地址看 ACK：判断器件在不在，不读寄存器。init 失败也返回非 0。 */
bsl_err_t bsl_mpu6050_handle_probe(bsl_mpu6050_handle_t self);

/* WHO_AM_I 原始值（0x68 才是 MPU6050，0x70/0x98 等是别的片子）。 */
bsl_err_t bsl_mpu6050_handle_who_am_i(bsl_mpu6050_handle_t self, uint8_t *id);

bsl_err_t bsl_mpu6050_handle_reg_read(bsl_mpu6050_handle_t self, uint8_t reg,
                                      uint8_t *value);
bsl_err_t bsl_mpu6050_handle_reg_write(bsl_mpu6050_handle_t self, uint8_t reg,
                                       uint8_t value);

/* 一次突发读 0x3B..0x48：acc[3] 与 gyro[3] 是原始 int16（高字节在前），
 * temp 是芯片温度原始值（换算 = raw/340 + 36.53 ℃，换算留上层）。
 * acc / gyro 任一为空也允许，只跳过对应解读。 */
bsl_err_t bsl_mpu6050_handle_read_axes(bsl_mpu6050_handle_t self,
                                       int16_t *acc, int16_t *gyro,
                                       int16_t *temp);

bsl_mpu6050_handle_t bsl_mpu6050_open(unsigned index);
void bsl_mpu6050_register_node(void);

#endif /* BSL_MPU6050_H */
