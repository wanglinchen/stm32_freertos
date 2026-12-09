/* 音频编解码功能层：fml_audio.c
 * 把 bsl_wm8978 的寄存器事实摊成 VFS 节点（挂在 /dev/audio 下）。
 * 只做控制面，不开音频任务、不碰 I2S/SAI（见 fml_audio.h 头注释）。
 *
 * 这颗片子只能写不能读，节点因此也不承诺"读回多少"：
 *   state    在位与否（失败时带原因，四种原因对应四种修法）
 *   addr     7 位从机地址（0x1A 是硅片定死的，是身份的唯一定量依据）
 *   selftest 一次真实写事务是否被 ACK
 */

#include "fml_audio.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_wm8978.h"

#include <stdint.h>

struct fml_audio_dev {
    bsl_wm8978_handle_t bsl;
    uint8_t ready;
};

static struct fml_audio_dev s_fml_audio_dev = {
    0, 0U,
};

static const char *audio_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_I2C_NACK:
        return "no ACK at 0x1A: absent";
    case (int)BSL_ERR_WM_NODE:
        return "no wm8978 node in dtb";
    case (int)BSL_ERR_WM_IO:
        return "i2c bus unavailable";
    default:
        return "init failed";
    }
}

/* "为什么不在"要能一眼看出来：没 DTB 节点、没总线、没人 ACK、还是初始化前就读写。
 * 四种原因对应的修法完全不同，混成一个 "absent" 等于把排查信息丢了。 */
static const char *audio_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_WM_NODE:
        return "absent:no-dtb-node";
    case (int)BSL_ERR_WM_IO:
        return "absent:no-bus";
    case (int)BSL_ERR_I2C_NACK:
        return "absent:no-ack";
    case (int)BSL_ERR_WM_NOT_READY:
        return "absent:not-ready";
    default:
        return "absent:io";
    }
}

static int fml_audio_dev_init(fml_audio_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_wm8978_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_wm8978_handle_init(self->bsl);
    self->ready = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

static int fml_audio_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_audio_handle_t self = (fml_audio_handle_t)ctx;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state：写事务 ACK 才算 present，否则带原因 */
        rc = fml_audio_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, audio_absent_reason(rc));
        }
        return fml_vfs_util_text(buf, cap, "present:write-only");

    case 1: /* addr：7 位地址，固定 0x1A */
        return fml_vfs_util_text(buf, cap, "0x1A");

    case 2: /* selftest：再发一次真实写事务（复位），被 ACK 才算 1 */
        rc = fml_audio_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        rc = (int)bsl_wm8978_handle_reg_write(self->bsl, BSL_WM8978_REG_RESET,
                                             0x000U);
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)((rc == (int)BSL_OK) ? 1U : 0U));

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_audio_vfs_nodes[] = {
    {"/dev/audio/state", "r", "present:write-only | absent:reason",
     fml_audio_vfs_read, 0, &s_fml_audio_dev, 0, 47},
    {"/dev/audio/addr", "r", "0x1A (fixed 7-bit)",
     fml_audio_vfs_read, 0, &s_fml_audio_dev, 1, 48},
    {"/dev/audio/selftest", "r", "1=ok",
     fml_audio_vfs_read, 0, &s_fml_audio_dev, 2, 49},
};

static void __attribute__((constructor)) fml_audio_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_audio_vfs_nodes) /
                               sizeof(s_fml_audio_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_audio_vfs_nodes[i]);
    }
}

static int fml_audio_node_init(void *data)
{
    (void)data;
    (void)fml_audio_selftest();
    return 0;
}

static fml_node_t s_fml_audio_node = {
    "audio",
    &s_fml_audio_dev,
    fml_audio_node_init,
    0,
};

static void __attribute__((constructor)) fml_audio_register_node_ctor(void)
{
    fml_audio_register_node();
}

fml_audio_handle_t fml_audio_open(void)
{
    const fml_node_t *node;

    fml_audio_register_node();
    node = fml_core_find_node("audio");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_audio_handle_t)node->data;
}

int fml_audio_handle_init(fml_audio_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_audio_dev_init(self);
}

void fml_audio_register_node(void)
{
    (void)fml_core_register_node(&s_fml_audio_node);
}

int fml_audio_selftest(void)
{
    fml_audio_handle_t self = fml_audio_open();
    int rc = fml_audio_handle_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_AUDIO, audio_err_text(rc));
        /* 可选器件不在板是事实，不是本次启动的故障（同 mag / als / flash）。 */
        g_bsl_last_error = BSL_OK;
        return rc;
    }
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_AUDIO,
                     "wm8978 0x1A ack (write-only)");
    return 0;
}
