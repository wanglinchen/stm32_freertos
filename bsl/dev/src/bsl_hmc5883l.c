/* 板载三轴磁力计 HMC5883L 驱动：bsl_hmc5883l.c
 * 寄存器级驱动：识别寄存器对表、增益/模式配置、6 字节突发读（X/Z/Y 序）。
 * 航向解算、磁偏角、软硬铁补偿不在本层（见 bsl_hmc5883l.h 头注释）。
 * 总线复用 EEPROM 那条软 I2C，引脚来自 DTB，本文件不写引脚常量。
 */

#include "bsl_hmc5883l.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_i2c.h"

#include <stdint.h>

#define HMC_NODE_COMPATIBLE "honeywell,hmc5883l"
#define HMC_DEFAULT_ADDR 0x1EU

#define HMC_REG_CRA 0x00U
#define HMC_REG_CRB 0x01U
#define HMC_REG_MODE 0x02U
#define HMC_REG_DATA_X_H 0x03U
#define HMC_REG_ID_A 0x0AU

#define HMC_CRA_8AVG_15HZ 0x70U  /* MA=11（8 次平均）、DO=100（15 Hz）、正常测量 */
#define HMC_CRB_GAIN_1_3GA 0x20U /* GN=001：±1.3 Ga，1090 LSB/Ga */
#define HMC_MODE_CONTINUOUS 0x00U

/* 0x0A..0x0C 必须是 "H43"：H=0x48、4=0x34、3=0x33。别家 0x1E 的片子
 * （例如 AP3216C）在这一段一定拼不出这三个字节，所以它同时是"这颗是谁"的判据。 */
#define HMC_ID_A_CHAR 'H'
#define HMC_ID_B_CHAR '4'
#define HMC_ID_C_CHAR '3'

/* 0x03 起 6 字节：X(2) Z(2) Y(2)，各高字节在前。 */
#define HMC_BURST_LEN 6U

struct bsl_hmc5883l_dev {
    uint8_t index;
    uint8_t addr;
    uint8_t ready;
    uint8_t id[3];
    bsl_i2c_handle_t bus;
};

static struct bsl_hmc5883l_dev s_hmc_devs[BSL_HMC5883L_MAX_INSTANCES];

/* init 期专用：只查总线是否起来，不看 ready（ready 由 init 自己置位）。 */
static bsl_err_t hmc_xfer(struct bsl_hmc5883l_dev *d, const uint8_t *tx,
                          unsigned tx_len, uint8_t *rx, unsigned rx_len)
{
    bsl_err_t rc;

    if (d == 0 || d->bus == 0) {
        return BSL_ERR_HMC_NOT_READY;
    }
    rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, tx_len, rx, rx_len);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    return BSL_OK;
}

static bsl_err_t hmc_read_raw(struct bsl_hmc5883l_dev *d, uint8_t reg,
                              uint8_t *buf, unsigned len)
{
    uint8_t tx[1];

    if (buf == 0 || len == 0U) {
        return BSL_ERR_INVAL;
    }
    tx[0] = reg;
    return hmc_xfer(d, tx, 1U, buf, len);
}

static bsl_err_t hmc_write_reg(struct bsl_hmc5883l_dev *d, uint8_t reg,
                               uint8_t value)
{
    uint8_t tx[2];

    tx[0] = reg;
    tx[1] = value;
    return hmc_xfer(d, tx, 2U, 0, 0U);
}

static bsl_err_t hmc_dev_init(struct bsl_hmc5883l_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t addr = HMC_DEFAULT_ADDR;
    uint32_t bus_index = 0U;
    bsl_err_t rc;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    node = bsl_fdt_find(HMC_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == 0 || bsl_fdt_prop_u32(node, "reg", &addr) == 0 || addr > 0x7FU) {
        g_bsl_last_error = BSL_ERR_HMC_NODE;
        return BSL_ERR_HMC_NODE;
    }
    if (bsl_fdt_prop_u32(node, "bus-index", &bus_index) == 0) {
        bus_index = 0U;
    }
    d->addr = (uint8_t)addr;
    if (d->bus == 0) {
        d->bus = bsl_i2c_open((unsigned)bus_index);
    }
    if (d->bus == 0) {
        g_bsl_last_error = BSL_ERR_HMC_IO;
        return BSL_ERR_HMC_IO;
    }
    rc = bsl_i2c_handle_init(d->bus);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    rc = hmc_read_raw(d, HMC_REG_ID_A, d->id, 3U);
    if (rc != BSL_OK) {
        return rc;
    }
    if (d->id[0] != (uint8_t)HMC_ID_A_CHAR || d->id[1] != (uint8_t)HMC_ID_B_CHAR ||
        d->id[2] != (uint8_t)HMC_ID_C_CHAR) {
        g_bsl_last_error = BSL_ERR_HMC_ID;
        return BSL_ERR_HMC_ID;
    }
    /* 配置顺序按 datasheet：CRA（平均/频率）→ CRB（增益）→ MODE（连续测量）。 */
    rc = hmc_write_reg(d, HMC_REG_CRA, HMC_CRA_8AVG_15HZ);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = hmc_write_reg(d, HMC_REG_CRB, HMC_CRB_GAIN_1_3GA);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = hmc_write_reg(d, HMC_REG_MODE, HMC_MODE_CONTINUOUS);
    if (rc != BSL_OK) {
        return rc;
    }
    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_err_t bsl_hmc5883l_handle_init(bsl_hmc5883l_handle_t self)
{
    if (self == 0) {
        return BSL_ERR_INVAL;
    }
    return hmc_dev_init(self);
}

bsl_err_t bsl_hmc5883l_handle_probe(bsl_hmc5883l_handle_t self)
{
    struct bsl_hmc5883l_dev *d = self;

    if (d == 0 || d->bus == 0) {
        return BSL_ERR_HMC_NOT_READY;
    }
    return bsl_i2c_handle_probe(d->bus, d->addr);
}

bsl_err_t bsl_hmc5883l_handle_id(bsl_hmc5883l_handle_t self, uint8_t *out3)
{
    struct bsl_hmc5883l_dev *d = self;
    bsl_err_t rc;

    if (d == 0 || out3 == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_HMC_NOT_READY;
    }
    rc = hmc_read_raw(d, HMC_REG_ID_A, out3, 3U);
    if (rc == BSL_OK) {
        d->id[0] = out3[0];
        d->id[1] = out3[1];
        d->id[2] = out3[2];
    }
    return rc;
}

static int16_t hmc_be16(const uint8_t *p)
{
    return (int16_t)(((int16_t)p[0] << 8) | (int16_t)p[1]);
}

bsl_err_t bsl_hmc5883l_handle_read_field(bsl_hmc5883l_handle_t self,
                                         int16_t *field)
{
    struct bsl_hmc5883l_dev *d = self;
    uint8_t buf[HMC_BURST_LEN];
    unsigned i;
    bsl_err_t rc;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_HMC_NOT_READY;
    }
    rc = hmc_read_raw(d, HMC_REG_DATA_X_H, buf, HMC_BURST_LEN);
    if (rc != BSL_OK) {
        return rc;
    }
    for (i = 0U; i < 3U; i++) {
        if (field != 0) {
            /* 寄存器顺序是 X / Z / Y，这里按芯片顺序原样交出，不重排。 */
            field[i] = hmc_be16(&buf[i * 2U]);
        }
    }
    return BSL_OK;
}

static bsl_node_t s_bsl_hmc_node = {
    "hmc5883l",
    &s_hmc_devs[0],
    0,
};

void bsl_hmc5883l_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_hmc_node);
}

static void __attribute__((constructor)) bsl_hmc5883l_register_node_ctor(void)
{
    bsl_hmc5883l_register_node();
}

bsl_hmc5883l_handle_t bsl_hmc5883l_open(unsigned index)
{
    if (index >= BSL_HMC5883L_MAX_INSTANCES) {
        return 0;
    }
    s_hmc_devs[index].index = (uint8_t)index;
    bsl_hmc5883l_register_node();
    return &s_hmc_devs[index];
}
