/* USB OTG（HS 核 + 片内 FS PHY，走 PB14/PB15）：bsl_usb.h
 *
 * 板级事实（底板原理图 Page 8，USB Device 段 + 引脚表）：
 *   micro-USB（J83）→ OTG1_DN = PB14（AF12 USB_OTG_HS_DM）、OTG1_DP = PB15（AF12 USB_OTG_HS_DP），
 *   ID = PB12（AF12 USB_OTG_HS_ID）；USB HOST 的 A 口（P2）与 OTG1 共用同两根线（HOST_DN/HOST_DP
 *   就是 PB14/PB15，带 R231/R232 15 k 下拉，只在当主机时才有意义）。
 *   注意：板上没有走 PA11/PA12 的 OTG_FS——PA11/PA12 在 pinmap 里是液晶 R4/R5。
 *   所以本驱动用 **OTG_HS 核 + 片内 FS 串行 PHY（PHYIF=0）**，不是 FS 核。
 *   VBUS 感知脚 PB13 同时是 NAND 的 R/B 与 WIFI_EN，被那两路占着，
 *   因此这里置 GCCFG.NOVBUSSENS=1，不靠 VBUS 脚判断插拔，改看 B-session valid。
 *
 * 本层只做"能证明线插上了"的那一段：核心时钟、FS 串行 PHY、软连接（D+ 上拉）、
 * 以及 USBRST / ENUMDNE / USBSUSP 三个事件计数。真正的设备类（HID/CDC/MSC）
 * 不进这一层——那需要描述符与端点状态机，和"板子上这个口通不通"是两件事。
 *
 * 本层不 include fml / osl。
 */

#ifndef BSL_USB_H
#define BSL_USB_H

#include <stdint.h>

typedef struct bsl_usb_dev *bsl_usb_handle_t;

/* 连接状态：poll 一次返回值，也用来给节点出文本。 */
enum {
    BSL_USB_LINK_NONE = 0,     /* 没有 B-session（线没插 / 没上电） */
    BSL_USB_LINK_CABLE = 1,    /* 有 B-session，主机还没发复位 */
    BSL_USB_LINK_RESET = 2,    /* 收到过 USBRST，还没走完枚举 */
    BSL_USB_LINK_ENUMERATED = 3 /* 收到过 ENUMDNE */
};

bsl_usb_handle_t bsl_usb_open(unsigned index);

/* 校验 DTB、开 OTGHS 时钟、配 PB14/PB15 为 AF12、核心软复位、FS 串行 PHY + 设备模式软连接。 */
int bsl_usb_handle_init(bsl_usb_handle_t self);

const char *bsl_usb_handle_label(bsl_usb_handle_t self);

/* 核心形态文本，例如 "otg-hs:fs-phy"；未初始化给 "none"。 */
const char *bsl_usb_handle_core_text(bsl_usb_handle_t self);

/* 读一次 GINTSTS/GOTGCTL 并清中断标志，返回当前连接状态（BSL_USB_LINK_*）。 */
int bsl_usb_handle_poll(bsl_usb_handle_t self);

/* 状态文本："no-cable" / "cable" / "reset" / "enumerated"。 */
const char *bsl_usb_handle_state_text(bsl_usb_handle_t self, int link);

/* 当前模式文本："device" / "host" / "none"。 */
const char *bsl_usb_handle_mode_text(bsl_usb_handle_t self);

/* 自检：核心能软复位到 AHBIDL，且 GUSBCFG 读回 FDMOD=1、PHYSEL=0。
 * 这一条同时证明 OTGHS 时钟、PB14/PB15 复用与核心寄存器可写。 */
int bsl_usb_handle_self_test(bsl_usb_handle_t self);

/* 三个事件累计：USBRST / ENUMDNE / USBSUSP，给 /dev/usb/stats 用。 */
uint32_t bsl_usb_reset_count(bsl_usb_handle_t self);
uint32_t bsl_usb_enum_count(bsl_usb_handle_t self);
uint32_t bsl_usb_suspend_count(bsl_usb_handle_t self);

#endif /* BSL_USB_H */
