/* 三轴磁力计功能层：fml_mag.c
 * 把 bsl_hmc5883l 的寄存器事实摊成 VFS 节点（挂在 /dev/mag 下），不做航向解算、
 * 不做标定、不开采样任务（见 fml_mag.h 头注释）。
 */

#include "fml_mag.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_hmc5883l.h"

#include <stdint.h>

struct fml_mag_dev {
    bsl_hmc5883l_handle_t bsl;
    uint8_t ready;
};

static struct fml_mag_dev s_fml_mag_dev = {
    0, 0U,
};

static const char *mag_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_HMC_NODE:
        return "no node: not fitted";
    case (int)BSL_ERR_HMC_ID:
        return "id not H43: 0x1E is another chip";
    case (int)BSL_ERR_I2C_NACK:
        return "no ACK: absent";
    default:
        return "init failed";
    }
}

static int fml_mag_dev_init(fml_mag_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_hmc5883l_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_hmc5883l_handle_init(self->bsl);
    if (rc != (int)BSL_OK) {
        self->ready = 0U;
        return rc;
    }
    self->ready = 1U;
    return (int)BSL_OK;
}

/* ---- VFS 节点 ---- */

static int mag_append_hex(char *buf, unsigned cap, uint8_t value)
{
    static const char hex_digits[] = "0123456789ABCDEF";
    char text[3];

    text[0] = hex_digits[value >> 4];
    text[1] = hex_digits[value & 0x0FU];
    text[2] = '\0';
    return fml_vfs_util_append(buf, cap, text);
}

/* fml_vfs_util_u32 从 buf[0] 覆盖写，所以数字先落临时串再 append（同 fml_imu）。 */
static int mag_append_i16(char *buf, unsigned cap, int16_t value)
{
    char digits[8];
    int32_t magnitude = (int32_t)value;

    if (buf == 0 || cap == 0U) {
        return -1;
    }
    if (magnitude < 0) {
        magnitude = -magnitude;
        if (fml_vfs_util_append(buf, cap, "-") != 0) {
            return -1;
        }
    }
    if (fml_vfs_util_u32(digits, sizeof digits, (uint32_t)magnitude) != 0) {
        return -1;
    }
    return fml_vfs_util_append(buf, cap, digits);
}

static int mag_present(fml_mag_handle_t self)
{
    if (fml_mag_dev_init(self) != (int)BSL_OK) {
        return 0;
    }
    return (bsl_hmc5883l_handle_probe(self->bsl) == (int)BSL_OK) ? 1 : 0;
}

static int fml_mag_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_mag_handle_t self = (fml_mag_handle_t)ctx;
    int16_t field[3];
    uint8_t id[3];
    unsigned i;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* id：0x0A..0x0C 三字节拼成 "H43"；器件不在给 "-" */
        if (mag_present(self) == 0) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        if (bsl_hmc5883l_handle_id(self->bsl, id) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        buf[0] = '\0';
        /* 识别字节是可打印 ASCII（H43），能打印就直接打，否则退成十六进制。 */
        for (i = 0U; i < 3U; i++) {
            if (id[i] >= 0x20U && id[i] < 0x7FU) {
                char text[2];

                text[0] = (char)id[i];
                text[1] = '\0';
                if (fml_vfs_util_append(buf, cap, text) != 0) {
                    return -1;
                }
            } else {
                if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                    return -1;
                }
                if (mag_append_hex(buf, cap, id[i]) != 0) {
                    return -1;
                }
            }
        }
        return 0;

    case 1: /* field：芯片顺序 X / Z / Y 的原始 int16，空格分隔 */
        if (fml_mag_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (bsl_hmc5883l_handle_read_field(self->bsl, field) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        buf[0] = '\0';
        for (i = 0U; i < 3U; i++) {
            if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                return -1;
            }
            if (mag_append_i16(buf, cap, field[i]) != 0) {
                return -1;
            }
        }
        return 0;

    case 2: /* selftest：识别对表 + 一次 6 字节突发读都成立才算 1 */
        if (fml_mag_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        rc = (int)bsl_hmc5883l_handle_read_field(self->bsl, field);
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)((rc == (int)BSL_OK) ? 1U : 0U));

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_mag_vfs_nodes[] = {
    {"/dev/mag/id", "r", "H43 | '-' if absent",
     fml_mag_vfs_read, 0, &s_fml_mag_dev, 0, 33},
    {"/dev/mag/field", "r", "raw x z y",
     fml_mag_vfs_read, 0, &s_fml_mag_dev, 1, 34},
    {"/dev/mag/selftest", "r", "1=ok",
     fml_mag_vfs_read, 0, &s_fml_mag_dev, 2, 35},
};

static void __attribute__((constructor)) fml_mag_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_mag_vfs_nodes) /
                               sizeof(s_fml_mag_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_mag_vfs_nodes[i]);
    }
}

/* 自初始化钩子：同 imu，器件缺失只打一行错误，不影响启动判定。 */
static int fml_mag_node_init(void *data)
{
    (void)data;
    (void)fml_mag_selftest();
    return 0;
}

static fml_node_t s_fml_mag_node = {
    "mag",
    &s_fml_mag_dev,
    fml_mag_node_init,
    0,
};

static void __attribute__((constructor)) fml_mag_register_node_ctor(void)
{
    fml_mag_register_node();
}

fml_mag_handle_t fml_mag_open(void)
{
    const fml_node_t *node;

    fml_mag_register_node();
    node = fml_core_find_node("mag");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_mag_handle_t)node->data;
}

int fml_mag_handle_init(fml_mag_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_mag_dev_init(self);
}

void fml_mag_register_node(void)
{
    (void)fml_core_register_node(&s_fml_mag_node);
}

int fml_mag_selftest(void)
{
    fml_mag_handle_t self = fml_mag_open();
    uint8_t id[3];
    int rc = fml_mag_handle_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_SENSOR, mag_err_text(rc));
        /* 可选器件不在板（或 0x1E 上是别的片子）是"这台板没有这颗"的事实，
         * 不是本次启动的故障；留着细分错误会让 reset 不变量误判成 init 失败。 */
        g_bsl_last_error = BSL_OK;
        return rc;
    }
    rc = (int)bsl_hmc5883l_handle_id(s_fml_mag_dev.bsl, id);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_SENSOR, mag_err_text(rc));
        return rc;
    }
    {
        char text[24];

        text[0] = '\0';
        (void)fml_vfs_util_append(text, sizeof text, "id ");
        (void)mag_append_hex(text, sizeof text, id[0]);
        (void)mag_append_hex(text, sizeof text, id[1]);
        (void)mag_append_hex(text, sizeof text, id[2]);
        (void)fml_vfs_util_append(text, sizeof text, " ready");
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_SENSOR, text);
    }
    return 0;
}
