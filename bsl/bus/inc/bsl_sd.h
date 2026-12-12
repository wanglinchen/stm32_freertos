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

/* SDIO 功能器件（IO-only 卡，例如 AP6181/BCM43362 这类 WiFi 模组）的枚举结果。
 * 全部字段都是量出来的，没有"猜"的成分：present=1 只代表 CMD5 收到了 R4。 */
typedef struct {
    uint8_t present;      /* 1 = 线上有 SDIO 器件应答 CMD5 */
    uint8_t cmd5;         /* 最后一次 CMD5 的失败性质：0 无/成功，1 超时，2 有应答但 CRC 错 */
    uint32_t sta;         /* 最后一次 CMD5 失败瞬间的 SDIO_STA 原样（诊断用） */
    uint32_t r4;          /* 原样保留的 CMD5 响应 R4（哪怕 ocr/ready 都是 0 也留证据） */
    uint32_t clkcr;       /* CLKCR 回读（确认寄存器真的写进去了） */
    uint8_t cmd0;         /* CMD0 有没有被硬件接受（CMDSENT） */
    uint8_t cc[8];        /* CCCR 0x00..0x07 原样（rev/功能使能/总线宽度） */
    uint16_t rca;         /* CMD3 拿到的相对地址 */
    uint32_t ocr;         /* CMD5 的 R4 电压位图（bit31 = 上电就绪） */
    uint32_t cis_ptr;     /* CCCR 0x09..0x0B 的卡信息结构指针（24 位） */
    uint16_t manf;        /* CIS 里 CISTPL_MANFID 的厂商号（Broadcom = 0x02D0） */
    uint16_t cardid;      /* 同上的产品号 */
    uint8_t f1_ok;        /* backplane 窗口是否打开（功能 1 使能 + 窗口写通） */
    uint16_t chip_id;     /* ChipCommon 0x18000000 低 16 位（BCM43362 = 0xA962） */
    uint8_t chip_rev;     /* 同寄存器里的版本号 */
    uint8_t alp;          /* ALP_AVAIL 是否等到（固件下载要吃 ALP 时钟） */
    uint8_t clk;          /* CHIPCLKCSR 原样回读，看是哪一位没起来 */
    uint8_t blk;          /* CMD53 块读 64 B 读回的 chip id 对上了 */
    uint8_t bsz;          /* 功能 1 块长写进去了 */
    int8_t brc;           /* 块读返回码（负数 = 失败点） */
    uint16_t w0;          /* 块读回来的头两个字节 */
    uint8_t ht;           /* HT(PLL)：1=用 0x18 等到，2=用 0x10 等到，0=都没等到 */
    uint32_t cap;         /* ChipCommon capabilities（0x18000004） */
    uint32_t ccp;         /* ChipCommon chipcontrol（0x18000028） */
    uint32_t cst;         /* ChipCommon chipstatus（0x1800002c） */
    uint32_t erom;        /* EROM 指针（0x180000fc），AXI 核表入口 */
    uint8_t kso;          /* SDIO 睡眠已唤醒（SLEEPCSR bit0|bit1） */
    uint8_t sl;           /* SLEEPCSR 最后一次回读的原始值 */
    uint32_t pmu;         /* pmucontrol 原值（0x18000600） */
    uint32_t pmus;        /* pmustatus（0x18000608） */
    uint32_t cap2;        /* pmucapabilities（0x18000604） */
    uint32_t xtal;        /* pmu_xtalfreq（0x1800066c） */
    uint8_t xtc;          /* （占位）XTALFREQ 扫描结果 */
    uint16_t w1;          /* 块读 0x8004（capabilities）头两字节 */
    uint32_t dsta;        /* 块读后 SDIO->STA */
    uint32_t dcnt;        /* 块读后 SDIO->DCOUNT */
    uint32_t arm;         /* EROM 里 ARM CM3 的寄存器基址 */
    uint32_t ram;         /* EROM 里 SOCRAM 基址（固件落点） */
    uint32_t d11;         /* EROM 里 802.11 核基址 */
    uint8_t nc;           /* EROM 扫到的核数量 */
    uint8_t bszw;         /* 块写自检跑过 */
    int8_t bwr;           /* 块写自检返回码 */
    uint32_t wpat;        /* 块写图案读回值（应为 0x5A5A0000） */
    uint32_t e[4];        /* 核表扫不到时，EROM 前四个原字 */
    uint32_t ed[32];      /* 核表前 32 个原字，用来核对端口/基址 */
    uint8_t edn;          /* ed[] 实际读到的字数 */
} bsl_sd_io_info_t;

/* SDIO 功能 n 的字节模式 CMD53 数据读写，bytes 为 4 的倍数、单包 <= 256。 */
int bsl_sd_handle_io_blk_write(bsl_sd_handle_t self, uint8_t fn,
                               uint32_t addr, const void *buf,
                               uint32_t blocks, uint32_t bytes);

/* 在共享的 SDIO 总线上做一次 SDIO 枚举（CMD0 → CMD5 → CMD3 → CMD7 → CMD52×8），
 * 全程只用 CLK/CMD 两根线，不碰 D0–D3，所以不会打断 shell 的 USART3（PC10/PC11）。
 * 必须在 sd 卡初始化之前调用（跑完会 CMD0 把总线还给 SD 记忆卡）；
 * 内存卡在位时它照样能跑：SD 记忆卡本来就不应答 CMD5。
 * 返回 0 = 探测完成（out->present 说明有没有器件）；负值 = 总线/超时故障。 */
int bsl_sd_handle_io_probe(bsl_sd_handle_t self, bsl_sd_io_info_t *out);
int bsl_sd_handle_io_blk_read(bsl_sd_handle_t self, uint8_t fn, uint32_t addr,
                              void *buf, uint32_t blocks, uint32_t bytes);


#endif /* BSL_SD_H */
