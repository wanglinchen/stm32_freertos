/* SDRAM 功能层：fml_sdram.c
 * 把 bsl_sdram 的"在不在、多大、写读对不对"摊成 VFS 节点（挂在 /dev/sdram 下）。
 * 不做内存分配与堆管理：这块 32 MB 谁用、怎么切，是应用层的决定。
 */

#include "fml_sdram.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_sdram.h"

#include <stdint.h>

struct fml_sdram_dev {
    bsl_sdram_handle_t bsl;
    uint8_t inited;
    uint8_t verified;
};

static struct fml_sdram_dev s_fml_sdram_dev = {
    0, 0U, 0U,
};

static const char *sdram_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_SDRAM_NODE:
        return "absent:no-dtb-node";
    case (int)BSL_ERR_SDRAM_PINS:
        return "absent:bad-pins";
    case (int)BSL_ERR_SDRAM_GEOMETRY:
        return "absent:geometry";
    case (int)BSL_ERR_SDRAM_TIMEOUT:
        return "absent:cmd-timeout";
    default:
        return "absent:io";
    }
}

static const char *sdram_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_SDRAM_NODE:
        return "no sdram node in dtb";
    case (int)BSL_ERR_SDRAM_PINS:
        return "fmc pin group parse failed";
    case (int)BSL_ERR_SDRAM_GEOMETRY:
        return "geom/timing out of controller range";
    case (int)BSL_ERR_SDRAM_TIMEOUT:
        return "sdcmr busy timeout";
    default:
        return "init failed";
    }
}

static int fml_sdram_dev_init(fml_sdram_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_sdram_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_sdram_handle_init(self->bsl);
    self->inited = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

/* 8 位十六进制：寄存器值不能打十进制，位域要靠十六进制才看得懂。 */
static int sdram_append_hex(char *buf, unsigned cap, uint32_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[9];
    unsigned i;

    for (i = 0U; i < 8U; i++) {
        text[i] = digits[(value >> ((7U - i) * 4U)) & 0xFU];
    }
    text[8] = '\0';
    return fml_vfs_util_append(buf, cap, text);
}

static int fml_sdram_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_sdram_handle_t self = (fml_sdram_handle_t)ctx;
    uint32_t errors;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state */
        rc = fml_sdram_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, sdram_absent_reason(rc));
        }
        if (bsl_sdram_handle_present(self->bsl) != 0) {
            return fml_vfs_util_text(buf, cap, "present");
        }
        /* 初始化通过但还没人验过：写读从没跑过，别把"寄存器配上了"说成"颗粒能用"。 */
        if (self->verified == 0U) {
            return fml_vfs_util_text(buf, cap, "unverified");
        }
        return fml_vfs_util_text(buf, cap, "absent:pattern-mismatch");

    case 1: /* size */
        if (fml_sdram_dev_init(self) != (int)BSL_OK || self->inited == 0U) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap, bsl_sdram_handle_size(self->bsl));

    case 2: /* selftest */
        if (fml_sdram_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        return fml_vfs_util_u32(buf, cap,
                                (uint32_t)bsl_sdram_handle_present(self->bsl));

    case 3: /* errors：首个失配的字节偏移，全对回 none */
        if (fml_sdram_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        errors = bsl_sdram_handle_errors(self->bsl);
        if (errors == BSL_SDRAM_NO_ERROR) {
            return fml_vfs_util_text(buf, cap, "none");
        }
        return fml_vfs_util_u32(buf, cap, errors * 4U);

    case 4: /* verify：读回上次验证结论；从没跑过就 0 */
        if (self->verified == 0U) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        return fml_vfs_util_u32(buf, cap,
                                (uint32_t)bsl_sdram_handle_present(self->bsl));

    case 5: { /* regs：回读控制器寄存器 SDCR/SDTR/SDRTR/SDSR，hex 空格分隔 */
        uint32_t regs[4];
        unsigned i;

        if (fml_sdram_dev_init(self) != (int)BSL_OK ||
            bsl_sdram_handle_regs(self->bsl, regs) != BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        buf[0] = '\0';
        for (i = 0U; i < 4U; i++) {
            if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                return -1;
            }
            if (sdram_append_hex(buf, cap, regs[i]) != 0) {
                return -1;
            }
        }
        return 0;
    }

    default:
        return -1;
    }
}

/* 唯一会真碰 0xD0000000 的入口。写成显式写节点而不是启动自检，原因很硬：
 * 颗粒没贴、CAS 没走线、时序写错时，一次访存就能把 FMC 的 AHB 事务挂死 ——
 * 整片停住、串口零字节、DAP 也 halt 不住，板子只能断电重来。 */
static int fml_sdram_vfs_write(void *ctx, int arg, const char *value)
{
    fml_sdram_handle_t self = (fml_sdram_handle_t)ctx;
    uint32_t run = 0U;

    if (self == 0 || value == 0 || arg != 4) {
        return -1;
    }
    if (fml_vfs_util_parse_u32(value, &run) != 0 || run != 1U) {
        return -1;
    }
    if (fml_sdram_dev_init(self) != (int)BSL_OK) {
        return -1;
    }
    self->verified = 1U;
    return (bsl_sdram_handle_verify(self->bsl) != 0) ? 0 : -1;
}

static const fml_vfs_node_t s_fml_sdram_vfs_nodes[] = {
    {"/dev/sdram/state", "r", "present | unverified | absent:reason",
     fml_sdram_vfs_read, 0, &s_fml_sdram_dev, 0, 55},
    {"/dev/sdram/size", "r", "capacity in bytes, e.g. 33554432",
     fml_sdram_vfs_read, 0, &s_fml_sdram_dev, 1, 56},
    {"/dev/sdram/selftest", "r", "1=ok",
     fml_sdram_vfs_read, 0, &s_fml_sdram_dev, 2, 57},
    {"/dev/sdram/errors", "r", "first bad byte offset | none",
     fml_sdram_vfs_read, 0, &s_fml_sdram_dev, 3, 58},
    {"/dev/sdram/verify", "rw", "write 1 to run address-pattern write/read test",
     fml_sdram_vfs_read, fml_sdram_vfs_write, &s_fml_sdram_dev, 4, 59},
    {"/dev/sdram/regs", "r", "SDCR SDTR SDRTR SDSR in hex",
     fml_sdram_vfs_read, 0, &s_fml_sdram_dev, 5, 60},
};

static void __attribute__((constructor)) fml_sdram_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_sdram_vfs_nodes) /
                               sizeof(s_fml_sdram_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_sdram_vfs_nodes[i]);
    }
}

static int fml_sdram_node_init(void *data)
{
    (void)data;
    (void)fml_sdram_selftest();
    return 0;
}

static fml_node_t s_fml_sdram_node = {
    "sdram",
    &s_fml_sdram_dev,
    fml_sdram_node_init,
    0,
};

static void __attribute__((constructor)) fml_sdram_register_node_ctor(void)
{
    fml_sdram_register_node();
}

fml_sdram_handle_t fml_sdram_open(void)
{
    const fml_node_t *node;

    fml_sdram_register_node();
    node = fml_core_find_node("sdram");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_sdram_handle_t)node->data;
}

void fml_sdram_register_node(void)
{
    (void)fml_core_register_node(&s_fml_sdram_node);
}

/* 往已有字符串后面追加十进制数：fml_vfs_util_u32 是从头覆写的，
 * 拼日志（前缀 + 偏移）时不能用它。 */
static void sdram_append_dec(char *buf, unsigned cap, uint32_t value)
{
    char digits[10];
    unsigned n = 0U;
    char one[2];

    one[1] = '\0';
    if (value == 0U) {
        (void)fml_vfs_util_append(buf, cap, "0");
        return;
    }
    while (value != 0U && n < sizeof digits) {
        digits[n] = (char)('0' + (value % 10U));
        value /= 10U;
        n++;
    }
    while (n > 0U) {
        n--;
        one[0] = digits[n];
        (void)fml_vfs_util_append(buf, cap, one);
    }
}

/* 启动期只做寄存器与命令，日志只报"配上了、多大"，不宣称颗粒可用：
 * 访存验证走 /dev/sdram/verify（见 fml_sdram_vfs_write 的注释）。 */
int fml_sdram_selftest(void)
{
    fml_sdram_handle_t self = fml_sdram_open();
    char text[32];
    int rc = fml_sdram_dev_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_STORAGE, sdram_err_text(rc));
        /* 颗粒不在板或焊错是硬件事实，不是本次启动的故障（同 mag/als/flash/audio）。 */
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    text[0] = '\0';
    (void)fml_vfs_util_append(text, sizeof text, "ctrl init ok, unverified, bytes ");
    sdram_append_dec(text, sizeof text, bsl_sdram_handle_size(self->bsl));
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_STORAGE, text);
    return 1;
}
