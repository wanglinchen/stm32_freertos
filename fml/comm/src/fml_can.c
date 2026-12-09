/* CAN 功能层：fml_can.c
 * 把 bsl_can 的控制器能力摊成 VFS 节点（挂在 /dev/can 下）。
 * 不做报文调度、不做协议解析——本工程还没有 CAN 应用层（见 fml_can.h 头注释）。
 */

#include "fml_can.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_can.h"
#include "bsl_core.h"
#include "bsl_err.h"

#include <stdint.h>

struct fml_can_dev {
    bsl_can_handle_t bsl;
    uint8_t ready;
};

static struct fml_can_dev s_fml_can_dev = {
    0, 0U,
};

static const char *can_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_CAN_NODE:
        return "no can node in dtb";
    case (int)BSL_ERR_CAN_GPIO:
        return "rx/tx gpio parse failed";
    case (int)BSL_ERR_CAN_BITRATE:
        return "bitrate not divisible from APB1";
    case (int)BSL_ERR_CAN_TIMEOUT:
        return "INAK/RQCP timeout";
    default:
        return "init failed";
    }
}

static const char *can_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_CAN_NODE:
        return "absent:no-dtb-node";
    case (int)BSL_ERR_CAN_GPIO:
        return "absent:bad-pins";
    case (int)BSL_ERR_CAN_BITRATE:
        return "absent:bitrate";
    case (int)BSL_ERR_CAN_TIMEOUT:
        return "absent:timeout";
    case (int)BSL_ERR_CAN_NOT_READY:
        return "absent:not-ready";
    default:
        return "absent:io";
    }
}
static int fml_can_dev_init(fml_can_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_can_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_can_handle_init(self->bsl);
    self->ready = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

static int fml_can_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_can_handle_t self = (fml_can_handle_t)ctx;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state */
        rc = fml_can_dev_init(self);
        if (rc == (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "present");
        }
        /* 出不了初始化且 RX 是显性：不是驱动写错，是 PB8 被 RS-485 的 RE 网拉住。
         * 这条判据比 "timeout" 值钱——它把"要查什么"直接写进节点输出。 */
        if (rc == (int)BSL_ERR_CAN_TIMEOUT &&
            bsl_can_handle_rx_dominant(self->bsl) != 0) {
            return fml_vfs_util_text(buf, cap, "blocked:rx-held-dominant");
        }
        return fml_vfs_util_text(buf, cap, can_absent_reason(rc));

    case 1: /* bitrate */
        rc = fml_can_dev_init(self);
        /* 位定时是在"出初始化"之前写进 BTR 的，所以即使卡在出初始化，
         * 这个值仍然是真实写进寄存器的那个。 */
        if (bsl_can_handle_bitrate(self->bsl) == 0U) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap, bsl_can_handle_bitrate(self->bsl));

    case 2: /* loopback */
        if (fml_can_dev_init(self) != (int)BSL_OK &&
            bsl_can_handle_bitrate(self->bsl) == 0U) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)bsl_can_handle_is_loopback(self->bsl));

    case 3: /* selftest */
        return fml_vfs_util_u32(buf, cap, (uint32_t)fml_can_selftest());

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_can_vfs_nodes[] = {
    {"/dev/can/state", "r", "present | absent:reason",
     fml_can_vfs_read, 0, &s_fml_can_dev, 0, 51},
    {"/dev/can/bitrate", "r", "bit/s, e.g. 500000",
     fml_can_vfs_read, 0, &s_fml_can_dev, 1, 52},
    {"/dev/can/loopback", "r", "1 = loopback, 0 = normal",
     fml_can_vfs_read, 0, &s_fml_can_dev, 2, 53},
    {"/dev/can/selftest", "r", "1=ok",
     fml_can_vfs_read, 0, &s_fml_can_dev, 3, 54},
};

static void __attribute__((constructor)) fml_can_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_can_vfs_nodes) /
                               sizeof(s_fml_can_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_can_vfs_nodes[i]);
    }
}

static int fml_can_node_init(void *data)
{
    (void)data;
    (void)fml_can_selftest();
    return 0;
}

static fml_node_t s_fml_can_node = {
    "can",
    &s_fml_can_dev,
    fml_can_node_init,
    0,
};

static void __attribute__((constructor)) fml_can_register_node_ctor(void)
{
    fml_can_register_node();
}

fml_can_handle_t fml_can_open(void)
{
    const fml_node_t *node;

    fml_can_register_node();
    node = fml_core_find_node("can");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_can_handle_t)node->data;
}

void fml_can_register_node(void)
{
    (void)fml_core_register_node(&s_fml_can_node);
}

/* 回环自检：进 loopback → 发 0x123 / 8 字节 → 收回来逐字段比对 → 退回 normal。
 * 全程不占总线，所以即使 CAN_H/CAN_L 上什么都没接，也能证明位定时、邮箱、过滤器、
 * 收发路径成立；反过来，如果只接分析仪而控制器配错，这个自检也会失败。
 *
 * 本板例外：PB8 与 RS-485 的 RE 共网、常态被下拉 → 控制器停在初始化里出不来
 * （INAK 不落、SLAK 不落都是同一个原因：RX 上收不到 11 个隐性位）。这种情况
 * 回环也进不去，自检只能退到"寄存器层"报事实，不冒充总线上跑通。 */
int fml_can_selftest(void)
{
    fml_can_handle_t self = fml_can_open();
    bsl_can_frame_t tx;
    bsl_can_frame_t rx;
    uint32_t elapsed;
    int rc;
    int ok = 0;
    unsigned i;

    rc = fml_can_dev_init(self);
    if (rc == (int)BSL_ERR_CAN_TIMEOUT && bsl_can_handle_rx_dominant(self->bsl) != 0) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM,
                         "rx held dominant (pb8 shared with rs485-re), stuck in init");
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, can_err_text(rc));
        /* 可选器件不在板是事实，不是本次启动的故障（同 mag / als / flash / audio）。 */
        g_bsl_last_error = BSL_OK;
        return 0;
    }

    rc = (int)bsl_can_handle_set_loopback(self->bsl, 1);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, "loopback enter failed");
        return 0;
    }

    tx.id = 0x123U;
    tx.dlc = 8U;
    for (i = 0U; i < 8U; i++) {
        tx.data[i] = (uint8_t)(0xA0U + i);
    }
    /* 回环下发送与接收是同一个控制器，先发再收；收包前清掉上一次残留。 */
    rc = (int)bsl_can_handle_send(self->bsl, &tx);
    if (rc == (int)BSL_OK) {
        elapsed = 0U;
        while (elapsed < 64U) {
            rc = (int)bsl_can_handle_recv(self->bsl, &rx);
            if (rc == (int)BSL_OK) {
                break;
            }
            if (rc != (int)BSL_ERR_CAN_EMPTY) {
                break;
            }
            elapsed++;
        }
    }

    if (rc == (int)BSL_OK && rx.id == tx.id && rx.dlc == tx.dlc) {
        ok = 1;
        for (i = 0U; i < tx.dlc; i++) {
            if (rx.data[i] != tx.data[i]) {
                ok = 0;
                break;
            }
        }
    }
    if (ok == 0) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, "loopback frame mismatch");
    }

    (void)bsl_can_handle_set_loopback(self->bsl, 0);
    if (ok != 0) {
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM, "loopback 0x123 ok");
    }
    return ok;
}
