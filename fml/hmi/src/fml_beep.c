/* 功能层蜂鸣器：fml_beep.c
 * 只做开关与短鸣语义；GPIO 配置/极性在 bsl_beep.c，业务组合在 apl。
 * 等待由调用方注入 delay 回调，本层不 include osl。
 */

#include "fml_beep.h"
#include "fml_core.h"
#include "fml_vfs.h"

#include "bsl_beep.h"

#include "fml_vfs_util.h"

struct fml_beep_dev {
    bsl_beep_handle_t bsl;
    uint8_t on;
};

static struct fml_beep_dev s_fml_beep_dev = {
    0,
    0U,
};

/* 自初始化钩子：beep 没有独立 app 任务，早先由 fml_shell 顺手调 fml_beep_init()。
 * 那等于让 shell 认识 beep，shell 一裁 beep 就没人生效 —— 现在由 fml_core_init
 * 的节点遍历负责，谁都不必知道它存在。 */
static int fml_beep_node_init(void *data)
{
    return fml_beep_handle_init((fml_beep_handle_t)data);
}

static fml_node_t s_fml_beep_node = {
    "beep",
    &s_fml_beep_dev,
    fml_beep_node_init,
    0,
};

static int fml_beep_dev_init(fml_beep_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_beep_open();
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return (int)bsl_beep_handle_init(self->bsl);
}

static int fml_beep_dev_set(fml_beep_handle_t self, int on)
{
    int rc;

    if (self == 0 || self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_beep_handle_set(self->bsl, on);
    if (rc == 0) {
        self->on = (on != 0) ? 1U : 0U;
    }
    return rc;
}

static void __attribute__((constructor)) fml_beep_register_node_ctor(void)
{
    fml_beep_register_node();
}

void fml_beep_register_node(void)
{
    (void)fml_core_register_node(&s_fml_beep_node);
}

fml_beep_handle_t fml_beep_open(void)
{
    const fml_node_t *node;

    fml_beep_register_node();
    node = fml_core_find_node("beep");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_beep_handle_t)node->data;
}

int fml_beep_handle_init(fml_beep_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_beep_dev_init(self);
}

int fml_beep_handle_set(fml_beep_handle_t self, int on)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_beep_dev_set(self, on);
}

int fml_beep_handle_get(fml_beep_handle_t self, int *on)
{
    if (self == 0 || on == 0) {
        return (int)BSL_ERR_INVAL;
    }
    *on = (self->on != 0U) ? 1 : 0;
    return 0;
}

int fml_beep_init(void)
{
    return fml_beep_handle_init(fml_beep_open());
}

/* ---- /dev/beep VFS 节点：由 beep 模块自己创建并注册 ---- */

static int fml_beep_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_beep_handle_t self = (fml_beep_handle_t)ctx;
    int on = 0;

    (void)arg;
    if (self == 0 || fml_beep_handle_get(self, &on) != 0) {
        return -1;
    }
    return fml_vfs_util_u32(buf, cap, (uint32_t)((on != 0) ? 1U : 0U));
}

static int fml_beep_vfs_write(void *ctx, int arg, const char *value)
{
    fml_beep_handle_t self = (fml_beep_handle_t)ctx;
    uint32_t parsed;

    (void)arg;
    if (self == 0 || fml_vfs_util_parse_u32(value, &parsed) != 0 ||
        parsed > 1U) {
        return -1;
    }
    return fml_beep_handle_set(self, (int)parsed);
}

static const fml_vfs_node_t s_fml_beep_vfs_node = {
    "/dev/beep/state", "rw", "beep 0|1",
    fml_beep_vfs_read, fml_beep_vfs_write,
    &s_fml_beep_dev, 0, 4,
};

static void __attribute__((constructor)) fml_beep_vfs_register_ctor(void)
{
    (void)fml_vfs_register(&s_fml_beep_vfs_node);
}
