/* 以太网 PHY 通道（LAN8720A）：bsl_eth.h
 *
 * 板级事实（底板原理图 Page 9）：
 *   U16 = LAN8720A-CP-TR。TX_EN = PB11、TXD0 = PG13、TXD1 = PG14（AF11），
 *   RXD0 = PC5、RXD1 = PC4（AF11），MDC = PC1、MDIO = PA2（AF11），
 *   REF_CLK = PA1（AF11，由 PHY 的 REFCLKO 输出 50 MHz，PHY 侧 25 MHz 晶振）。
 *   复位脚接整板 NRST，没有独立 GPIO；PHY 地址由 RXD1/PHYAD0 的上下拉决定，
 *   原理图上没有明确 strap，因此驱动 0x00 / 0x01 两个地址都试。
 *
 * 本层只做"可实测"的部分：以太网 MAC 的 SMI（MDIO/MDC）读 PHY 的 ID、
 * BMSR 链路位、特殊状态寄存器的速率/双工。MAC 的 DMA 收发与 LwIP 不进这一层：
 * 本工程没有网络栈，起了 DMA 环也只是占 RAM，帧发不出去也收不上来。
 * 端口自身在线/掉线由 PHY 状态回答，这已经是"这根网线通不通"最直接的证据。
 *
 * 本层不 include fml / osl。
 */

#ifndef BSL_ETH_H
#define BSL_ETH_H

#include <stdint.h>

typedef struct bsl_eth_dev *bsl_eth_handle_t;

bsl_eth_handle_t bsl_eth_open(unsigned index);

/* 校验 DTB、开 ETHMAC 时钟、把 8 根 RMII/SMI 脚配成 AF11，然后探 PHY。 */
int bsl_eth_handle_init(bsl_eth_handle_t self);

const char *bsl_eth_handle_label(bsl_eth_handle_t self);

/* 探到的 PHY 地址（0x00..0x1F）；没探到返回 -1。 */
int bsl_eth_handle_phy_addr(bsl_eth_handle_t self);

/* PHY 的 ID1:ID2 文本，例如 "0x0007:0xc0f1"；没探到给 "none"。 */
void bsl_eth_handle_id_text(bsl_eth_handle_t self, char *dst, unsigned cap);

/* 链路：1 = BMSR.link 且自协商完成，0 = 没链上，-1 = PHY 不可达。 */
int bsl_eth_handle_link(bsl_eth_handle_t self);

/* 速率/双工文本："100m-fd" / "100m-hd" / "10m-fd" / "10m-hd" / "unknown"。 */
void bsl_eth_handle_speed_text(bsl_eth_handle_t self, char *dst, unsigned cap);

/* 自检：MDIO 能读到 LAN8720A 的 ID（ID1=0x0007，ID2 高 12 位=0xC0F）。
 * 这一条同时证明 ETHMAC 时钟、MDC/MDIO 复用、PHY 供电与 strap 地址都对。 */
int bsl_eth_handle_self_test(bsl_eth_handle_t self);

/* SMI 读写失败的累计次数（超时/无应答），给 /dev/eth/stats 用。 */
uint32_t bsl_eth_mdio_errors(bsl_eth_handle_t self);

/* MAC 内部环回自检（ETH_MACCR.LM = 1）：帧走真实 DMA 描述符 + 真实帧装配，
 * 但在 MAC 内部把 TX 直接折回 RX，不经过 RMII 引脚。因此它不需要网线、
 * 不需要 PHY 应答，用来证明「ETHMAC 时钟在跑、描述符环能发能收、帧长与内容
 * 逐字节对得上」。板外那一段（RMII 走线 + PHY + 变压器 + RJ45）它证不到。
 * 返回 0 = 通过；-1 = DMASR.TS 没置位（REFCLK 没来 / MAC 没起来）；
 * -2 = 发了没收到；-3 = 帧长不符或写穿缓冲；-4 = 帧有错或内容不符；
 * -5 = DMA 软复位超时。不依赖 PHY 是否在，可在 init 失败后再调。 */
int bsl_eth_handle_mac_loopback(bsl_eth_handle_t self);

/* 上一次环回结果文本："pass(64B)" / "fail:no-dma-clock" / "fail:rx-none" /
 * "fail:len" / "fail:data" / "fail:dma"。 */
void bsl_eth_loopback_text(bsl_eth_handle_t self, char *dst, unsigned cap);

#endif /* BSL_ETH_H */
