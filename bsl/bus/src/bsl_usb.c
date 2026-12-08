/* USB OTG（HS 核 + 片内 FS PHY）：bsl_usb.c
 *
 * 关键实现点：
 * 1. 板上两根 USB 线走的是 OTG_HS（PB14/PB15），不是 OTG_FS（PA11/PA12）。
 *    用 FS 核会一声不响，症状是"寄存器都对、插线没反应"。
 * 2. FS 串行 PHY 必须 `GUSBCFG.PHYIF = 0`；HS 的 ULPI 模式会让 GUSBCFG 的
 *    PHY 选择位去等 ULPI 时钟，本板没有 ULPI 器件，会一直等不到。
 * 3. VBUS 感知脚 PB13 被 NAND R/B 与 WIFI_EN 占着 → `GUSBCFG.NOVBUSSENS = 1`，
 *    插拔改看 `GOTGCTL.BSVLD`（B-session valid）。
 * 4. 软连接 `DCTL.SDIS = 0` 之后 D+ 上拉才有效；在此之前主机看不到设备。
 */

#include "bsl_usb.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"

#include "stm32f4xx_hal.h"

#include <stddef.h>
#include <stdint.h>

#define USB_BASE_ADDR 0x40040000UL
#define USB_NODE_COMPATIBLE "brd,usb-otg-hs"

/* 核心软复位后 AHBIDL 置位才算总线空闲；10 万次轮询只防"时钟没开"把调用方卡死。 */
#define USB_RESET_GUARD 100000UL

struct bsl_usb_dev {
    uint8_t ready;
    uint8_t mode;          /* 0 = 未定，1 = device，2 = host */
    int8_t link;           /* BSL_USB_LINK_* */
    uint32_t resets;
    uint32_t enums;
    uint32_t suspends;
};

static struct bsl_usb_dev s_dev;
static USB_OTG_GlobalTypeDef *s_otg;
static USB_OTG_DeviceTypeDef *s_otg_dev;
static uint8_t s_inited;

#if defined(BSL_USB_SOFT_RESET)
static int usb_wait_reset(void)
{
    uint32_t guard = USB_RESET_GUARD;

    /* CSRST 自清为 0 才算复位真的结束。只等 AHBIDL 是错的：复位刚发起时总线
     * 还没开始忙，AHBIDL 本来就是 1，会立刻返回，后面的 GUSBCFG/DCFG 写入
     * 全被复位过程吞掉（V268 上板实测：GUSBCFG.TRDT 读回 0、DCFG 读回 0）。 */
    while (guard-- != 0U) {
        if ((s_otg->GRSTCTL & (USB_OTG_GRSTCTL_CSRST |
                              USB_OTG_GRSTCTL_AHBIDL)) ==
            USB_OTG_GRSTCTL_AHBIDL) {
            return 0;
        }
    }
    return -1;
}
#endif

bsl_usb_handle_t bsl_usb_open(unsigned index)
{
    if (index != 0U) {
        return 0;
    }
    return &s_dev;
}

int bsl_usb_handle_init(bsl_usb_handle_t self)
{
    bsl_fdt_node_t node;
    uint32_t base = 0U;
    uint32_t cfg;
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (s_inited != 0U && self->ready != 0U) {
        return (int)BSL_OK;
    }
    self->ready = 0U;
    self->mode = 0U;
    self->link = BSL_USB_LINK_NONE;

    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return rc;
    }
    node = bsl_fdt_find(USB_NODE_COMPATIBLE, 0U);
    if (node == NULL || bsl_fdt_prop_u32(node, "reg", &base) == 0 ||
        base != USB_BASE_ADDR) {
        g_bsl_last_error = BSL_ERR_USB_NODE;
        return (int)BSL_ERR_USB_NODE;
    }

    s_otg = (USB_OTG_GlobalTypeDef *)base;
    s_otg_dev = (USB_OTG_DeviceTypeDef *)((uintptr_t)base + 0x800U);

    __HAL_RCC_USB_OTG_HS_CLK_ENABLE();

    /* 先软复位核心，再配 GUSBCFG。顺序反过来是本轮踩过的坑：软复位会把
     * GUSBCFG 里除 FDMOD 之外的可写位还原，写在复位前等于白写。
     * 另外本板上 CSRST 置 1 后从不自清（V269/V270 用 DAP 连续读 40 次全是
     * 0x80000001，写 0 也清不掉），所以复位做成"尽力而为"：等不到就继续，
     * 靠芯片上电/系统复位留下的复位态，避免一置位就把核心锁死在复位里。 */
#if defined(BSL_USB_SOFT_RESET)
    s_otg->GRSTCTL |= USB_OTG_GRSTCTL_CSRST;
    (void)usb_wait_reset();
#endif

    /* FS 串行 PHY：PHYSEL=0；FDMOD=1 强制设备角色；TRDT=9（HCLK 168 MHz 下
     * 数据线 turnaround，与 HAL 对 FS 串行 PHY 取的 9 一致）。 */
    cfg = s_otg->GUSBCFG;
    cfg &= ~(USB_OTG_GUSBCFG_PHYSEL | USB_OTG_GUSBCFG_FHMOD |
             USB_OTG_GUSBCFG_TRDT_Msk);
    cfg |= USB_OTG_GUSBCFG_FDMOD | (9UL << USB_OTG_GUSBCFG_TRDT_Pos);
    s_otg->GUSBCFG = cfg;

    /* 供电与 VBUS 感知：PWRDWN 必须清 0，否则 PHY 一直在掉电态。 */
    s_otg->GCCFG &= ~(USB_OTG_GCCFG_PWRDWN | USB_OTG_GCCFG_VBUSASEN |
                      USB_OTG_GCCFG_VBUSBSEN);
    s_otg->GCCFG |= USB_OTG_GCCFG_NOVBUSSENS;

    bsl_gpio_alternate(GPIOB, 14U, GPIO_AF12_OTG_HS_FS, GPIO_NOPULL,
                       GPIO_SPEED_FREQ_VERY_HIGH);
    bsl_gpio_alternate(GPIOB, 15U, GPIO_AF12_OTG_HS_FS, GPIO_NOPULL,
                       GPIO_SPEED_FREQ_VERY_HIGH);

    /* 设备侧：全速（48 MHz PHY 时钟 ÷ 4）、地址 0、不软断开 → D+ 上拉生效。 */
    s_otg_dev->DCFG = (3U << USB_OTG_DCFG_DSPD_Pos);
    s_otg_dev->DCTL &= ~USB_OTG_DCTL_SDIS;

    /* 轮询式驱动：不开任何中断，进函数前把挂起的标志清干净。 */
    s_otg->GAHBCFG = 0U;
    s_otg->GINTSTS = 0xFFFFFFFFU;

    self->ready = 1U;
    self->mode = 1U;
    s_inited = 1U;
    return (int)BSL_OK;
}

const char *bsl_usb_handle_label(bsl_usb_handle_t self)
{
    static const char *label = "OTG_HS_FS";

    if (self == 0 || self->ready == 0U) {
        return "-";
    }
    return label;
}

const char *bsl_usb_handle_core_text(bsl_usb_handle_t self)
{
    static const char *text = "otg-hs:fs-phy";

    if (self == 0 || self->ready == 0U) {
        return "none";
    }
    /* 读回 GUSBCFG：PHYSEL 必须是 0（FS 串行），FDMOD 必须是 1（设备）。 */
    if ((s_otg->GUSBCFG & USB_OTG_GUSBCFG_PHYSEL) != 0U) {
        return "otg-hs:ulpi";
    }
    return text;
}

const char *bsl_usb_handle_mode_text(bsl_usb_handle_t self)
{
    if (self == 0 || self->ready == 0U) {
        return "none";
    }
    /* CMOD：0 = 设备，1 = 主机（核心自己切，不认我们写的 FDMOD 之外的状态）。 */
    if ((s_otg->GINTSTS & USB_OTG_GINTSTS_CMOD) != 0U) {
        return "host";
    }
    return "device";
}

int bsl_usb_handle_poll(bsl_usb_handle_t self)
{
    uint32_t sts;
    uint32_t otg;
    int link;

    if (self == 0 || self->ready == 0U) {
        return BSL_USB_LINK_NONE;
    }

    /* 先读 GINTSTS 再整块清：这里不细分事件，只用三个计数留证据。 */
    sts = s_otg->GINTSTS;
    if (sts == 0U) {
        /* 没有事件也要看 B-session：插线这件事本身不一定产生中断。 */
    }
    if ((sts & USB_OTG_GINTSTS_USBRST) != 0U) {
        self->resets++;
    }
    if ((sts & USB_OTG_GINTSTS_ENUMDNE) != 0U) {
        self->enums++;
    }
    if ((sts & USB_OTG_GINTSTS_USBSUSP) != 0U) {
        self->suspends++;
    }
    if (sts != 0U) {
        s_otg->GINTSTS = sts;
    }

    otg = s_otg->GOTGCTL;
    if ((otg & USB_OTG_GOTGCTL_BSVLD) == 0U &&
        (otg & USB_OTG_GOTGCTL_ASVLD) == 0U) {
        link = BSL_USB_LINK_NONE;
    } else if (self->enums != 0U) {
        link = BSL_USB_LINK_ENUMERATED;
    } else if (self->resets != 0U) {
        link = BSL_USB_LINK_RESET;
    } else {
        link = BSL_USB_LINK_CABLE;
    }
    self->link = (int8_t)link;
    return link;
}

const char *bsl_usb_handle_state_text(bsl_usb_handle_t self, int link)
{
    (void)self;
    switch (link) {
    case BSL_USB_LINK_CABLE:
        return "cable";
    case BSL_USB_LINK_RESET:
        return "reset";
    case BSL_USB_LINK_ENUMERATED:
        return "enumerated";
    default:
        return "no-cable";
    }
}

int bsl_usb_handle_self_test(bsl_usb_handle_t self)
{
    uint32_t cfg;

    if (self == 0 || self->ready == 0U) {
        return (int)BSL_ERR_USB_NOT_READY;
    }
    cfg = s_otg->GUSBCFG;
    if ((cfg & USB_OTG_GUSBCFG_FDMOD) == 0U ||
        (cfg & USB_OTG_GUSBCFG_PHYSEL) != 0U) {
        g_bsl_last_error = BSL_ERR_USB_CORE;
        return (int)BSL_ERR_USB_CORE;
    }
    if ((s_otg->GRSTCTL & USB_OTG_GRSTCTL_AHBIDL) == 0U) {
        g_bsl_last_error = BSL_ERR_USB_CORE;
        return (int)BSL_ERR_USB_CORE;
    }
    return (int)BSL_OK;
}

uint32_t bsl_usb_reset_count(bsl_usb_handle_t self)
{
    return (self == 0) ? 0U : self->resets;
}

uint32_t bsl_usb_enum_count(bsl_usb_handle_t self)
{
    return (self == 0) ? 0U : self->enums;
}

uint32_t bsl_usb_suspend_count(bsl_usb_handle_t self)
{
    return (self == 0) ? 0U : self->suspends;
}
