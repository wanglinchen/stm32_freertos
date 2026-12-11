/* 以太网 PHY 功能层：fml_eth.c
 * 把 bsl_eth 的 SMI 读数摊成 VFS 节点（挂在 /dev/eth 下）。
 * 节点只读：这一层不打开自协商之外的东西，也不碰 MAC 的收发路径。
 */

#include "fml_eth.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_eth.h"

#include <stdint.h>

struct fml_eth_dev {
    bsl_eth_handle_t bsl;
    uint8_t ready;
};

static struct fml_eth_dev s_fml_eth_dev = {
    0, 0U,
};

static const char *eth_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_ETH_NODE:
        return "no eth node, or reg not 0x40028000";
    case (int)BSL_ERR_ETH_PHY:
        return "no lan8720a on mdio (addr 0/1 both silent)";
    case (int)BSL_ERR_ETH_NOT_READY:
        return "phy channel not ready";
    default:
        return "init failed";
    }
}

static const char *eth_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_ETH_NODE:
        return "absent:bad-dtb-node";
    case (int)BSL_ERR_ETH_PHY:
        return "absent:no-phy";
    default:
        return "absent:io";
    }
}

static int fml_eth_dev_init(fml_eth_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_eth_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = bsl_eth_handle_init(self->bsl);
    self->ready = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

static int fml_eth_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_eth_handle_t self = (fml_eth_handle_t)ctx;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state */
        rc = fml_eth_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, eth_absent_reason(rc));
        }
        return fml_vfs_util_text(buf, cap, "present");

    case 1: { /* phy：地址 + ID 一次给全，省两次 cat */
        char id[20];
        char val[12];

        rc = fml_eth_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        (void)fml_vfs_util_text(buf, cap, "addr=");
        (void)fml_vfs_util_u32(val, sizeof(val),
                               (uint32_t)bsl_eth_handle_phy_addr(self->bsl));
        (void)fml_vfs_util_append(buf, cap, val);
        (void)fml_vfs_util_append(buf, cap, " id=");
        bsl_eth_handle_id_text(self->bsl, id, sizeof(id));
        return fml_vfs_util_append(buf, cap, id);
    }

    case 2: { /* link：up/down/unknown（unknown = MDIO 读失败） */
        int link;

        rc = fml_eth_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        link = bsl_eth_handle_link(self->bsl);
        if (link < 0) {
            return fml_vfs_util_text(buf, cap, "unknown");
        }
        return fml_vfs_util_text(buf, cap, (link != 0) ? "up" : "down");
    }

    case 3: { /* speed：100m-fd / 100m-hd / 10m-fd / 10m-hd / unknown */
        char text[12];

        rc = fml_eth_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        bsl_eth_handle_speed_text(self->bsl, text, sizeof(text));
        return fml_vfs_util_text(buf, cap, text);
    }

    case 4: /* selftest：每次读都重判一次 ID（PHY 掉电会变回 0） */
        return fml_vfs_util_u32(buf, cap, (uint32_t)fml_eth_selftest());

    case 5: { /* stats：SMI 超时/无应答累计 + MAC 内部环回结论
               * 即使 PHY 不在也照样跑环回：这是"没有网线能不能验到东西"的答案。 */
        char lp[24];
        char num[12];

        (void)fml_eth_dev_init(self);
        (void)bsl_eth_handle_mac_loopback(self->bsl);
        bsl_eth_loopback_text(self->bsl, lp, sizeof(lp));
        (void)fml_vfs_util_text(buf, cap, "mdio_errors=");
        (void)fml_vfs_util_u32(num, sizeof(num), bsl_eth_mdio_errors(self->bsl));
        (void)fml_vfs_util_append(buf, cap, num);
        (void)fml_vfs_util_append(buf, cap, " lp=");
        return fml_vfs_util_append(buf, cap, lp);
    }

    case 6: /* label：DTB 给的名字，证明找对了节点 */
        rc = fml_eth_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_text(buf, cap, bsl_eth_handle_label(self->bsl));

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_eth_vfs_nodes[] = {
    {"/dev/eth/state", "r", "present | absent:reason",
     fml_eth_vfs_read, 0, &s_fml_eth_dev, 0, 82},
    {"/dev/eth/phy", "r", "addr=N id=0x0007:0xc0f1",
     fml_eth_vfs_read, 0, &s_fml_eth_dev, 1, 83},
    {"/dev/eth/link", "r", "up | down | unknown",
     fml_eth_vfs_read, 0, &s_fml_eth_dev, 2, 84},
    {"/dev/eth/speed", "r", "100m-fd | 100m-hd | 10m-fd | 10m-hd | unknown",
     fml_eth_vfs_read, 0, &s_fml_eth_dev, 3, 85},
    {"/dev/eth/selftest", "r", "1=ok (lan8720a id on mdio)",
     fml_eth_vfs_read, 0, &s_fml_eth_dev, 4, 86},
    {"/dev/eth/stats", "r", "mdio_errors",
     fml_eth_vfs_read, 0, &s_fml_eth_dev, 5, 87},
    {"/dev/eth/label", "r", "dtb label, e.g. LAN8720A",
     fml_eth_vfs_read, 0, &s_fml_eth_dev, 6, 88},
};

static void __attribute__((constructor)) fml_eth_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_eth_vfs_nodes) /
                               sizeof(s_fml_eth_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_eth_vfs_nodes[i]);
    }
}

static int fml_eth_node_init(void *data)
{
    (void)data;
    (void)fml_eth_selftest();
    return 0;
}

static fml_node_t s_fml_eth_node = {
    "eth",
    &s_fml_eth_dev,
    fml_eth_node_init,
    0,
};

static void __attribute__((constructor)) fml_eth_register_node_ctor(void)
{
    fml_eth_register_node();
}

fml_eth_handle_t fml_eth_open(void)
{
    const fml_node_t *node;

    fml_eth_register_node();
    node = fml_core_find_node("eth");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_eth_handle_t)node->data;
}

void fml_eth_register_node(void)
{
    (void)fml_core_register_node(&s_fml_eth_node);
}

int fml_eth_selftest(void)
{
    fml_eth_handle_t self = fml_eth_open();
    int rc;

    rc = fml_eth_dev_init(self);
    if (rc != (int)BSL_OK) {
        int lp;

        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, eth_err_text(rc));
        /* PHY 不在板是硬件事实（没贴件 / 供电 / strap 地址），不记成启动故障。
         * 但 MAC 侧仍可自证：内部环回把帧从 TX 折回 RX，不需要网线也不需要 PHY。
         * 具体失败原因（无 DMA 时钟 / 收不到 / 长度 / 内容）读 /dev/eth/stats。 */
        lp = bsl_eth_handle_mac_loopback(self->bsl);
        fml_log_mod_puts((lp == 0) ? FML_LOG_LEVEL_INFO : FML_LOG_LEVEL_ERROR,
                         FML_LOG_SUB_COMM,
                         (lp == 0) ? "mac loopback pass, 64B tx->rx ok"
                                   : "mac loopback fail, see /dev/eth/stats");
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    rc = bsl_eth_handle_self_test(self->bsl);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, eth_err_text(rc));
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM, "lan8720a on mdio, smi ok");
    return 1;
}
