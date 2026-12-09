/* USB OTG 功能层：fml_usb.c
 * 把 bsl_usb 的核心/线缆状态摊成 VFS 节点（挂在 /dev/usb 下）。
 * 这一层只回答"这个口通不通"：插了没有、主机发过复位没有、枚举握手到没到。
 * 设备类（HID/CDC/MSC）不在这里——那要有描述符和端点状态机。
 */

#include "fml_usb.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_usb.h"

#include <stdint.h>

struct fml_usb_dev {
    bsl_usb_handle_t bsl;
    uint8_t ready;
};

static struct fml_usb_dev s_fml_usb_dev = {
    0, 0U,
};

static const char *usb_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_USB_NODE:
        return "no usb node, or reg not 0x40040000";
    case (int)BSL_ERR_USB_CORE:
        return "otg-hs core not in fs-phy device mode";
    case (int)BSL_ERR_USB_NOT_READY:
        return "core reset never reached aibidle";
    default:
        return "init failed";
    }
}

static const char *usb_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_USB_NODE:
        return "absent:bad-dtb-node";
    case (int)BSL_ERR_USB_CORE:
        return "absent:bad-core";
    default:
        return "absent:io";
    }
}

static int fml_usb_dev_init(fml_usb_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_usb_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = bsl_usb_handle_init(self->bsl);
    self->ready = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

static int fml_usb_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_usb_handle_t self = (fml_usb_handle_t)ctx;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state：核心在不在（插拔状态看 conn） */
        rc = fml_usb_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, usb_absent_reason(rc));
        }
        return fml_vfs_util_text(buf, cap, "present");

    case 1: { /* conn：读一次核心事件，回当前连接状态 */
        int link;

        rc = fml_usb_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        link = bsl_usb_handle_poll(self->bsl);
        return fml_vfs_util_text(buf, cap, bsl_usb_handle_state_text(self->bsl, link));
    }

    case 2: /* core：核心形态（fs-phy / ulpi / none） */
        rc = fml_usb_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_text(buf, cap, bsl_usb_handle_core_text(self->bsl));

    case 3: /* selftest：核心可写且停在 FS 串行设备模式 */
        return fml_vfs_util_u32(buf, cap, (uint32_t)fml_usb_selftest());

    case 4: { /* stats：三个事件计数，打一行"reset enum suspend" */
        char val[16];

        rc = fml_usb_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        (void)fml_vfs_util_u32(buf, cap, bsl_usb_reset_count(self->bsl));
        (void)fml_vfs_util_append(buf, cap, " ");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_usb_enum_count(self->bsl));
        (void)fml_vfs_util_append(buf, cap, val);
        (void)fml_vfs_util_append(buf, cap, " ");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_usb_suspend_count(self->bsl));
        return fml_vfs_util_append(buf, cap, val);
    }

    case 5: /* label：证明找对了节点，也说明用的是哪套核 */
        rc = fml_usb_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_text(buf, cap, bsl_usb_handle_label(self->bsl));

    case 6: /* mode：核心自报的角色（device / host），与 FDMOD 读回互证 */
        rc = fml_usb_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_text(buf, cap, bsl_usb_handle_mode_text(self->bsl));

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_usb_vfs_nodes[] = {
    {"/dev/usb/state", "r", "present | absent:reason",
     fml_usb_vfs_read, 0, &s_fml_usb_dev, 0, 89},
    {"/dev/usb/conn", "r", "no-cable | cable | reset | enumerated",
     fml_usb_vfs_read, 0, &s_fml_usb_dev, 1, 90},
    {"/dev/usb/core", "r", "otg-hs:fs-phy",
     fml_usb_vfs_read, 0, &s_fml_usb_dev, 2, 91},
    {"/dev/usb/selftest", "r", "1=core writable in fs-phy device mode",
     fml_usb_vfs_read, 0, &s_fml_usb_dev, 3, 92},
    {"/dev/usb/stats", "r", "reset enum suspend",
     fml_usb_vfs_read, 0, &s_fml_usb_dev, 4, 93},
    {"/dev/usb/label", "r", "dtb label, e.g. OTG_HS_FS",
     fml_usb_vfs_read, 0, &s_fml_usb_dev, 5, 94},
    {"/dev/usb/mode", "r", "device | host（核心 CMOD 自报）",
     fml_usb_vfs_read, 0, &s_fml_usb_dev, 6, 95},
};

static void __attribute__((constructor)) fml_usb_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_usb_vfs_nodes) /
                               sizeof(s_fml_usb_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_usb_vfs_nodes[i]);
    }
}

static int fml_usb_node_init(void *data)
{
    (void)data;
    (void)fml_usb_selftest();
    return 0;
}

static fml_node_t s_fml_usb_node = {
    "usb",
    &s_fml_usb_dev,
    fml_usb_node_init,
    0,
};

static void __attribute__((constructor)) fml_usb_register_node_ctor(void)
{
    fml_usb_register_node();
}

fml_usb_handle_t fml_usb_open(void)
{
    const fml_node_t *node;

    fml_usb_register_node();
    node = fml_core_find_node("usb");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_usb_handle_t)node->data;
}

void fml_usb_register_node(void)
{
    (void)fml_core_register_node(&s_fml_usb_node);
}

int fml_usb_selftest(void)
{
    fml_usb_handle_t self = fml_usb_open();
    int rc;

    rc = fml_usb_dev_init(self);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, usb_err_text(rc));
        /* 口没插线不等于核心坏了：环境事实，不记成启动故障。 */
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    rc = bsl_usb_handle_self_test(self->bsl);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, usb_err_text(rc));
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM, "otg-hs fs-phy, device mode");
    return 1;
}
