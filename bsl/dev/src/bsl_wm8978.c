/* 板载音频编解码 WM8978 驱动：bsl_wm8978.c
 * 这颗 2-wire 控制口只能写不能读（见头注释），所以本文件只有写路径：
 * 地址 ACK 判在位、9 位协议写寄存器、软复位。读回、影子寄存器、音频链路配置都不在这里。
 * 总线复用 EEPROM 那条软 I2C，引脚来自 DTB，本文件不写引脚常量。
 */

#include "bsl_wm8978.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_i2c.h"

#include <stdint.h>

#define WM_NODE_COMPATIBLE "wolfson,wm8978"

struct bsl_wm8978_dev {
    uint8_t index;
    uint8_t addr;
    uint8_t ready;
    bsl_i2c_handle_t bus;
};

static struct bsl_wm8978_dev s_wm_devs[BSL_WM8978_MAX_INSTANCES];

static bsl_err_t wm_write(struct bsl_wm8978_dev *d, uint8_t reg, uint16_t value)
{
    uint8_t tx[2];
    bsl_err_t rc;

    if (d == 0 || d->bus == 0) {
        return BSL_ERR_WM_NOT_READY;
    }
    if (reg > 0x7FU) {
        return BSL_ERR_INVAL;
    }
    tx[0] = (uint8_t)(((reg & 0x7FU) << 1) | ((value >> 8) & 0x01U));
    tx[1] = (uint8_t)(value & 0xFFU);
    rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, 2U, 0, 0U);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    return BSL_OK;
}

bsl_err_t bsl_wm8978_handle_reg_write(bsl_wm8978_handle_t self, uint8_t reg,
                                      uint16_t value)
{
    return wm_write((struct bsl_wm8978_dev *)self, reg, value);
}

static bsl_err_t wm_dev_init(struct bsl_wm8978_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t addr = BSL_WM8978_ADDR;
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
    node = bsl_fdt_find(WM_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == 0 || bsl_fdt_prop_u32(node, "reg", &addr) == 0 || addr > 0x7FU) {
        g_bsl_last_error = BSL_ERR_WM_NODE;
        return BSL_ERR_WM_NODE;
    }
    if (bsl_fdt_prop_u32(node, "bus-index", &bus_index) == 0) {
        bus_index = 0U;
    }
    d->addr = (uint8_t)addr;
    if (d->bus == 0) {
        d->bus = bsl_i2c_open((unsigned)bus_index);
    }
    if (d->bus == 0) {
        g_bsl_last_error = BSL_ERR_WM_IO;
        return BSL_ERR_WM_IO;
    }
    rc = bsl_i2c_handle_init(d->bus);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    /* 先复位：上电或热复位后码流寄存器可能停在半配置状态。复位写本身也是一次
     * 真实事务——它被 ACK 就说明 0x1A 上确实有器件在应答。 */
    rc = wm_write(d, BSL_WM8978_REG_RESET, 0x000U);
    if (rc != BSL_OK) {
        return rc;
    }
    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_err_t bsl_wm8978_handle_init(bsl_wm8978_handle_t self)
{
    if (self == 0) {
        return BSL_ERR_INVAL;
    }
    return wm_dev_init((struct bsl_wm8978_dev *)self);
}

static bsl_node_t s_bsl_wm_node = {
    "wm8978",
    &s_wm_devs[0],
    0,
};

void bsl_wm8978_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_wm_node);
}

static void __attribute__((constructor)) bsl_wm8978_register_node_ctor(void)
{
    bsl_wm8978_register_node();
}

bsl_wm8978_handle_t bsl_wm8978_open(unsigned index)
{
    if (index >= BSL_WM8978_MAX_INSTANCES) {
        return 0;
    }
    s_wm_devs[index].index = (uint8_t)index;
    bsl_wm8978_register_node();
    return &s_wm_devs[index];
}
