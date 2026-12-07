#ifndef BSL_SPI_H
#define BSL_SPI_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板级 SPI 总线（软件模拟，compatible = "brd,spi-gpio"）。
 *
 * 只提供总线原语：片选拉高/拉低、按位收发（mode 0：空闲 SCK 低，上升沿采样）。
 * 器件协议（W25Q128 的 0x9F / 0x03 / 0x02 / 0x20 等）留在 bsl_spi_flash 里。
 *
 * 为什么先做软件 SPI：板上只有一颗 NOR，读 ID、看状态、按页读写都在几百 kHz 量级，
 * 软件实现不需要动 SPI5 的复用功能与引脚 AF 配置（那套引脚映射在 DTB 里还没有表达），
 * 也不会和外设初始化顺序纠缠。等 LS/VL 速率或 DMA 需求出现，再在这层替换实现，
 * 上层（bsl_spi_flash）只用到"拉片选 + 收发字节"两个原语，不会被换掉。
 *
 * 多个器件：每条 "brd,spi-gpio" 节点是一条总线，按出现顺序编 index（0 起）。
 * 片选由本层持有：transfer 不自动翻片选，调用方用 select() 明确包住一次事务，
 * 因为 NOR 的一条命令常常是"发命令 + 发地址 + 收一串数据"三段，片选必须跨段保持。
 */

#define BSL_SPI_MAX_BUSES 3U

typedef struct bsl_spi_dev *bsl_spi_handle_t;

/* 从 DTB 第 index 条 "brd,spi-gpio" 解析 sck/mosi/miso/cs 四根 gpios 与
 * clock-frequency（缺省 1 MHz），配成推挽输出/输入。重复调用幂等。 */
bsl_err_t bsl_spi_handle_init(bsl_spi_handle_t self);

/* 片选：active != 0 拉低（选中），否则释放为高。 */
bsl_err_t bsl_spi_handle_select(bsl_spi_handle_t self, int active);

/* 收发 len 个字节：tx 非空则按 tx 逐位送出；rx 非空则把 MISO 上的电平逐位收回。
 * 两者都为空返回 BSL_ERR_INVAL；只发不收、只收不发都允许。 */
bsl_err_t bsl_spi_handle_transfer(bsl_spi_handle_t self, const uint8_t *tx,
                                  uint8_t *rx, unsigned len);

bsl_spi_handle_t bsl_spi_open(unsigned index);
void bsl_spi_register_node(void);

#endif /* BSL_SPI_H */
