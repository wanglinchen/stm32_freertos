#ifndef BSL_AP3216C_H
#define BSL_AP3216C_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板载三合一光感/接近/红外 AP3216C（compatible = "liteon,ap3216c"，I2C 从机 0x1E）。
 *
 * 本层只做"寄存器级事实"：置连续测量模式（ALS + PS + IR 同时跑）、一次 6 字节
 * 突发读拿三组原始值。照度换算、接近阈值判定、手势识别全部留上层。
 *
 * **这颗片子没有 ID 寄存器**：0x1E 上是否有 AP3216C 无法靠"读个身份字节"证明，
 * 只能靠"写得进模式、读得出三组在动的数"来判断。所以本层不提供 id()，
 * 提供的是 present()（地址应答）与 read_all()（三组原始值同时可读）。
 * 这一点和 HMC5883L 正好相反——那颗能自证身份，这颗不能，两者代码形状不该硬凑一致。
 *
 * 总线：与 EEPROM / MPU6050 共用 DTB 那条 "brd,i2c-gpio"（PB6/PB7）。
 */

#define BSL_AP3216C_MAX_INSTANCES 2U

typedef struct bsl_ap3216c_dev *bsl_ap3216c_handle_t;

typedef struct {
    uint16_t ir;    /* 0x0A..0x0B，10 位红外原始值 */
    uint16_t als;   /* 0x0C..0x0D，16 位环境光原始值 */
    uint16_t ps;    /* 0x0E..0x0F，10 位接近原始值 */
} bsl_ap3216c_sample_t;

/* 从 DTB 第 index 个 "liteon,ap3216c" 节点取 reg 与 bus-index，初始化软 I2C，
 * 写系统寄存器进连续测量模式并等首轮转换。重复调用幂等。 */
bsl_err_t bsl_ap3216c_handle_init(bsl_ap3216c_handle_t self);

/* 只发地址看 ACK。这是本颗唯一能拿到的"在不在"的证据。 */
bsl_err_t bsl_ap3216c_handle_probe(bsl_ap3216c_handle_t self);

/* 一次突发读 0x0A..0x0F，三组原始值同时取（同一时刻的样本，不拼多次转换）。 */
bsl_err_t bsl_ap3216c_handle_read_all(bsl_ap3216c_handle_t self,
                                      bsl_ap3216c_sample_t *sample);

bsl_ap3216c_handle_t bsl_ap3216c_open(unsigned index);
void bsl_ap3216c_register_node(void);

#endif /* BSL_AP3216C_H */
