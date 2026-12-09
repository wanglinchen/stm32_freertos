/* RS-485 功能层：fml_rs485.c
 * 把 bsl_rs485 的半双工通道摊成 VFS 节点（挂在 /dev/rs485 下）。
 * 只回答"在不在、波特率、方向脚、这趟发送是否上了线"；帧格式与协议留给上层。
 */

#include "fml_rs485.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_rs485.h"

#include <stdint.h>

struct fml_rs485_dev {
    bsl_rs485_handle_t bsl;
    uint8_t ready;
};

static struct fml_rs485_dev s_fml_rs485_dev = {
    0, 0U,
};

static const char *rs485_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_RS485_NODE:
        return "no rs485 node (status disabled?), or pins/de not PB8+PD5/PD6";
    case (int)BSL_ERR_RS485_NOT_READY:
        return "channel not ready";
    case (int)BSL_ERR_RS485_TX:
        return "tx not completed (txe/tc timeout)";
    default:
        return "init failed";
    }
}

static const char *rs485_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_RS485_NODE:
        return "absent:bad-dtb-node";
    case (int)BSL_ERR_RS485_NOT_READY:
        return "absent:not-ready";
    default:
        return "absent:io";
    }
}

static int fml_rs485_dev_init(fml_rs485_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_rs485_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = bsl_rs485_handle_init(self->bsl);
    self->ready = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

static int fml_rs485_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_rs485_handle_t self = (fml_rs485_handle_t)ctx;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state */
        rc = fml_rs485_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, rs485_absent_reason(rc));
        }
        return fml_vfs_util_text(buf, cap, "present");

    case 1: /* baud：真实写进 BRR 的那个值，不是 DTS 抄来的字面量 */
        rc = fml_rs485_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap, bsl_rs485_handle_baud(self->bsl));

    case 2: /* label：DTS 给的名字，证明找对了节点 */
        rc = fml_rs485_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_text(buf, cap, bsl_rs485_handle_label(self->bsl));

    case 3: /* de：1 = 正在驱动总线，0 = 接收（idle 常态） */
        rc = fml_rs485_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap, bsl_rs485_handle_de(self->bsl));

    case 4: /* selftest：每次读都真跑一趟 DE 抬发 + TC */
        return fml_vfs_util_u32(buf, cap, (uint32_t)fml_rs485_selftest());

    case 5: { /* rx：取一个字节，按两位十六进制给；没数据就是 empty */
        char c = 0;
        int got;

        rc = fml_rs485_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        got = bsl_rs485_handle_read_byte(self->bsl, &c);
        if (got <= 0) {
            return fml_vfs_util_text(buf, cap, "empty");
        }
        {
            static const char hex[] = "0123456789abcdef";
            char pair[3];

            pair[0] = hex[((unsigned char)c >> 4) & 0xFU];
            pair[1] = hex[(unsigned char)c & 0xFU];
            pair[2] = '\0';
            return fml_vfs_util_text(buf, cap, pair);
        }
    }

    case 6: { /* stats：环溢出/帧错/发送丢弃，三个数一次给全 */
        char val[12];

        rc = fml_rs485_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        (void)fml_vfs_util_text(buf, cap, "rx_dropped=");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_rs485_rx_dropped(self->bsl));
        (void)fml_vfs_util_append(buf, cap, val);
        (void)fml_vfs_util_append(buf, cap, " rx_errors=");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_rs485_rx_errors(self->bsl));
        (void)fml_vfs_util_append(buf, cap, val);
        (void)fml_vfs_util_append(buf, cap, " tx_dropped=");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_rs485_tx_dropped(self->bsl));
        return fml_vfs_util_append(buf, cap, val);
    }

    default:
        return -1;
    }
}

static int fml_rs485_vfs_write(void *ctx, int arg, const char *value)
{
    fml_rs485_handle_t self = (fml_rs485_handle_t)ctx;
    int len = 0;
    int rc;
    int rc_tx;

    if (self == 0 || value == 0 || arg != 0) {
        return -1;
    }
    rc = fml_rs485_dev_init(self);
    if (rc != (int)BSL_OK) {
        return -1;
    }
    while (value[len] != '\0') {
        len++;
    }
    if (len == 0) {
        return 0;
    }
    /* 半双工写是同步的：返回 0 才代表整串真的移出到线上（含 TC）。 */
    rc_tx = bsl_rs485_handle_write(self->bsl, value, len);
    return (rc_tx == len) ? 0 : -1;
}

static const fml_vfs_node_t s_fml_rs485_vfs_nodes[] = {
    {"/dev/rs485/state", "r", "present | absent:reason",
     fml_rs485_vfs_read, 0, &s_fml_rs485_dev, 0, 74},
    {"/dev/rs485/baud", "r", "bit/s, e.g. 115200",
     fml_rs485_vfs_read, 0, &s_fml_rs485_dev, 1, 75},
    {"/dev/rs485/label", "r", "dtb label, e.g. USART2_RS485",
     fml_rs485_vfs_read, 0, &s_fml_rs485_dev, 2, 76},
    {"/dev/rs485/de", "r", "1=driving bus, 0=receiving",
     fml_rs485_vfs_read, 0, &s_fml_rs485_dev, 3, 77},
    {"/dev/rs485/selftest", "r", "1=ok (de raise + send + tc)",
     fml_rs485_vfs_read, 0, &s_fml_rs485_dev, 4, 78},
    {"/dev/rs485/rx", "r", "one byte as hex, or empty",
     fml_rs485_vfs_read, 0, &s_fml_rs485_dev, 5, 79},
    {"/dev/rs485/stats", "r", "rx_dropped / rx_errors / tx_dropped",
     fml_rs485_vfs_read, 0, &s_fml_rs485_dev, 6, 80},
    {"/dev/rs485/tx", "w", "write bytes onto A/B (half duplex, waits tc)",
     fml_rs485_vfs_read, fml_rs485_vfs_write, &s_fml_rs485_dev, 0, 81},
};

static void __attribute__((constructor)) fml_rs485_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_rs485_vfs_nodes) /
                               sizeof(s_fml_rs485_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_rs485_vfs_nodes[i]);
    }
}

static int fml_rs485_node_init(void *data)
{
    (void)data;
    (void)fml_rs485_selftest();
    return 0;
}

static fml_node_t s_fml_rs485_node = {
    "rs485",
    &s_fml_rs485_dev,
    fml_rs485_node_init,
    0,
};

static void __attribute__((constructor)) fml_rs485_register_node_ctor(void)
{
    fml_rs485_register_node();
}

fml_rs485_handle_t fml_rs485_open(void)
{
    const fml_node_t *node;

    fml_rs485_register_node();
    node = fml_core_find_node("rs485");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_rs485_handle_t)node->data;
}

void fml_rs485_register_node(void)
{
    (void)fml_core_register_node(&s_fml_rs485_node);
}

/* 启动自检：DE 抬发 "RS485" 再等 TC。
 * 证明 USART2 时钟/BRR/PD5 复用成立、DE 脚真能翻转、末位能移出；
 * 差动侧（A/B 是否通）取决于 J40 跳帽，不在这条自检里假报。 */
int fml_rs485_selftest(void)
{
    fml_rs485_handle_t self = fml_rs485_open();
    int rc;

    rc = fml_rs485_dev_init(self);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, rs485_err_text(rc));
        /* 可选外设不在板是事实（J40 默认不接 / status disabled），不是本次启动的故障。 */
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    rc = bsl_rs485_handle_self_test(self->bsl);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, rs485_err_text(rc));
        return 0;
    }
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM, "usart2 pd5/pd6 de=pb8 tc ok");
    return 1;
}
