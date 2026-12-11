/* 板载 NAND Flash（Micron W29N01HVSINA，1 Gb，FMC NAND Bank3）：bsl_nand.h
 *
 * 位置：`nand@80000000`（FMC NAND Bank3 窗口，2 KB 页 + 64 B 备用区，
 * 64 页/块、1024 块）。本板当前 `status = "disabled"`：数据/地址总线与
 * SDRAM 整条共用，ALE/CLE 又压在 USART2 的 PD4/PD5 上，互斥拍板选了 SDRAM
 * （见 project/dts/fire_board.dtsi 的 nand 节点注释）。
 *
 * 因此本层只做两件事：
 *   1. `bsl_nand_probe()` —— 只读 DTB，看 status；非 okay 就直接返回
 *      BSL_ERR_NAND_NODE，**不碰 FMC 任何一个寄存器**（碰了会打断 SDRAM）。
 *   2. 节点真被改成 okay 时，提供寄存器级的完整读写路径：时序配置、复位、
 *      Read ID、状态轮询、页读（含备用区）、页写、块擦、坏块标记读取。
 *
 * 引脚组不由本层硬编码：真启用时要在 DTB 里补 data/cle/ale/ce/re/we/rb 的
 * gpios；缺失时 init 返回 BSL_ERR_NAND_PINS 而不是瞎配一组脚。
 *
 * 不做（有意）：逻辑地址→物理地址映射（坏块跳过 + 磨损均衡）、ECC 校正策略
 * （FMC 的硬件 ECC 码通过 ecc_out 交出来，怎么存进备用区、怎么纠由上层定）、
 * 文件系统。这些都建立在上层自己的元数据布局上，本层不预设。
 */
#ifndef BSL_NAND_H
#define BSL_NAND_H

#include <stdint.h>

#include "bsl_err.h"

/* 几何：全部来自 DTB（page-size / block-size / size），调用方不写常量。 */
typedef struct {
    uint32_t page_size;   /* 主区字节数，W29N01 = 2048 */
    uint32_t spare_size;  /* 备用区字节数，W29N01 = 64 */
    uint32_t block_size;  /* 块字节数 = page_size * block_pages，W29N01 = 128 KB */
    uint32_t block_pages; /* 每块页数，W29N01 = 64 */
    uint32_t total_size;  /* 全片字节数，W29N01 = 128 MB */
    uint8_t  id[5];       /* Read ID 5 字节：Micron 0x2C 0xDA 0x90 0x95 0x46 */
} bsl_nand_geometry_t;

/* 只读 DTB 判定可用性：0 = 节点 okay（可继续 init）；BSL_ERR_NAND_NODE =
 * 节点缺失或 disabled（本板常态）。任何情况下都不访问 FMC 寄存器。 */
bsl_err_t bsl_nand_probe(void);

/* 配 FMC 时序（PMEM3/PATT3）+ 打开 PBKEN + 复位 + Read ID 校验。
 * 只能在 probe 返回 0 之后调用；DQ 总线被 SDRAM 占着时调用会打断 SDRAM。 */
bsl_err_t bsl_nand_init(void);

/* Read ID（命令 0x90 + 地址 0x00）：读回 5 字节厂商/器件码。 */
bsl_err_t bsl_nand_read_id(uint8_t id[5]);

/* 读状态字节（命令 0x70）：bit6 = 1 就绪、bit0 = 1 失败。 */
bsl_err_t bsl_nand_status(uint8_t *st);

/* 几何（init 成功后可用）。 */
bsl_err_t bsl_nand_geometry(bsl_nand_geometry_t *out);

/* 读一整页主区；ecc_out 非空时按 512 B 一段回填 FMC 硬件 ECC 码（最多 4 段，
 * 页小于 512 B 的器件只回填 1 段）。擦除态读出全 0xFF 属正常。 */
bsl_err_t bsl_nand_read_page(uint32_t page, uint8_t *buf, uint32_t *ecc_out);

/* 读备用区（列偏移 = page_size）。W29N01 的坏块标记在备用区第 0 字节。 */
bsl_err_t bsl_nand_read_spare(uint32_t page, uint8_t *buf, unsigned len);

/* 写一整页主区（命令 0x80 + 5 拍地址 + 数据 + 0x10）。只允许写已擦除页。 */
bsl_err_t bsl_nand_program_page(uint32_t page, const uint8_t *buf);

/* 擦一整块（命令 0x60 + 3 拍页地址 + 0xD0）。 */
bsl_err_t bsl_nand_erase_block(uint32_t block);

/* 坏块判定：读该块第 0 页备用区第 0 字节，非 0xFF 即出厂坏块。 */
bsl_err_t bsl_nand_bad_block(uint32_t block, int *bad);

/* 自检：init + read_id + status + 读最后一块的坏块标记（非破坏性）。
 * page_buf 由调用方给：非空时额外读一整页（含 ECC 码），destructive 为真时再
 * 跑一次"擦→写→读回"（会毁掉该块内容，默认不要）。本层不自己备 2 KB 缓冲。 */
bsl_err_t bsl_nand_selftest(int destructive, uint8_t *page_buf);

#endif /* BSL_NAND_H */
