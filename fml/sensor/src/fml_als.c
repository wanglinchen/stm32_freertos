/* 光感/接近/红外功能层：fml_als.c
 * 把 bsl_ap3216c 的样本摊成 VFS 节点（挂在 /dev/als 下），不做照度换算、不做阈值、
 * 不开采样任务（见 fml_als.h 头注释）。
 */

#include "fml_als.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_ap3216c.h"
#include "bsl_core.h"
#include "bsl_err.h"

#include <stdint.h>

struct fml_als_dev {
    bsl_ap3216c_handle_t bsl;
    uint8_t ready;
};

static struct fml_als_dev s_fml_als_dev = {
    0, 0U,
};

static const char *als_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_I2C_NACK:
        return "no ACK: absent";
    default:
        return "init failed";
    }
}

static int fml_als_dev_init(fml_als_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_ap3216c_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_ap3216c_handle_init(self->bsl);
    if (rc != (int)BSL_OK) {
        self->ready = 0U;
        return rc;
    }
    self->ready = 1U;
    return (int)BSL_OK;
}

static int fml_als_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_als_handle_t self = (fml_als_handle_t)ctx;
    bsl_ap3216c_sample_t sample;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state：这颗没有 ID 寄存器，唯一的"在不在"证据是地址应答 */
        if (fml_als_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        rc = (int)bsl_ap3216c_handle_probe(self->bsl);
        return fml_vfs_util_text(buf, cap,
                                 (rc == (int)BSL_OK) ? "present" : "absent");

    case 1: /* light */
    case 2: /* prox */
    case 3: /* ir */
        if (fml_als_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (bsl_ap3216c_handle_read_all(self->bsl, &sample) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (arg == 1) {
            return fml_vfs_util_u32(buf, cap, sample.als);
        }
        if (arg == 2) {
            return fml_vfs_util_u32(buf, cap, sample.ps);
        }
        return fml_vfs_util_u32(buf, cap, sample.ir);

    case 4: /* selftest：一次样本读成功就算配置生效（没有 ID 可比） */
        if (fml_als_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        rc = (int)bsl_ap3216c_handle_read_all(self->bsl, &sample);
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)((rc == (int)BSL_OK) ? 1U : 0U));

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_als_vfs_nodes[] = {
    {"/dev/als/state", "r", "present | absent",
     fml_als_vfs_read, 0, &s_fml_als_dev, 0, 36},
    {"/dev/als/light", "r", "ALS raw u16",
     fml_als_vfs_read, 0, &s_fml_als_dev, 1, 37},
    {"/dev/als/prox", "r", "PS raw u16",
     fml_als_vfs_read, 0, &s_fml_als_dev, 2, 38},
    {"/dev/als/ir", "r", "IR raw u16",
     fml_als_vfs_read, 0, &s_fml_als_dev, 3, 39},
    {"/dev/als/selftest", "r", "1=ok",
     fml_als_vfs_read, 0, &s_fml_als_dev, 4, 40},
};

static void __attribute__((constructor)) fml_als_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_als_vfs_nodes) /
                               sizeof(s_fml_als_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_als_vfs_nodes[i]);
    }
}

/* 自初始化钩子：器件缺失只打一行错误，不影响启动判定。 */
static int fml_als_node_init(void *data)
{
    (void)data;
    (void)fml_als_selftest();
    return 0;
}

static fml_node_t s_fml_als_node = {
    "als",
    &s_fml_als_dev,
    fml_als_node_init,
    0,
};

static void __attribute__((constructor)) fml_als_register_node_ctor(void)
{
    fml_als_register_node();
}

fml_als_handle_t fml_als_open(void)
{
    const fml_node_t *node;

    fml_als_register_node();
    node = fml_core_find_node("als");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_als_handle_t)node->data;
}

int fml_als_handle_init(fml_als_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_als_dev_init(self);
}

void fml_als_register_node(void)
{
    (void)fml_core_register_node(&s_fml_als_node);
}

int fml_als_selftest(void)
{
    fml_als_handle_t self = fml_als_open();
    bsl_ap3216c_sample_t sample;
    int rc = fml_als_handle_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_SENSOR, als_err_text(rc));
        /* 可选器件不在板是事实，不是本次启动的故障（同 fml_mag 的处理）。 */
        g_bsl_last_error = BSL_OK;
        return rc;
    }
    rc = (int)bsl_ap3216c_handle_read_all(s_fml_als_dev.bsl, &sample);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_SENSOR, als_err_text(rc));
        return rc;
    }
    {
        char text[40];
        char digits[8];

        text[0] = '\0';
        (void)fml_vfs_util_append(text, sizeof text, "als/ps/ir ");
        if (fml_vfs_util_u32(digits, sizeof digits, sample.als) == 0) {
            (void)fml_vfs_util_append(text, sizeof text, digits);
        }
        (void)fml_vfs_util_append(text, sizeof text, " ");
        if (fml_vfs_util_u32(digits, sizeof digits, sample.ps) == 0) {
            (void)fml_vfs_util_append(text, sizeof text, digits);
        }
        (void)fml_vfs_util_append(text, sizeof text, " ");
        if (fml_vfs_util_u32(digits, sizeof digits, sample.ir) == 0) {
            (void)fml_vfs_util_append(text, sizeof text, digits);
        }
        (void)fml_vfs_util_append(text, sizeof text, " ready");
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_SENSOR, text);
    }
    return 0;
}
