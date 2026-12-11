/* SD 卡总线驱动：bsl_sd.h
 * 目标板：野火 F429 挑战者 V2，SD 卡槽 J28 走片内 SDIO：
 *   CLK = PC12、CMD = PD2、D0 = PC8、D1 = PC9（AF12）；
 *   D2/D3 = PC10/PC11 与 shell 的 USART3 同脚，所以板上只跑 1 位模式。
 * 引脚/基址来自 DTB 的 `brd,sdio` 节点，本文件不写第二份板级常量。
 *
 * 只用 CMSIS 的 SDIO_TypeDef 直接操作寄存器：本工程对 SD 卡的需求只有
 * "认卡（CMD0/CMD8/ACMD41/CMD2/CMD3/CMD9）→ 读一块 / 写一块"，
 * HAL_SD 的句柄、DMA 与卡状态机在这些事上只多一层没有消费者的中间态。
 *
 * 本层不 include fml / osl。
 */

#ifndef BSL_SD_H
#define BSL_SD_H

#include <stdint.h>

typedef struct bsl_sd_dev *bsl_sd_handle_t;

/* 按 DTB 里第 index 个 brd,sdio 节点开一路；同一索引幂等。 */
bsl_sd_handle_t bsl_sd_open(unsigned index);

/* 认卡 + 配置总线。卡不在位返回 BSL_ERR_SD_NO_CARD（不算启动故障）。 */
int bsl_sd_handle_init(bsl_sd_handle_t self);

/* 1 = 认到卡；0 = 没卡或没初始化。 */
int bsl_sd_handle_is_present(bsl_sd_handle_t self);

/* 0 = 无卡，1 = SDSC（字节寻址），2 = SDHC/SDXC（块寻址）。 */
uint8_t bsl_sd_handle_card_type(bsl_sd_handle_t self);

/* CSD 推出的可寻址块数（512 B/块）。无卡返回 0。 */
uint32_t bsl_sd_handle_blocks(bsl_sd_handle_t self);

/* CMD3 取回的 RCA。无卡返回 0。 */
uint32_t bsl_sd_handle_rca(bsl_sd_handle_t self);

/* 单块读：lba 是逻辑块号，len 必须是 512。无卡返回 BSL_ERR_SD_NO_CARD。 */
int bsl_sd_handle_read_block(bsl_sd_handle_t self, uint32_t lba,
                             void *buf, uint32_t len);

/* 多块读（CMD18）：一次读 blocks 个连续 512 B 块，buf 需 4 字节对齐。
 * 一次最多 8 块（4096 B）；超了返回 BSL_ERR_INVAL。 */
int bsl_sd_handle_read_blocks(bsl_sd_handle_t self, uint32_t lba, void *buf,
                              uint32_t blocks);

#endif /* BSL_SD_H */
