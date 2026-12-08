/* 以太网 PHY 通道（LAN8720A）：bsl_eth.c
 *
 * 只做 SMI（MDIO/MDC）这一条通路：读 PHY ID、BMSR 链路位、速率/双工。
 * 理由写在头文件里：没有网络栈时，MAC 的 DMA 环与 MAC 过滤表都是死代码，
 * 而"网线通不通、PHY 在不在"恰恰只能由 SMI 回答。
 *
 * 关键实现点：
 * 1. ETHMAC 时钟不开，MACMIIAR 的写会静默丢弃 —— 症状是 MDIO 永远读 0xFFFF；
 *    所以时钟与 8 根脚都放在 init 的最前面。
 * 2. SMI 的时钟分频（CR 位）必须按 HCLK 选：本板 HCLK 168 MHz 落在 150–168 档
 *    即 CR = 0b0100（Div102）。选错的表现是"能读到 ID 但偶发 NACK"。
 * 3. PHY 地址由 RXD1/PHYAD0 的 strap 决定，原理图没标注，因此 0x00/0x01 都试；
 *    两个都读不到 ID 才判 PHY 不在。
 * 4. 2026-12-08 V267 上板实测（野火底板 V2.0）：PA1 上有 PHY 送来的 50 MHz REFCLK
 *    （GPIO 输入采样随机翻转，加内部上下拉都压不住），说明 PHY 已上电在跑；但 MAC
 *    的 SMI 帧能正常完成（MB 自清）、32 个 PHY 地址读回一律 0xFFFF（总线拉高无人
 *    应答），用 GPIO 逐位打 MDIO 亦然。所以本驱动如实报 "none"，链路状态等 SMI
 *    通了才有意义；这是块级（MDC/MDIO 走线或 PHY 状态）问题，不是寄存器配置问题。
 */

#include "bsl_eth.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"

#include "stm32f4xx_hal.h"

#include <stddef.h>
#include <stdint.h>

#define ETH_BASE_ADDR 0x40028000UL
#define ETH_NODE_COMPATIBLE "brd,eth-lan8720"

/* HCLK = 168 MHz → MDC ≤ 25 MHz 的分频档位：CR = 0b0100（150–168 MHz）。 */
#define ETH_MIIAR_CR_HCLK_168 0x00000010UL

#define ETH_MIIAR_MB 0x00000001UL
#define ETH_MIIAR_MW 0x00000002UL

/* 一次 MDIO 事务的忙等上限。MDC 最快 25 MHz，一帧 64 个 MDC 周期 ≈ 2.6 µs，
 * 取 20 万次轮询只防"时钟没开"时把调用方永久卡死。 */
#define ETH_MDIO_GUARD 200000UL

#define PHY_REG_BCR 0U
#define PHY_REG_BMSR 1U
#define PHY_REG_PHYID1 2U
#define PHY_REG_PHYID2 3U
#define PHY_REG_SPECIAL 31U

#define PHY_BMSR_LINK 0x0004U
#define PHY_BMSR_ANEG_COMPLETE 0x0020U

struct bsl_eth_dev {
    uint8_t ready;
    uint8_t index;
    int8_t phy_addr;
    uint16_t id1;
    uint16_t id2;
    uint32_t mdio_errors;
};

static struct bsl_eth_dev s_dev;
static ETH_TypeDef *s_mac;
static uint8_t s_inited;

/* 8 根脚的板级事实（原理图 Page 9）。顺序无关，只用来一次性配好复用。 */
typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
} eth_pin_t;

static const eth_pin_t s_eth_pins[] = {
    {GPIOB, 11U}, /* TX_EN   */
    {GPIOG, 13U}, /* TXD0    */
    {GPIOG, 14U}, /* TXD1    */
    {GPIOC, 4U},  /* RXD0（MODE0 strap，见底板 Page 9 / 引脚表 PC4） */
    {GPIOC, 5U},  /* RXD1（MODE1 strap） */
    {GPIOC, 1U},  /* MDC     */
    {GPIOA, 2U},  /* MDIO    */
    {GPIOA, 1U},  /* REF_CLK */
};

/* ---- SMI：一次读 / 一次写 ---- */

static int mdio_wait_idle(ETH_TypeDef *mac)
{
    uint32_t guard = ETH_MDIO_GUARD;

    while ((mac->MACMIIAR & ETH_MIIAR_MB) != 0U) {
        if (guard-- == 0U) {
            return -1;
        }
    }
    return 0;
}

static int mdio_read(uint8_t phy, uint8_t reg, uint16_t *out)
{
    if (s_mac == 0 || out == 0) {
        return -1;
    }
    if (mdio_wait_idle(s_mac) != 0) {
        s_dev.mdio_errors++;
        return -1;
    }
    s_mac->MACMIIAR = ((uint32_t)phy << 11) | ((uint32_t)reg << 6) |
                      ETH_MIIAR_CR_HCLK_168 | ETH_MIIAR_MB;
    if (mdio_wait_idle(s_mac) != 0) {
        s_dev.mdio_errors++;
        return -1;
    }
    *out = (uint16_t)(s_mac->MACMIIDR & 0xFFFFU);
    return 0;
}

static int mdio_write(uint8_t phy, uint8_t reg, uint16_t value)
{
    if (s_mac == 0) {
        return -1;
    }
    if (mdio_wait_idle(s_mac) != 0) {
        s_dev.mdio_errors++;
        return -1;
    }
    s_mac->MACMIIDR = (uint32_t)value;
    s_mac->MACMIIAR = ((uint32_t)phy << 11) | ((uint32_t)reg << 6) |
                      ETH_MIIAR_CR_HCLK_168 | ETH_MIIAR_MB | ETH_MIIAR_MW;
    if (mdio_wait_idle(s_mac) != 0) {
        s_dev.mdio_errors++;
        return -1;
    }
    return 0;
}

static int phy_id_valid(uint16_t id1, uint16_t id2)
{
    /* LAN8720A：ID1 = 0x0007，ID2 高 12 位 = 0xC0F（低 4 位是版本号）。 */
    return (id1 == 0x0007U) && ((id2 & 0xFFF0U) == 0xC0F0U);
}

bsl_eth_handle_t bsl_eth_open(unsigned index)
{
    if (index != 0U) {
        return 0;
    }
    return &s_dev;
}

int bsl_eth_handle_init(bsl_eth_handle_t self)
{
    bsl_fdt_node_t node;
    uint32_t base = 0U;
    uint32_t phy_hint = 0U;
    uint16_t id1 = 0U;
    uint16_t id2 = 0U;
    unsigned i;
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (s_inited != 0U && self->ready != 0U) {
        return (int)BSL_OK;
    }
    self->ready = 0U;
    self->index = 0U;
    self->phy_addr = -1;
    self->id1 = 0U;
    self->id2 = 0U;

    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return rc;
    }
    node = bsl_fdt_find(ETH_NODE_COMPATIBLE, 0U);
    if (node == NULL || bsl_fdt_prop_u32(node, "reg", &base) == 0 ||
        base != ETH_BASE_ADDR) {
        g_bsl_last_error = BSL_ERR_ETH_NODE;
        return (int)BSL_ERR_ETH_NODE;
    }
    if (bsl_fdt_prop_u32(node, "phy-addr", &phy_hint) == 0) {
        phy_hint = 0U;
    }
    if (phy_hint > 0x1FU) {
        phy_hint = 0U;
    }

    s_mac = (ETH_TypeDef *)base;
    __HAL_RCC_ETHMAC_CLK_ENABLE();

    /* 先把 ETHMAC 从复位/掉电里放出来：MACMIIAR 只有在 MAC 时钟起来后才可写。 */
    s_mac->MACMIIAR = ETH_MIIAR_CR_HCLK_168;

    for (i = 0U; i < (unsigned)(sizeof(s_eth_pins) / sizeof(s_eth_pins[0])); i++) {
        bsl_gpio_alternate(s_eth_pins[i].port, s_eth_pins[i].pin, GPIO_AF11_ETH,
                           GPIO_NOPULL, GPIO_SPEED_FREQ_VERY_HIGH);
    }

    /* 探 PHY：先试 DTB 给的那个，再试 0/1 里剩下的那个。 */
    self->phy_addr = -1;
    if (mdio_read((uint8_t)phy_hint, PHY_REG_PHYID1, &id1) == 0 &&
        mdio_read((uint8_t)phy_hint, PHY_REG_PHYID2, &id2) == 0 &&
        phy_id_valid(id1, id2) != 0) {
        self->phy_addr = (int8_t)phy_hint;
    } else {
        unsigned alt;

        for (alt = 0U; alt <= 1U; alt++) {
            if (alt == phy_hint) {
                continue;
            }
            if (mdio_read((uint8_t)alt, PHY_REG_PHYID1, &id1) == 0 &&
                mdio_read((uint8_t)alt, PHY_REG_PHYID2, &id2) == 0 &&
                phy_id_valid(id1, id2) != 0) {
                self->phy_addr = (int8_t)alt;
                break;
            }
        }
    }

    if (self->phy_addr < 0) {
        g_bsl_last_error = BSL_ERR_ETH_PHY;
        return (int)BSL_ERR_ETH_PHY;
    }
    self->id1 = id1;
    self->id2 = id2;

    /* 自协商打开：PHY 出厂的 BCR 默认就是 ANEG + restart，这里只确保
     * "不是被上一次跑固件时关掉的状态"；不重写 BCR 会丢掉对端能力集。 */
    {
        uint16_t bcr = 0U;

        if (mdio_read((uint8_t)self->phy_addr, PHY_REG_BCR, &bcr) == 0 &&
            (bcr & 0x1000U) == 0U) {
            bcr |= 0x1000U; /* ANEG_EN */
            bcr |= 0x0200U; /* ANEG_RESTART */
            (void)mdio_write((uint8_t)self->phy_addr, PHY_REG_BCR, bcr);
        }
    }

    self->ready = 1U;
    s_inited = 1U;
    return (int)BSL_OK;
}

const char *bsl_eth_handle_label(bsl_eth_handle_t self)
{
    static const char *label = "LAN8720A";

    if (self == 0 || self->ready == 0U) {
        return "-";
    }
    return label;
}

int bsl_eth_handle_phy_addr(bsl_eth_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return -1;
    }
    return (int)self->phy_addr;
}

static void put_hex16(char *dst, unsigned cap, unsigned *pos, uint16_t v)
{
    static const char hex[] = "0123456789abcdef";

    if (dst == 0 || pos == 0) {
        return;
    }
    if (*pos + 1U < cap) {
        dst[(*pos)++] = (char)(hex[(v >> 12) & 0xFU]);
    }
    if (*pos + 1U < cap) {
        dst[(*pos)++] = (char)(hex[(v >> 8) & 0xFU]);
    }
    if (*pos + 1U < cap) {
        dst[(*pos)++] = (char)(hex[(v >> 4) & 0xFU]);
    }
    if (*pos + 1U < cap) {
        dst[(*pos)++] = (char)(hex[v & 0xFU]);
    }
    dst[*pos] = '\0';
}

static void put_str(char *dst, unsigned cap, unsigned *pos, const char *s)
{
    unsigned i = 0U;

    if (dst == 0 || pos == 0 || s == 0) {
        return;
    }
    while (s[i] != '\0') {
        if (*pos + 1U < cap) {
            dst[(*pos)++] = s[i];
        }
        i++;
    }
    dst[*pos] = '\0';
}

void bsl_eth_handle_id_text(bsl_eth_handle_t self, char *dst, unsigned cap)
{
    unsigned pos = 0U;

    if (dst == 0 || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (self == 0 || self->ready == 0U) {
        put_str(dst, cap, &pos, "none");
        return;
    }
    put_str(dst, cap, &pos, "0x");
    put_hex16(dst, cap, &pos, self->id1);
    put_str(dst, cap, &pos, ":0x");
    put_hex16(dst, cap, &pos, self->id2);
}

int bsl_eth_handle_link(bsl_eth_handle_t self)
{
    uint16_t bmsr = 0U;

    if (self == 0 || self->ready == 0U) {
        return -1;
    }
    if (mdio_read((uint8_t)self->phy_addr, PHY_REG_BMSR, &bmsr) != 0) {
        return -1;
    }
    /* BMSR 的链路位是 latch-low：读一次之后要再读一次才反映当前状态
     * （第一次读清掉"曾经断过"，第二次读才是现况）。 */
    if (mdio_read((uint8_t)self->phy_addr, PHY_REG_BMSR, &bmsr) != 0) {
        return -1;
    }
    if ((bmsr & PHY_BMSR_LINK) == 0U) {
        return 0;
    }
    return ((bmsr & PHY_BMSR_ANEG_COMPLETE) != 0U) ? 1 : 0;
}

void bsl_eth_handle_speed_text(bsl_eth_handle_t self, char *dst, unsigned cap)
{
    uint16_t sp = 0U;
    unsigned pos = 0U;
    const char *text = "unknown";

    if (dst == 0 || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (self == 0 || self->ready == 0U) {
        put_str(dst, cap, &pos, "absent");
        return;
    }
    if (bsl_eth_handle_link(self) == 1 &&
        mdio_read((uint8_t)self->phy_addr, PHY_REG_SPECIAL, &sp) == 0) {
        /* LAN8720A 特殊状态寄存器：bit15:14 速率（01 = 100M、00 = 10M），
         * bit4 = 1 全双工。没有"有效性"位：链路没起来时这几位本来就没有意义，
         * 所以上面先用 BMSR 的 link 做闸门。 */
        const uint16_t speed = (uint16_t)((sp >> 14) & 0x3U);

        if (speed == 1U) {
            text = ((sp & 0x0010U) != 0U) ? "100m-fd" : "100m-hd";
        } else if (speed == 0U) {
            text = ((sp & 0x0010U) != 0U) ? "10m-fd" : "10m-hd";
        } else {
            text = "unknown";
        }
    }
    put_str(dst, cap, &pos, text);
}

int bsl_eth_handle_self_test(bsl_eth_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return (int)BSL_ERR_ETH_NOT_READY;
    }
    if (phy_id_valid(self->id1, self->id2) == 0) {
        g_bsl_last_error = BSL_ERR_ETH_PHY;
        return (int)BSL_ERR_ETH_PHY;
    }
    return (int)BSL_OK;
}

uint32_t bsl_eth_mdio_errors(bsl_eth_handle_t self)
{
    if (self == 0) {
        return 0U;
    }
    return self->mdio_errors;
}
