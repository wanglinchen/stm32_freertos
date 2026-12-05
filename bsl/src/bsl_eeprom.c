/* 板载 EEPROM 驱动：bsl_eeprom.c
 * 目标板：野火 F429 挑战者 V2，AT24C02 挂 I2C1（PB6/PB7），地址 0x50。
 *
 * 只做板级事实：从 DTB 的 atmel,24c02 节点读 reg（7 位地址），余下的字节
 * 地址读、页写、写周期等待是 24C02 的器件协议，不掺业务语义。
 *
 * 写周期：24C02 每写完一页内部要 5 ms 自擦写，期间不响应任何访问。这里用
 * 固定 5 ms 等待而不是 ACK 轮询 —— 器件就在板上、页写频率低，5 ms 的确定性
 * 比轮询更省代码，也不会在器件异常时死等。若将来要压整片写入时间，再换轮询。
 */

#include "bsl_eeprom.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "bsl_i2c.h"

#include <stdint.h>
#include <string.h>

#define EEPROM_NODE_COMPATIBLE "atmel,24c02"
#define EEPROM_DEFAULT_ADDR 0x50U
#define EEPROM_WRITE_MS 5U

struct bsl_eeprom_dev {
    bsl_i2c_handle_t bus;
    uint8_t addr;
    uint8_t ready;
};

static struct bsl_eeprom_dev s_eeprom_dev;

static bsl_err_t bsl_eeprom_dev_init(void)
{
    bsl_fdt_node_t node;
    uint32_t addr = EEPROM_DEFAULT_ADDR;
    int rc;

    if (s_eeprom_dev.ready != 0U) {
        return BSL_OK;
    }

    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }
    node = bsl_fdt_find(EEPROM_NODE_COMPATIBLE, 0U);
    if (node == NULL) {
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }
    if (bsl_fdt_prop_u32(node, "reg", &addr) == 0) {
        addr = EEPROM_DEFAULT_ADDR; /* 没写 reg 时按 24C02 的标准地址 */
    }
    if (addr > 0x7FU) {
        /* 24C02 的 reg 是 7 位地址；写 <0xA0> 这种 8 位形式说明 DTS 口径错了，
         * 地址会被再左移一次变成非法值，宁可现在失败。 */
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }

    s_eeprom_dev.bus = bsl_i2c_open();
    if (s_eeprom_dev.bus == 0) {
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }
    rc = (int)bsl_i2c_handle_init(s_eeprom_dev.bus);
    if (rc != (int)BSL_OK) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }

    s_eeprom_dev.addr = (uint8_t)addr;
    s_eeprom_dev.ready = 1U;
    return BSL_OK;
}

bsl_err_t bsl_eeprom_handle_probe(bsl_eeprom_handle_t self)
{
    struct bsl_eeprom_dev *d = self;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_EEPROM_NOT_READY;
    }
    return bsl_i2c_handle_probe(d->bus, d->addr);
}

bsl_err_t bsl_eeprom_handle_read(bsl_eeprom_handle_t self, uint16_t offset,
                                 uint8_t *buf, unsigned len)
{
    struct bsl_eeprom_dev *d = self;
    uint8_t cmd;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_EEPROM_NOT_READY;
    }
    if (buf == NULL || len == 0U) {
        return BSL_ERR_INVAL;
    }
    if (offset >= BSL_EEPROM_SIZE || len > BSL_EEPROM_SIZE - offset) {
        return BSL_ERR_EEPROM_RANGE;
    }
    cmd = (uint8_t)offset;
    return bsl_i2c_handle_xfer(d->bus, d->addr, &cmd, 1U, buf, len);
}

bsl_err_t bsl_eeprom_handle_write(bsl_eeprom_handle_t self, uint16_t offset,
                                  const uint8_t *buf, unsigned len)
{
    struct bsl_eeprom_dev *d = self;
    uint8_t tx[1U + BSL_EEPROM_PAGE];
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_EEPROM_NOT_READY;
    }
    if (buf == NULL || len == 0U) {
        return BSL_ERR_INVAL;
    }
    if (offset >= BSL_EEPROM_SIZE || len > BSL_EEPROM_SIZE - offset) {
        return BSL_ERR_EEPROM_RANGE;
    }

    /* 24C02 的页写不能跨 8 字节页边界（跨页会回卷到页首），所以按页切。 */
    while (len != 0U) {
        unsigned room = BSL_EEPROM_PAGE - (unsigned)(offset % BSL_EEPROM_PAGE);
        unsigned chunk = (len < room) ? len : room;

        tx[0] = (uint8_t)offset;
        memcpy(&tx[1], buf, chunk);
        rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, chunk + 1U, NULL, 0U);
        if (rc != BSL_OK) {
            return rc;
        }
        bsl_i2c_delay_us(EEPROM_WRITE_MS * 1000U);

        offset = (uint16_t)(offset + chunk);
        buf += chunk;
        len -= chunk;
    }
    return BSL_OK;
}

static bsl_node_t s_bsl_eeprom_node = {
    "eeprom",
    &s_eeprom_dev,
    0,
};

static void __attribute__((constructor)) bsl_eeprom_register_node_ctor(void)
{
    bsl_eeprom_register_node();
}

void bsl_eeprom_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_eeprom_node);
}

bsl_eeprom_handle_t bsl_eeprom_open(void)
{
    const bsl_node_t *node;

    (void)bsl_eeprom_register_node();
    node = bsl_core_find_node("eeprom");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (bsl_eeprom_handle_t)node->data;
}

bsl_err_t bsl_eeprom_handle_init(bsl_eeprom_handle_t self)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_eeprom_dev_init();
}
