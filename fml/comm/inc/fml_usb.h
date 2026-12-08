/* USB OTG 功能层：fml_usb.h
 * 把 bsl_usb 的核心与线缆状态摊成 VFS 节点（挂在 /dev/usb 下）。
 * 只回答"这个口通不通"：插了没有、收到过复位没有、枚举握手到没到；
 * 设备类（HID/CDC/MSC）与描述符不在本层，也不在本工程范围。
 */

#ifndef FML_USB_H
#define FML_USB_H

#include <stdint.h>

typedef struct fml_usb_dev *fml_usb_handle_t;

fml_usb_handle_t fml_usb_open(void);
void fml_usb_register_node(void);

/* 启动自检：核心能软复位到 AHBIDL、GUSBCFG 读回 FS 串行设备模式记 1，
 * 并打一行 [FML][usb]；没插线不是启动故障，失败时归零 g_bsl_last_error。 */
int fml_usb_selftest(void);

#endif /* FML_USB_H */
