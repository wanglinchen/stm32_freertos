/* I2C 总线体检：fml_i2c.c
 * /dev/i2c/{state,scan,recover,hold}。前三个是体检，hold 是故障注入（造"总线被
 * 拉死"的现场，配合 recover 验证恢复流程），只发地址/单比特，不读写寄存器数据。
 */

#include "fml_i2c.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_err.h"
#include "bsl_i2c.h"

#include <stdint.h>

#define FML_I2C_FIRST_ADDR 0x08U
#define FML_I2C_LAST_ADDR 0x77U
#define FML_I2C_BUS_INDEX 0U

struct fml_i2c_dev {
    bsl_i2c_handle_t bus;
    uint8_t ready;
};

static struct fml_i2c_dev s_fml_i2c_dev;

static bsl_i2c_handle_t fml_i2c_bus(fml_i2c_handle_t self)
{
    if (self == 0) {
        return 0;
    }
    if (self->bus == 0) {
        self->bus = bsl_i2c_open(FML_I2C_BUS_INDEX);
    }
    if (self->bus == 0) {
        return 0;
    }
    if (self->ready == 0U) {
        if (bsl_i2c_handle_init(self->bus) != BSL_OK) {
            return 0;
        }
        self->ready = 1U;
    }
    return self->bus;
}

int fml_i2c_scan(char *buf, unsigned cap)
{
    uint8_t addr;
    unsigned found = 0U;
    char text[8];
    bsl_i2c_handle_t bus;

    if (buf == 0 || cap == 0U) {
        return -1;
    }
    buf[0] = '\0';
    bus = fml_i2c_bus(&s_fml_i2c_dev);
    if (bus == 0) {
        return fml_vfs_util_text(buf, cap, "no bus");
    }
    for (addr = FML_I2C_FIRST_ADDR; addr <= FML_I2C_LAST_ADDR; addr++) {
        if (bsl_i2c_handle_probe(bus, addr) != BSL_OK) {
            continue;
        }
        found++;
        /* 0xNN 形式：省掉 snprintf，也不引入 printf 族。 */
        text[0] = '0';
        text[1] = 'x';
        text[2] = (addr >> 4) < 10U ? (char)('0' + (addr >> 4))
                                   : (char)('A' + ((addr >> 4) - 10U));
        text[3] = (addr & 0x0FU) < 10U ? (char)('0' + (addr & 0x0FU))
                                       : (char)('A' + ((addr & 0x0FU) - 10U));
        text[4] = ' ';
        text[5] = '\0';
        if (fml_vfs_util_append(buf, cap, text) != 0) {
            break;
        }
    }
    if (found == 0U) {
        return fml_vfs_util_text(buf, cap, "none");
    }
    return 0;
}

static int fml_i2c_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_i2c_handle_t self = (fml_i2c_handle_t)ctx;

    if (buf == 0 || cap == 0U) {
        return -1;
    }
    switch (arg) {
    case 0: /* state：这条总线能不能用（能开、能起） */
        return fml_vfs_util_text(buf, cap,
                                 (fml_i2c_bus(self) != 0) ? "ready" : "absent");
    case 1: /* scan */
        return fml_i2c_scan(buf, cap);
    case 2: /* recover：打一次 9 时钟恢复，顺带报累计次数 */
    {
        char text[24];
        char num[8];
        bsl_i2c_handle_t bus = fml_i2c_bus(self);
        bsl_err_t rc;

        if (bus == 0) {
            return fml_vfs_util_text(buf, cap, "no bus");
        }
        rc = bsl_i2c_handle_recover(bus);
        (void)fml_vfs_util_text(text, sizeof text,
                                (rc == BSL_OK) ? "ok" : "stuck");
        (void)fml_vfs_util_append(text, sizeof text, " n=");
        (void)fml_vfs_util_u32(num, sizeof num,
                               bsl_i2c_handle_recover_count(bus));
        (void)fml_vfs_util_append(text, sizeof text, num);
        return fml_vfs_util_text(buf, cap, text);
    }
    case 3: /* hold：读 0x68 的 WHO_AM_I(0x68, 最高位是 0)，只送 1 个位时钟就撒手 */
    {
        bsl_i2c_handle_t bus = fml_i2c_bus(self);

        if (bus == 0) {
            return fml_vfs_util_text(buf, cap, "no bus");
        }
        return fml_vfs_util_text(buf, cap,
                                 (bsl_i2c_handle_hold(bus, 0x68U, 0x75U) == BSL_OK)
                                     ? "held" : "not-held");
    }
    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_i2c_vfs_nodes[] = {
    {"/dev/i2c/state", "r", "ready | absent",
     fml_i2c_vfs_read, 0, &s_fml_i2c_dev, 0, 31},
    {"/dev/i2c/scan", "r", "0xNN ... | none",
     fml_i2c_vfs_read, 0, &s_fml_i2c_dev, 1, 32},
    {"/dev/i2c/recover", "r", "ok n=N | stuck n=N（打 9 时钟恢复）",
     fml_i2c_vfs_read, 0, &s_fml_i2c_dev, 2, 33},
    {"/dev/i2c/hold", "r", "held | not-held（故障注入：让从机拉住 SDA）",
     fml_i2c_vfs_read, 0, &s_fml_i2c_dev, 3, 34},
};

static void __attribute__((constructor)) fml_i2c_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_i2c_vfs_nodes) /
                               sizeof(s_fml_i2c_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_i2c_vfs_nodes[i]);
    }
}

static fml_node_t s_fml_i2c_node = {
    "i2c",
    &s_fml_i2c_dev,
    0,
    0,
};

void fml_i2c_register_node(void)
{
    (void)fml_core_register_node(&s_fml_i2c_node);
}

static void __attribute__((constructor)) fml_i2c_register_node_ctor(void)
{
    fml_i2c_register_node();
}
