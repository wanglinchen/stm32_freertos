/* 板载三合一 AP3216C 驱动：bsl_ap3216c.c
 * 寄存器级驱动：置连续测量模式、6 字节突发读（IR / ALS / PS）。
 * 照度换算、接近阈值、手势识别不在本层（见 bsl_ap3216c.h 头注释）。
 * 总线复用 EEPROM 那条软 I2C，引脚来自 DTB，本文件不写引脚常量。
 */

#include "bsl_ap3216c.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_i2c.h"

#include <stdint.h>

#define AP_NODE_COMPATIBLE "liteon,ap3216c"
#define AP_DEFAULT_ADDR 0x1EU

#define AP_REG_SYSTEM 0x00U
#define AP_REG_IR_LOW 0x0AU

/* 系统寄存器 bit2 是软件复位（自清），bit1..0 是模式：1=ALS，2=PS+ALS+IR，3=ALS+IR。
 * 取 2：三组一起跑，一次突发读能拿到同一时刻的样本。 */
#define AP_MODE_PS_ALS_IR 0x02U
/* 首轮转换时间（datasheet：置模式后 100 ms 内出稳定数据）。只等一次，不进周期任务。 */
#define AP_FIRST_CONV_US 100000U

/* 0x0A..0x0F：IR(2) ALS(2) PS(2)，各低字节在前。 */
#define AP_BURST_LEN 6U

struct bsl_ap3216c_dev {
    uint8_t index;
    uint8_t addr;
    uint8_t ready;
    bsl_i2c_handle_t bus;
};

static struct bsl_ap3216c_dev s_ap_devs[BSL_AP3216C_MAX_INSTANCES];

/* init 期专用：只查总线，不看 ready。 */
static bsl_err_t ap_xfer(struct bsl_ap3216c_dev *d, const uint8_t *tx,
                         unsigned tx_len, uint8_t *rx, unsigned rx_len)
{
    bsl_err_t rc;

    if (d == 0 || d->bus == 0) {
        return BSL_ERR_AP_NOT_READY;
    }
    rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, tx_len, rx, rx_len);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    return BSL_OK;
}

static bsl_err_t ap_write_reg(struct bsl_ap3216c_dev *d, uint8_t reg,
                              uint8_t value)
{
    uint8_t tx[2];

    tx[0] = reg;
    tx[1] = value;
    return ap_xfer(d, tx, 2U, 0, 0U);
}

static bsl_err_t ap_dev_init(struct bsl_ap3216c_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t addr = AP_DEFAULT_ADDR;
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
    node = bsl_fdt_find(AP_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == 0 || bsl_fdt_prop_u32(node, "reg", &addr) == 0 || addr > 0x7FU) {
        g_bsl_last_error = BSL_ERR_AP_NODE;
        return BSL_ERR_AP_NODE;
    }
    if (bsl_fdt_prop_u32(node, "bus-index", &bus_index) == 0) {
        bus_index = 0U;
    }
    d->addr = (uint8_t)addr;
    if (d->bus == 0) {
        d->bus = bsl_i2c_open((unsigned)bus_index);
    }
    if (d->bus == 0) {
        g_bsl_last_error = BSL_ERR_AP_IO;
        return BSL_ERR_AP_IO;
    }
    rc = bsl_i2c_handle_init(d->bus);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    /* 不先 probe：本颗没有 ID 寄存器，写模式就是"在不在"的第一次实打实检验，
     * 写不进去会 NACK，效果和 probe 一样，还省一次事务。 */
    rc = ap_write_reg(d, AP_REG_SYSTEM, AP_MODE_PS_ALS_IR);
    if (rc != BSL_OK) {
        return rc;
    }
    bsl_i2c_delay_us(AP_FIRST_CONV_US);
    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_err_t bsl_ap3216c_handle_init(bsl_ap3216c_handle_t self)
{
    if (self == 0) {
        return BSL_ERR_INVAL;
    }
    return ap_dev_init(self);
}

bsl_err_t bsl_ap3216c_handle_probe(bsl_ap3216c_handle_t self)
{
    struct bsl_ap3216c_dev *d = self;

    if (d == 0 || d->bus == 0) {
        return BSL_ERR_AP_NOT_READY;
    }
    return bsl_i2c_handle_probe(d->bus, d->addr);
}

bsl_err_t bsl_ap3216c_handle_read_all(bsl_ap3216c_handle_t self,
                                      bsl_ap3216c_sample_t *sample)
{
    struct bsl_ap3216c_dev *d = self;
    uint8_t rx[AP_BURST_LEN];
    uint8_t tx[1];
    bsl_err_t rc;

    if (d == 0 || sample == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_AP_NOT_READY;
    }
    tx[0] = AP_REG_IR_LOW;
    rc = ap_xfer(d, tx, 1U, rx, AP_BURST_LEN);
    if (rc != BSL_OK) {
        return rc;
    }
    /* 低字节在前（与 MPU6050 的高字节在前正好相反，按各自 datasheet）。 */
    sample->ir = (uint16_t)((uint16_t)rx[0] | ((uint16_t)rx[1] << 8));
    sample->als = (uint16_t)((uint16_t)rx[2] | ((uint16_t)rx[3] << 8));
    sample->ps = (uint16_t)((uint16_t)rx[4] | ((uint16_t)rx[5] << 8));
    return BSL_OK;
}

static bsl_node_t s_bsl_ap_node = {
    "ap3216c",
    &s_ap_devs[0],
    0,
};

void bsl_ap3216c_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_ap_node);
}

static void __attribute__((constructor)) bsl_ap3216c_register_node_ctor(void)
{
    bsl_ap3216c_register_node();
}

bsl_ap3216c_handle_t bsl_ap3216c_open(unsigned index)
{
    if (index >= BSL_AP3216C_MAX_INSTANCES) {
        return 0;
    }
    s_ap_devs[index].index = (uint8_t)index;
    bsl_ap3216c_register_node();
    return &s_ap_devs[index];
}
