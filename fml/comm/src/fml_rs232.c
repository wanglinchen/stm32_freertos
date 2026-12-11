/* RS-232 功能层：fml_rs232.c
 * 把 bsl_rs232 的通道摊成 VFS 节点（挂在 /dev/rs232 下）。
 * 只回答"在不在、波特率、回环通不通"；帧格式与业务协议留给上层。
 */

#include "fml_rs232.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_rs232.h"

#include <stdint.h>

struct fml_rs232_dev {
    bsl_rs232_handle_t bsl;
    uint8_t ready;
};

static struct fml_rs232_dev s_fml_rs232_dev = {
    0, 0U,
};

static const char *rs232_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_RS232_NODE:
        return "no rs232 node, or pins/reg not matching J59/J70";
    case (int)BSL_ERR_RS232_NOT_READY:
        return "console not ready";
    case (int)BSL_ERR_RS232_DISABLED:
        return "rs232 disabled in dtb (pc7 belongs to lcd g6)";
    case (int)BSL_ERR_RS232_ECHO:
        return "hdsel echo failed";
    default:
        return "init failed";
    }
}

static const char *rs232_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_RS232_NODE:
        return "absent:bad-dtb-node";
    case (int)BSL_ERR_RS232_NOT_READY:
        return "absent:not-ready";
    case (int)BSL_ERR_RS232_DISABLED:
        return "absent:disabled";
    default:
        return "absent:io";
    }
}

static int fml_rs232_dev_init(fml_rs232_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_rs232_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = bsl_rs232_handle_init(self->bsl);
    self->ready = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

static int fml_rs232_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_rs232_handle_t self = (fml_rs232_handle_t)ctx;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state */
        rc = fml_rs232_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, rs232_absent_reason(rc));
        }
        return fml_vfs_util_text(buf, cap, "present");

    case 1: /* baud：真实写进 BRR 的那个值，不是 DTS 抄来的字面量 */
        rc = fml_rs232_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap, bsl_rs232_handle_baud(self->bsl));

    case 2: /* label：DTS 给的名字，证明找对了节点 */
        rc = fml_rs232_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_text(buf, cap, bsl_rs232_handle_label(self->bsl));

    case 3: /* selftest：每次读都真跑一遍 HDSEL 回环 */
        return fml_vfs_util_u32(buf, cap, (uint32_t)fml_rs232_selftest());

    case 4: { /* rx：取一个字节，按两位十六进制给；没数据就是 empty */
        char c = 0;
        int got;

        rc = fml_rs232_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        got = bsl_rs232_handle_read_byte(self->bsl, &c);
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

    case 5: { /* stats：环溢出/校验错/发送丢弃，三个数一次给全 */
        char val[12];

        rc = fml_rs232_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        (void)fml_vfs_util_text(buf, cap, "rx_dropped=");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_rs232_rx_dropped(self->bsl));
        (void)fml_vfs_util_append(buf, cap, val);
        (void)fml_vfs_util_append(buf, cap, " rx_errors=");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_rs232_rx_errors(self->bsl));
        (void)fml_vfs_util_append(buf, cap, val);
        (void)fml_vfs_util_append(buf, cap, " tx_dropped=");
        (void)fml_vfs_util_u32(val, sizeof(val), bsl_rs232_tx_dropped(self->bsl));
        return fml_vfs_util_append(buf, cap, val);
    }

    default:
        return -1;
    }
}

static int fml_rs232_vfs_write(void *ctx, int arg, const char *value)
{
    fml_rs232_handle_t self = (fml_rs232_handle_t)ctx;
    int len = 0;
    int rc;

    if (self == 0 || value == 0 || arg != 0) {
        return -1;
    }
    rc = fml_rs232_dev_init(self);
    if (rc != (int)BSL_OK) {
        return -1;
    }
    while (value[len] != '\0') {
        len++;
    }
    if (len == 0) {
        return 0;
    }
    /* 写多少算多少：返回"整串都进了 TX 环"才报成功，与 /dev 上空写一致。 */
    return (bsl_rs232_handle_write(self->bsl, value, len) == len) ? 0 : -1;
}

static const fml_vfs_node_t s_fml_rs232_vfs_nodes[] = {
    {"/dev/rs232/state", "r", "present | absent:reason",
     fml_rs232_vfs_read, 0, &s_fml_rs232_dev, 0, 61},
    {"/dev/rs232/baud", "r", "bit/s, e.g. 115200",
     fml_rs232_vfs_read, 0, &s_fml_rs232_dev, 1, 62},
    {"/dev/rs232/label", "r", "dtb label, e.g. USART6_RS232",
     fml_rs232_vfs_read, 0, &s_fml_rs232_dev, 2, 63},
    {"/dev/rs232/selftest", "r", "1=ok (hdsel internal echo)",
     fml_rs232_vfs_read, 0, &s_fml_rs232_dev, 3, 64},
    {"/dev/rs232/rx", "r", "one byte as hex, or empty",
     fml_rs232_vfs_read, 0, &s_fml_rs232_dev, 4, 65},
    {"/dev/rs232/stats", "r", "rx_dropped / rx_errors / tx_dropped",
     fml_rs232_vfs_read, 0, &s_fml_rs232_dev, 5, 66},
    {"/dev/rs232/tx", "w", "write bytes out of DB9",
     fml_rs232_vfs_read, fml_rs232_vfs_write, &s_fml_rs232_dev, 0, 67},
};

static void __attribute__((constructor)) fml_rs232_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_rs232_vfs_nodes) /
                               sizeof(s_fml_rs232_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_rs232_vfs_nodes[i]);
    }
}

static int fml_rs232_node_init(void *data)
{
    (void)data;
    (void)fml_rs232_selftest();
    return 0;
}

static fml_node_t s_fml_rs232_node = {
    "rs232",
    &s_fml_rs232_dev,
    fml_rs232_node_init,
    0,
};

static void __attribute__((constructor)) fml_rs232_register_node_ctor(void)
{
    fml_rs232_register_node();
}

fml_rs232_handle_t fml_rs232_open(void)
{
    const fml_node_t *node;

    fml_rs232_register_node();
    node = fml_core_find_node("rs232");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_rs232_handle_t)node->data;
}

void fml_rs232_register_node(void)
{
    (void)fml_core_register_node(&s_fml_rs232_node);
}

/* 启动自检：HDSEL 回环发 "RS232" 再收回。
 * 这一步同时证明三件事：DTB 找对节点（引脚/基址与描述符一致）、GPIO 复用
 * 配上了、BRR 算对了（波特率错时收回的字节会错位）。
 *
 * V383 上板更正：F4 把 TX 脚配成 AF 输出后输入通路断开，HDSEL 在**没有外部短接**时
 * 收不到自己发的字节（实测 echo failed）。所以自检失败不再按 ERROR 记，
 * 只说明"要外部 PC6↔PC7 / DB9 2-3 短接才能验回环"，本口按 待验证 处理。 */
int fml_rs232_selftest(void)
{
    fml_rs232_handle_t self = fml_rs232_open();
    int rc;

    rc = fml_rs232_dev_init(self);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, rs232_err_text(rc));
        /* 可选外设不在板是事实，不是本次启动的故障（同 mag/als/flash/audio）。 */
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    rc = bsl_rs232_handle_self_test(self->bsl);
    if (rc == (int)BSL_ERR_RS232_ECHO) {
        /* 已知限制：单线自环不成立，接上外部短接再复测 */
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM,
                         "usart6 present, echo needs ext tx-rx loop");
        return 0;
    }
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM, rs232_err_text(rc));
        return 0;
    }
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM, "usart6 pc6/pc7 echo ok");
    return 1;
}
