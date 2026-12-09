/* 六轴 IMU 功能层：fml_imu.c
 * 把 bsl_mpu6050 的寄存器事实摊成 VFS 节点（挂在 /dev/imu 下），不做姿态解算、
 * 不做标定、不开采样任务（见 fml_imu.h 头注释）。
 */

#include "fml_imu.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_err.h"
#include "bsl_mpu6050.h"

#include <stdint.h>

struct fml_imu_dev {
    bsl_mpu6050_handle_t bsl;
    uint8_t ready;
};

static struct fml_imu_dev s_fml_imu_dev = {
    0, 0U,
};

static const char *imu_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_MPU_ID:
        return "id mismatch";
    case (int)BSL_ERR_I2C_NACK:
        return "no ACK: absent";
    default:
        return "init failed";
    }
}

static int fml_imu_dev_init(fml_imu_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_mpu6050_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_mpu6050_handle_init(self->bsl);
    if (rc != (int)BSL_OK) {
        self->ready = 0U;
        return rc;
    }
    self->ready = 1U;
    return (int)BSL_OK;
}

/* ---- VFS 节点 ---- */

static int imu_append_hex(char *buf, unsigned cap, uint8_t value)
{
    static const char hex_digits[] = "0123456789ABCDEF";
    char text[3];

    text[0] = hex_digits[value >> 4];
    text[1] = hex_digits[value & 0x0FU];
    text[2] = '\0';
    return fml_vfs_util_append(buf, cap, text);
}

/* int16 → 文本：先落绝对值再补符号位。fml_vfs_util_u32 从 buf[0] 覆盖写，
 * 所以数字必须先落到临时串再 append。 */
static int imu_append_i16(char *buf, unsigned cap, int16_t value)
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

static int imu_present(fml_imu_handle_t self)
{
    if (fml_imu_dev_init(self) != (int)BSL_OK) {
        return 0;
    }
    return (bsl_mpu6050_handle_probe(self->bsl) == (int)BSL_OK) ? 1 : 0;
}

static int fml_imu_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_imu_handle_t self = (fml_imu_handle_t)ctx;
    int16_t a[3];
    int16_t g[3];
    int16_t t = 0;
    uint8_t id = 0U;
    unsigned i;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* who-am-i：原始身份字节；器件不应答给 "-"，即 /dev/imu 的"在位"判据 */
        if (imu_present(self) == 0) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        rc = (int)bsl_mpu6050_handle_who_am_i(self->bsl, &id);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        buf[0] = '\0';
        if (fml_vfs_util_append(buf, cap, "0x") != 0) {
            return -1;
        }
        return imu_append_hex(buf, cap, id);

    case 1: /* accel：三轴原始值，空格分隔 */
    case 2: /* gyro */
        rc = fml_imu_dev_init(self);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        rc = (int)bsl_mpu6050_handle_read_axes(self->bsl, a, g, &t);
        if (rc != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        buf[0] = '\0';
        for (i = 0U; i < 3U; i++) {
            if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                return -1;
            }
            if (imu_append_i16(buf, cap, (arg == 1) ? a[i] : g[i]) != 0) {
                return -1;
            }
        }
        return 0;

    case 3: /* selftest：身份对表 + 一次 14 字节突发读都成立才算 1 */
        if (fml_imu_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        rc = (int)bsl_mpu6050_handle_read_axes(self->bsl, a, g, &t);
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)((rc == (int)BSL_OK) ? 1U : 0U));

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_imu_vfs_nodes[] = {
    {"/dev/imu/who-am-i", "r", "id hex, '-' if absent",
     fml_imu_vfs_read, 0, &s_fml_imu_dev, 0, 21},
    {"/dev/imu/accel", "r", "raw x y z",
     fml_imu_vfs_read, 0, &s_fml_imu_dev, 1, 22},
    {"/dev/imu/gyro", "r", "raw x y z",
     fml_imu_vfs_read, 0, &s_fml_imu_dev, 2, 23},
    {"/dev/imu/selftest", "r", "1=ok",
     fml_imu_vfs_read, 0, &s_fml_imu_dev, 3, 24},
};

static void __attribute__((constructor)) fml_imu_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_imu_vfs_nodes) /
                               sizeof(s_fml_imu_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_imu_vfs_nodes[i]);
    }
}

/* 自初始化钩子：同 eeprom，器件缺失只打一行错误，不影响启动判定。 */
static int fml_imu_node_init(void *data)
{
    (void)data;
    (void)fml_imu_selftest();
    return 0;
}

static fml_node_t s_fml_imu_node = {
    "imu",
    &s_fml_imu_dev,
    fml_imu_node_init,
    0,
};

static void __attribute__((constructor)) fml_imu_register_node_ctor(void)
{
    fml_imu_register_node();
}

fml_imu_handle_t fml_imu_open(void)
{
    const fml_node_t *node;

    fml_imu_register_node();
    node = fml_core_find_node("imu");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_imu_handle_t)node->data;
}

int fml_imu_handle_init(fml_imu_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_imu_dev_init(self);
}

void fml_imu_register_node(void)
{
    (void)fml_core_register_node(&s_fml_imu_node);
}

int fml_imu_selftest(void)
{
    fml_imu_handle_t self = fml_imu_open();
    uint8_t id = 0U;
    int rc = fml_imu_handle_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_SENSOR, imu_err_text(rc));
        return rc;
    }
    rc = (int)bsl_mpu6050_handle_who_am_i(s_fml_imu_dev.bsl, &id);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_SENSOR, imu_err_text(rc));
        return rc;
    }
    {
        char text[24];

        text[0] = '\0';
        (void)fml_vfs_util_append(text, sizeof text, "who-am-i 0x");
        (void)imu_append_hex(text, sizeof text, id);
        (void)fml_vfs_util_append(text, sizeof text, " ready");
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_SENSOR, text);
    }
    return 0;
}
