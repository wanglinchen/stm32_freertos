/* 板载六轴 MPU6050 驱动：bsl_mpu6050.c
 * 寄存器级驱动：WHO_AM_I 对表、唤醒、量程/滤波/采样率配置、14 字节突发读。
 * 姿态解算、零偏、单位换算不在本层（见 bsl_mpu6050.h 头注释）。
 * 总线复用 EEPROM 那条软 I2C，引脚来自 DTB，本文件不写引脚常量。
 */

#include "bsl_mpu6050.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_i2c.h"

#include <stdint.h>

#define MPU_NODE_COMPATIBLE "invensense,mpu6050"
#define MPU_DEFAULT_ADDR 0x68U

#define MPU_REG_SMPLRT_DIV 0x19U
#define MPU_REG_CONFIG 0x1AU
#define MPU_REG_GYRO_CONFIG 0x1BU
#define MPU_REG_ACCEL_CONFIG 0x1CU
#define MPU_REG_ACCEL_XOUT_H 0x3BU
#define MPU_REG_PWR_MGMT_1 0x6BU
#define MPU_REG_WHO_AM_I 0x75U

#define MPU_WHO_AM_I_MPU6050 0x68U
/* 0x3B 起 14 字节：acc x/y/z、temp、gyro x/y/z，各 2 字节高字节在前。 */
#define MPU_BURST_LEN 14U

struct bsl_mpu6050_dev {
    uint8_t index;
    uint8_t addr;
    uint8_t ready;
    uint8_t id;
    bsl_i2c_handle_t bus;
};

static struct bsl_mpu6050_dev s_mpu_devs[BSL_MPU6050_MAX_INSTANCES];

static const uint8_t s_mpu_init_seq[][2] = {
    {MPU_REG_PWR_MGMT_1, 0x00U},  /* 退出睡眠，内部 8 MHz 振荡做时钟源 */
    {MPU_REG_SMPLRT_DIV, 0x09U},  /* 100 Hz（1 kHz 基础 / (1+9)） */
    {MPU_REG_CONFIG, 0x03U},      /* DLPF 44 Hz */
    {MPU_REG_GYRO_CONFIG, 0x00U}, /* ±250 dps */
    {MPU_REG_ACCEL_CONFIG, 0x00U},/* ±2 g */
};

static bsl_err_t mpu_read_raw(struct bsl_mpu6050_dev *d, uint8_t reg,
                              uint8_t *value)
{
    uint8_t tx[1];
    uint8_t rx[1];
    bsl_err_t rc;

    if (d == 0 || value == 0 || d->bus == 0) {
        return BSL_ERR_MPU_NOT_READY;
    }
    tx[0] = reg;
    rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, 1U, rx, 1U);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    *value = rx[0];
    return BSL_OK;
}

static bsl_err_t mpu_dev_init(struct bsl_mpu6050_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t addr = MPU_DEFAULT_ADDR;
    uint32_t bus_index = 0U;
    uint8_t id = 0U;
    unsigned i;
    bsl_err_t rc;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    node = bsl_fdt_find(MPU_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == 0 || bsl_fdt_prop_u32(node, "reg", &addr) == 0 ||
        addr > 0x7FU) {
        g_bsl_last_error = BSL_ERR_MPU_NODE;
        return BSL_ERR_MPU_NODE;
    }
    if (bsl_fdt_prop_u32(node, "bus-index", &bus_index) == 0) {
        bus_index = 0U; /* 没写就按"板上第一条 I2C"，与 EEPROM 同一条 */
    }
    d->addr = (uint8_t)addr;
    if (d->bus == 0) {
        d->bus = bsl_i2c_open((unsigned)bus_index);
    }
    if (d->bus == 0) {
        g_bsl_last_error = BSL_ERR_MPU_IO;
        return BSL_ERR_MPU_IO;
    }
    rc = bsl_i2c_handle_init(d->bus);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    rc = mpu_read_raw(d, MPU_REG_WHO_AM_I, &id);
    if (rc != BSL_OK) {
        return rc;
    }
    if (id != MPU_WHO_AM_I_MPU6050) {
        g_bsl_last_error = BSL_ERR_MPU_ID;
        return BSL_ERR_MPU_ID;
    }
    d->id = id;
    for (i = 0U; i < (unsigned)(sizeof(s_mpu_init_seq) /
                               sizeof(s_mpu_init_seq[0])); i++) {
        rc = bsl_mpu6050_handle_reg_write(d, s_mpu_init_seq[i][0],
                                          s_mpu_init_seq[i][1]);
        if (rc != BSL_OK) {
            return rc;
        }
    }
    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_err_t bsl_mpu6050_handle_init(bsl_mpu6050_handle_t self)
{
    if (self == 0) {
        return BSL_ERR_INVAL;
    }
    return mpu_dev_init(self);
}

bsl_err_t bsl_mpu6050_handle_probe(bsl_mpu6050_handle_t self)
{
    struct bsl_mpu6050_dev *d = self;

    if (d == 0 || d->bus == 0) {
        return BSL_ERR_MPU_NOT_READY;
    }
    return bsl_i2c_handle_probe(d->bus, d->addr);
}

bsl_err_t bsl_mpu6050_handle_who_am_i(bsl_mpu6050_handle_t self, uint8_t *id)
{
    return bsl_mpu6050_handle_reg_read(self, MPU_REG_WHO_AM_I, id);
}

bsl_err_t bsl_mpu6050_handle_reg_read(bsl_mpu6050_handle_t self, uint8_t reg,
                                      uint8_t *value)
{
    struct bsl_mpu6050_dev *d = self;
    uint8_t tx[1];
    uint8_t rx[1];
    bsl_err_t rc;

    if (d == 0 || value == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U || d->bus == 0) {
        return BSL_ERR_MPU_NOT_READY;
    }
    tx[0] = reg;
    rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, 1U, rx, 1U);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    *value = rx[0];
    return BSL_OK;
}

bsl_err_t bsl_mpu6050_handle_reg_write(bsl_mpu6050_handle_t self, uint8_t reg,
                                       uint8_t value)
{
    struct bsl_mpu6050_dev *d = self;
    uint8_t tx[2];
    bsl_err_t rc;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U || d->bus == 0) {
        /* init 里配置写入发生在 ready 置位之前，这里只查总线有没有起来。 */
        if (d->bus == 0) {
            return BSL_ERR_MPU_NOT_READY;
        }
    }
    tx[0] = reg;
    tx[1] = value;
    rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, 2U, 0, 0U);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    return BSL_OK;
}

static int16_t mpu_be16(const uint8_t *p)
{
    return (int16_t)(((int16_t)p[0] << 8) | (int16_t)p[1]);
}

bsl_err_t bsl_mpu6050_handle_read_axes(bsl_mpu6050_handle_t self, int16_t *acc,
                                       int16_t *gyro, int16_t *temp)
{
    struct bsl_mpu6050_dev *d = self;
    uint8_t tx[1];
    uint8_t rx[MPU_BURST_LEN];
    unsigned i;
    bsl_err_t rc;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U || d->bus == 0) {
        return BSL_ERR_MPU_NOT_READY;
    }
    tx[0] = MPU_REG_ACCEL_XOUT_H;
    rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, 1U, rx, MPU_BURST_LEN);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    for (i = 0U; i < 3U; i++) {
        if (acc != 0) {
            acc[i] = mpu_be16(&rx[i * 2U]);
        }
        if (gyro != 0) {
            gyro[i] = mpu_be16(&rx[8U + i * 2U]);
        }
    }
    if (temp != 0) {
        *temp = mpu_be16(&rx[6U]);
    }
    return BSL_OK;
}

static bsl_node_t s_bsl_mpu_node = {
    "mpu6050",
    &s_mpu_devs[0],
    0,
};

void bsl_mpu6050_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_mpu_node);
}

static void __attribute__((constructor)) bsl_mpu6050_register_node_ctor(void)
{
    bsl_mpu6050_register_node();
}

bsl_mpu6050_handle_t bsl_mpu6050_open(unsigned index)
{
    if (index >= BSL_MPU6050_MAX_INSTANCES) {
        return 0;
    }
    s_mpu_devs[index].index = (uint8_t)index;
    bsl_mpu6050_register_node();
    return &s_mpu_devs[index];
}
