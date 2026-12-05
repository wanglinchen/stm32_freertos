#ifndef BSL_I2C_H
#define BSL_I2C_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板级 I2C 总线（软件模拟，compatible = "brd,i2c-gpio"）。
 *
 * 只提供总线原语：起始/停止、写字节取 ACK、读字节给 ACK/NAK。器件协议
 * （AT24C02 页写、MPU6050 寄存器读写）留在各自的 bsl_xxx 里，不在本层出现。
 *
 * 为什么不用硬件 I2C1：板上只有 EEPROM 与传感器这类 100 kHz 器件，模拟实现
 * 没有 I2C 外设的勘误与"从机拉死 SDA 后要手工打 9 个时钟"的恢复流程，也不占
 * 中断。引脚来自 DTB 的 scl-gpios/sda-gpios，本层不写引脚常量。
 *
 * 时序：DTB 的 clock-frequency（缺省 100 kHz）只决定半周期延时，不产生中断。
 * 一次 256 字节读约 23 ms，调用方不要在中断里用。
 */

typedef struct bsl_i2c_dev *bsl_i2c_handle_t;

/* 幂等延时：DWT->CYCCNT 忙等，不受 SysTick/中断影响，启动早期也可用。
 * 也供 I2C 器件驱动复用（例如 EEPROM 的写周期等待）。 */
void bsl_i2c_delay_us(uint32_t us);

/* 从 DTB 解析 scl-gpios/sda-gpios，把两根线配成开漏输出并释放为高。 */
bsl_err_t bsl_i2c_handle_init(bsl_i2c_handle_t self);

/* 一次完整事务：先写 tx（可为空），再重复起始后读 rx（可为空）。
 * addr 是 7 位地址。任一步 NACK 都会先发 STOP 再返回 BSL_ERR_I2C_NACK，
 * 保证失败后总线不留在半截状态。 */
bsl_err_t bsl_i2c_handle_xfer(bsl_i2c_handle_t self, uint8_t addr,
                              const uint8_t *tx, unsigned tx_len,
                              uint8_t *rx, unsigned rx_len);

/* 只发地址看是否 ACK：用来判断器件在不在，不读写任何数据。 */
bsl_err_t bsl_i2c_handle_probe(bsl_i2c_handle_t self, uint8_t addr);

bsl_i2c_handle_t bsl_i2c_open(void);
void bsl_i2c_register_node(void);

#endif /* BSL_I2C_H */
