/* EEPROM 功能层：fml_eeprom.c
 * 在 bsl_eeprom 的字节读写上做器件探测、内容转储、写-回读自检，并按"一属性一节点"
 * 挂到 /dev/eeprom 下：state（在位与否）、model、size、dump、selftest。
 * 参数分区、掉电保存策略不在本层。
 */

#include "fml_eeprom.h"
#include "fml_vfs.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs_util.h"
#include "bsl_eeprom.h"

#include <stdint.h>

/* cat 的单次读缓冲是 80 字节，24 字节转储正好 72 个字符，留得下换行和 NUL。 */
#define FML_EEPROM_DUMP_LEN 24U
/* 自检占用末尾 8 字节：写模式、回读比对、再把原值写回去。 */
#define FML_EEPROM_SELFTEST_LEN 8U

struct fml_eeprom_dev {
    bsl_eeprom_handle_t bsl;
    uint8_t ready;
};

static struct fml_eeprom_dev s_fml_eeprom_dev = {
    0, 0U,
};

static const char *eeprom_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_EEPROM_NODE:
        return "node/reg invalid";
    case (int)BSL_ERR_EEPROM_RANGE:
        return "offset+len beyond size";
    case (int)BSL_ERR_EEPROM_NOT_READY:
        return "not initialized";
    case (int)BSL_ERR_I2C_NACK:
        return "no ACK: eeprom absent or address wrong";
    case (int)BSL_ERR_I2C_BUS:
        return "bus stuck low: SDA held by slave";
    case (int)BSL_ERR_I2C_NODE:
        return "i2c node missing";
    case (int)BSL_ERR_I2C_GPIO:
        return "i2c gpios invalid";
    case (int)BSL_ERR_I2C_NOT_READY:
        return "i2c bus not initialized";
    default:
        return "init failed";
    }
}

static int fml_eeprom_dev_init(fml_eeprom_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_eeprom_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_eeprom_handle_init(self->bsl);
    if (rc != (int)BSL_OK) {
        return rc;
    }
    self->ready = 1U;
    return (int)BSL_OK;
}

/* 写模式 → 回读比对 → 无论成败都把原值写回。返回 1 通过、0 失败。 */
static int fml_eeprom_dev_selftest(fml_eeprom_handle_t self)
{
    static const uint8_t pattern[FML_EEPROM_SELFTEST_LEN] = {
        0xA5U, 0x5AU, 0x3CU, 0xC3U, 0x0FU, 0xF0U, 0xE7U, 0x18U,
    };
    uint8_t saved[FML_EEPROM_SELFTEST_LEN];
    uint8_t verify[FML_EEPROM_SELFTEST_LEN];
    uint16_t base;
    unsigned cap;
    unsigned i;
    int ok = 1;

    if (self == 0 || self->ready == 0U || self->bsl == 0) {
        return 0;
    }
    /* 末尾 8 字节按实际容量定位，24C02 与 24C64 用同一段代码。 */
    cap = bsl_eeprom_handle_size(self->bsl);
    if (cap < FML_EEPROM_SELFTEST_LEN) {
        return 0;
    }
    base = (uint16_t)(cap - FML_EEPROM_SELFTEST_LEN);
    if (bsl_eeprom_handle_read(self->bsl, base, saved, FML_EEPROM_SELFTEST_LEN)
        != (int)BSL_OK) {
        return 0;
    }
    if (bsl_eeprom_handle_write(self->bsl, base, pattern, FML_EEPROM_SELFTEST_LEN)
        != (int)BSL_OK) {
        return 0;
    }
    if (bsl_eeprom_handle_read(self->bsl, base, verify, FML_EEPROM_SELFTEST_LEN)
        != (int)BSL_OK) {
        (void)bsl_eeprom_handle_write(self->bsl, base, saved,
                                      FML_EEPROM_SELFTEST_LEN);
        return 0;
    }
    for (i = 0U; i < FML_EEPROM_SELFTEST_LEN; i++) {
        if (verify[i] != pattern[i]) {
            ok = 0;
            break;
        }
    }
    (void)bsl_eeprom_handle_write(self->bsl, base, saved, FML_EEPROM_SELFTEST_LEN);
    return ok;
}

/* ---- VFS 节点 ---- */

static int eeprom_append_hex(char *buf, unsigned cap, uint8_t value)
{
    static const char hex_digits[] = "0123456789ABCDEF";
    char text[3];

    text[0] = hex_digits[value >> 4];
    text[1] = hex_digits[value & 0x0FU];
    text[2] = '\0';
    return fml_vfs_util_append(buf, cap, text);
}

/* "24c02 256B"：型号与容量都来自驱动解析的 DTB，换型号不用改这里。
 * 注意 fml_vfs_util_u32 是从 buf[0] 覆盖写，数字必须先落到临时串再 append。 */
static int fml_eeprom_write_info(fml_eeprom_handle_t self, char *buf, unsigned cap)
{
    char text[24];
    char size[10];

    (void)fml_vfs_util_text(text, sizeof text, bsl_eeprom_handle_model(self->bsl));
    (void)fml_vfs_util_append(text, sizeof text, " ");
    (void)fml_vfs_util_u32(size, sizeof size,
                           (uint32_t)bsl_eeprom_handle_size(self->bsl));
    (void)fml_vfs_util_append(text, sizeof text, size);
    (void)fml_vfs_util_append(text, sizeof text, "B");
    return fml_vfs_util_text(buf, cap, text);
}

/* 地址 ACK 探测一次：1 = 在位，0 = 不在（初始化失败也算不在）。 */
static int eeprom_present(fml_eeprom_handle_t self)
{
    if (fml_eeprom_dev_init(self) != (int)BSL_OK) {
        return 0;
    }
    return (bsl_eeprom_handle_probe(self->bsl) == (int)BSL_OK) ? 1 : 0;
}

static int fml_eeprom_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_eeprom_handle_t self = (fml_eeprom_handle_t)ctx;
    uint8_t dump[FML_EEPROM_DUMP_LEN];
    unsigned i;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* state：只在位与否 */
        return fml_vfs_util_text(buf, cap,
                                 (eeprom_present(self) != 0) ? "present"
                                                             : "absent");

    case 1: /* model：compatible 逗号后段，器件不应答就给 "-" */
        if (eeprom_present(self) == 0) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        return fml_vfs_util_text(buf, cap, bsl_eeprom_handle_model(self->bsl));

    case 2: /* size：容量字节数，器件不应答就给 "-" */
        if (eeprom_present(self) == 0) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)bsl_eeprom_handle_size(self->bsl));

    case 3: /* dump：从 0 起转储 24 字节 */
        if (fml_eeprom_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        rc = (int)bsl_eeprom_handle_read(self->bsl, 0U, dump,
                                         FML_EEPROM_DUMP_LEN);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, eeprom_err_text(rc));
        }
        buf[0] = '\0';
        for (i = 0U; i < FML_EEPROM_DUMP_LEN; i++) {
            if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                return -1;
            }
            if (eeprom_append_hex(buf, cap, dump[i]) != 0) {
                return -1;
            }
        }
        return 0;

    case 4: /* selftest：初始化失败或比对失败都如实回 0 */
        if (fml_eeprom_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)((fml_eeprom_dev_selftest(self) != 0)
                                              ? 1U : 0U));

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_eeprom_vfs_nodes[] = {
    {"/dev/eeprom/state", "r", "present | absent",
     fml_eeprom_vfs_read, 0, &s_fml_eeprom_dev, 0, 16},
    {"/dev/eeprom/model", "r", "model from DTB compatible | -",
     fml_eeprom_vfs_read, 0, &s_fml_eeprom_dev, 1, 17},
    {"/dev/eeprom/size", "r", "capacity in bytes | -",
     fml_eeprom_vfs_read, 0, &s_fml_eeprom_dev, 2, 18},
    {"/dev/eeprom/dump", "r", "first 24 bytes in hex",
     fml_eeprom_vfs_read, 0, &s_fml_eeprom_dev, 3, 19},
    {"/dev/eeprom/selftest", "r", "write-read-restore 1|0",
     fml_eeprom_vfs_read, 0, &s_fml_eeprom_dev, 4, 20},
};

static void __attribute__((constructor)) fml_eeprom_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_eeprom_vfs_nodes) /
                               sizeof(s_fml_eeprom_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_eeprom_vfs_nodes[i]);
    }
}

/* 自初始化钩子：同 tpad —— 早先由 main() 显式调 selftest，现在模块自己登记。
 * 器件缺失只打一行错误，不影响启动判定。 */
static int fml_eeprom_node_init(void *data)
{
    (void)data;
    (void)fml_eeprom_selftest();
    return 0;
}

static fml_node_t s_fml_eeprom_node = {
    "eeprom",
    &s_fml_eeprom_dev,
    fml_eeprom_node_init,
    0,
};

static void __attribute__((constructor)) fml_eeprom_register_node_ctor(void)
{
    fml_eeprom_register_node();
}

fml_eeprom_handle_t fml_eeprom_open(void)
{
    const fml_node_t *node;

    fml_eeprom_register_node();
    node = fml_core_find_node("eeprom");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_eeprom_handle_t)node->data;
}

int fml_eeprom_handle_init(fml_eeprom_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_eeprom_dev_init(self);
}

void fml_eeprom_register_node(void)
{
    (void)fml_core_register_node(&s_fml_eeprom_node);
}

int fml_eeprom_selftest(void)
{
    fml_eeprom_handle_t self = fml_eeprom_open();
    int rc = fml_eeprom_handle_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_STORAGE, eeprom_err_text(rc));
        return rc;
    }
    rc = (int)bsl_eeprom_handle_probe(s_fml_eeprom_dev.bsl);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_STORAGE, eeprom_err_text(rc));
        return rc;
    }
    {
        char text[32];

        (void)fml_eeprom_write_info(&s_fml_eeprom_dev, text, sizeof text);
        (void)fml_vfs_util_append(text, sizeof text, " ready");
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_STORAGE, text);
    }
    return 0;
}
