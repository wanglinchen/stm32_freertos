/* WiFi 模组 AP6181（BCM43362，SDIO）枚举层：bsl_wifi.h
 *
 * 这块模组是 SDIO 卡（IO-only），与 SD 卡槽共用 CLK=PC12 / CMD=PD2。
 * 本层只做"在总线上把它认出来"这一段：CMD0 → CMD5 → CMD3 → CMD7 → CMD52。
 * 认出来了不代表能用：真正的 WLAN 还要 ①BCM43362 固件 blob（约 300 KB，经
 * CMD53 写进模组）②F2/F3 数据通路 ③SDIO 中断 + WL_HOST_WAKE ④802.11 与
 * WPA/WPA2 协议栈。工程里这三样都没有，DTS 里 wifi 节点保持 disabled。
 *
 * 所以本层的价值是"硬件事实"：这块板到底有没有这颗模组、SDIO 能不能应答、
 * CCCR/CIS 是什么。没有这一层，讨论"能不能做 WiFi"就只是猜。
 *
 * 本层不 include fml / osl。
 */

#ifndef BSL_WIFI_H
#define BSL_WIFI_H

#include <stdint.h>

#define BSL_WIFI_COMPATIBLE "brcm,bcm43362"

typedef struct {
    uint8_t node_ok;      /* 1 = DTB 里有节点 */
    uint8_t node_disabled;/* 1 = 节点 status 是 disabled（工程决定，不是硬件结论） */
    uint8_t present;      /* 1 = 线上有 SDIO 器件应答 CMD5 */
    uint8_t cmd5;         /* CMD5 失败性质：0 无/成功，1 超时（没人应答），2 CRC 错（有人回了） */
    uint32_t sta;         /* CMD5 失败瞬间的 SDIO_STA 原样 */
    uint32_t r4;          /* CMD5 的原始响应（有应答就留证，哪怕 ocr/ready 全 0） */
    uint32_t clkcr;       /* CLKCR 回读 */
    uint8_t en_drive;     /* EN 脚有没有真的被配成输出（1 有/0 属性没解析到） */
    uint8_t en_rb;        /* 拉高后回读 PB13 的电平（1 高/0 低/2 没读） */
    uint8_t cmd0;         /* CMD0 被硬件接受了吗 */
    uint8_t en_level;     /* 探测成功时的 WIFI_EN 电平：1 高 / 0 低 / 0xFF 两极性都无 */
    uint8_t wake;         /* WL_HOST_WAKE(PA0) 无表探针：0 未知 / 1 高阻 / 2 被拉高 / 3 被拉低 */
    uint8_t cc[8];        /* CCCR 0x00..0x07 原样 */
    uint16_t rca;         /* CMD3 拿到的相对地址 */
    uint32_t ocr;         /* CMD5 的 OCR（bit31 = 上电就绪） */
    uint32_t cis_ptr;     /* CCCR 0x09..0x0B 的 CIS 指针 */
    uint16_t manf;        /* CIS 厂商号（Broadcom = 0x02D0） */
    uint16_t cardid;      /* CIS 产品号 */
    uint8_t f1_ok;        /* backplane 窗口打通 */
    uint16_t chip_id;     /* ChipCommon chip id（43362 = 0xA962） */
    uint8_t alp;          /* ALP 时钟就绪 */
    uint8_t clk;          /* CHIPCLKCSR 原样 */
    uint8_t blk;          /* CMD53 块读验证通过 */
    uint8_t bsz;          /* 功能 1 块长已写入 */
    int8_t brc;           /* 块读返回码 */
    uint16_t w0;          /* 块读回的头两字节 */
    uint8_t ht;           /* HT 等到的是哪种写法（0=没等到） */
    uint32_t cap;
    uint32_t ccp;
    uint32_t cst;
    uint32_t erom;
    uint8_t kso;
    uint8_t sl;
    uint32_t pmu;
    uint32_t pmus;
    uint32_t cap2;
    uint32_t xtal;
    uint8_t xtc;
    uint16_t w1;
    uint32_t dsta;
    uint32_t dcnt;
    uint32_t arm;
    uint32_t ram;
    uint32_t d11;
    uint32_t wpat;
    uint32_t e[4];
    uint32_t ed[32];
    uint8_t edn;
    uint8_t nc;
    int8_t bwr;
} bsl_wifi_info_t;

/* 探测一次。只读枚举，不改模组状态；跑完 CMD0 把总线还回 idle，
 * 所以必须在 SD 记忆卡初始化之前调用（fml_core_init 阶段正好如此）。
 * 返回 0 = 探测跑完（info->present 说明有没有器件）；
 * 负值 = DTB 无节点 / 总线错误。 */
int bsl_wifi_probe(bsl_wifi_info_t *out);

/* 结果文本（一行）："no sdio device" / "io rca=N cc=xx.. cis=xxxxxx"。 */
void bsl_wifi_text_cc(const bsl_wifi_info_t *info, char *dst, unsigned cap);
void bsl_wifi_text_erom(const bsl_wifi_info_t *info, char *dst, unsigned cap);
void bsl_wifi_text_erom2(const bsl_wifi_info_t *info, char *dst, unsigned cap);
void bsl_wifi_text(const bsl_wifi_info_t *info, char *dst, unsigned cap);

#endif /* BSL_WIFI_H */
