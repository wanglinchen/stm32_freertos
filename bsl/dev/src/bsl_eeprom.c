/* 板载 EEPROM 驱动：bsl_eeprom.c
 * 目标板：野火 F429 挑战者 V2，AT24C02 挂模拟 I2C1（PB6/PB7），7 位地址 0x50。
 *
 * 只做板级事实：从 DTB 的 atmel,at24 节点读 reg / size / page-size / addr-bytes，
 * 余下的随机地址读、页写、写周期等待是 AT24Cxx 的器件协议，不掺业务语义。
 * 同一份代码覆盖 24C02（8 位偏移）到 24C512（16 位偏移），换型号只改 DTB。
 *
 * 写周期：AT24Cxx 每写完一页内部要 5 ms 自擦写，期间不响应任何访问。这里用
 * 固定 5 ms 等待而不是 ACK 轮询 —— 器件就在板上、页写频率低，5 ms 的确定性
 * 比轮询更省代码，也不会在器件异常时死等。若将来要压整片写入时间，再换轮询。
 */

#include "bsl_eeprom.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "bsl_i2c.h"

#include <stdint.h>
#include <string.h>

/* 通用 compatible：DTB 里每个 AT24Cxx 节点都带这一串（具体型号串在前），
 * 驱动按它找片、按 index 区分第几片，型号差异全部落在属性上。 */
#define EEPROM_NODE_COMPATIBLE "atmel,at24"
#define EEPROM_DEFAULT_ADDR 0x50U
#define EEPROM_WRITE_MS 5U
#define EEPROM_MODEL_MAX 12U

struct bsl_eeprom_dev {
    bsl_i2c_handle_t bus;
    uint32_t size;
    uint16_t page;
    uint8_t addr;
    uint8_t addr_bytes;
    uint8_t bus_index;
    uint8_t index;
    uint8_t ready;
    char model[EEPROM_MODEL_MAX];
};

static struct bsl_eeprom_dev s_eeprom_devs[BSL_EEPROM_MAX_INSTANCES];

/* compatible = "atmel,24c02" → "at24c02"：去掉 vendor 前缀再补 "at"，与手册
 * 的型号写法一致。只做展示，不参与任何判断。 */
static void eeprom_model_build(struct bsl_eeprom_dev *d, const char *compat)
{
    const char *p = compat;
    unsigned n = 0U;

    if (compat == NULL) {
        d->model[0] = '\0';
        return;
    }
    while (p[0] != '\0' && p[0] != ',') {
        p++;
    }
    if (p[0] == ',') {
        p++;
    }
    d->model[n++] = 'a';
    d->model[n++] = 't';
    while (p[0] != '\0' && n + 1U < EEPROM_MODEL_MAX) {
        d->model[n] = p[0];
        n++;
        p++;
    }
    d->model[n] = '\0';
}

/* 把 offset 编成 1 或 2 字节的器件地址字，返回写出的字节数。 */
static unsigned eeprom_addr_cmd(struct bsl_eeprom_dev *d, uint16_t offset,
                                uint8_t *cmd)
{
    if (d->addr_bytes == 1U) {
        cmd[0] = (uint8_t)offset;
        return 1U;
    }
    cmd[0] = (uint8_t)(offset >> 8);
    cmd[1] = (uint8_t)offset;
    return 2U;
}

static bsl_err_t bsl_eeprom_dev_init(struct bsl_eeprom_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t addr = EEPROM_DEFAULT_ADDR;
    uint32_t size = BSL_EEPROM_DEFAULT_SIZE;
    uint32_t page = BSL_EEPROM_DEFAULT_PAGE;
    uint32_t addr_bytes = 0U;
    uint32_t bus_index = 0U;
    int rc;

    if (d == NULL) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    if (d->ready != 0U) {
        return BSL_OK;
    }

    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }
    node = bsl_fdt_find(EEPROM_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == NULL) {
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }
    if (bsl_fdt_prop_u32(node, "reg", &addr) == 0) {
        addr = EEPROM_DEFAULT_ADDR; /* 没写 reg 时按 24C02 的标准地址 */
    }
    if (addr > 0x7FU) {
        /* reg 是 7 位地址；写 <0xA0> 这种 8 位形式说明 DTS 口径错了，
         * 地址会被再左移一次变成非法值，宁可现在失败。 */
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }

    if (bsl_fdt_prop_u32(node, "size", &size) == 0 || size == 0U) {
        size = BSL_EEPROM_DEFAULT_SIZE;
    }
    if (size > 0x10000U) {
        /* offset 参数是 16 位，超过 64 KB 的器件表达不了编号，拒绝而不是截断。 */
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }
    if (bsl_fdt_prop_u32(node, "page-size", &page) == 0 || page == 0U) {
        page = BSL_EEPROM_DEFAULT_PAGE;
    }
    if (page > BSL_EEPROM_MAX_PAGE) {
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }
    if (bsl_fdt_prop_u32(node, "addr-bytes", &addr_bytes) == 0 || addr_bytes == 0U) {
        /* 24C02 是 8 位偏移，24C32 起是 16 位；没写属性时按容量推。 */
        addr_bytes = (size > 256U) ? 2U : 1U;
    }
    if (addr_bytes > BSL_EEPROM_MAX_ADDR_BYTES) {
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }
    if (bsl_fdt_prop_u32(node, "bus-index", &bus_index) == 0) {
        bus_index = 0U;
    }
    if (bus_index >= BSL_I2C_MAX_BUSES) {
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }

    eeprom_model_build(d, bsl_fdt_prop_string(node, "compatible"));

    d->bus = bsl_i2c_open((unsigned)bus_index);
    if (d->bus == 0) {
        g_bsl_last_error = BSL_ERR_EEPROM_NODE;
        return BSL_ERR_EEPROM_NODE;
    }
    rc = (int)bsl_i2c_handle_init(d->bus);
    if (rc != (int)BSL_OK) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }

    d->addr = (uint8_t)addr;
    d->size = size;
    d->page = (uint16_t)page;
    d->addr_bytes = (uint8_t)addr_bytes;
    d->bus_index = (uint8_t)bus_index;
    d->ready = 1U;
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
    uint8_t cmd[BSL_EEPROM_MAX_ADDR_BYTES];
    unsigned n;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_EEPROM_NOT_READY;
    }
    if (buf == NULL || len == 0U) {
        return BSL_ERR_INVAL;
    }
    if ((uint32_t)offset >= d->size ||
        len > (unsigned)(d->size - (uint32_t)offset)) {
        return BSL_ERR_EEPROM_RANGE;
    }
    n = eeprom_addr_cmd(d, offset, cmd);
    return bsl_i2c_handle_xfer(d->bus, d->addr, cmd, n, buf, len);
}

bsl_err_t bsl_eeprom_handle_write(bsl_eeprom_handle_t self, uint16_t offset,
                                  const uint8_t *buf, unsigned len)
{
    struct bsl_eeprom_dev *d = self;
    uint8_t tx[BSL_EEPROM_MAX_ADDR_BYTES + BSL_EEPROM_MAX_PAGE];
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
    if ((uint32_t)offset >= d->size ||
        len > (unsigned)(d->size - (uint32_t)offset)) {
        return BSL_ERR_EEPROM_RANGE;
    }

    /* 页写不能跨页边界（跨页会回卷到页首），按器件实际页大小切。 */
    while (len != 0U) {
        unsigned room = (unsigned)d->page - (unsigned)offset % (unsigned)d->page;
        unsigned chunk = (len < room) ? len : room;
        unsigned n = eeprom_addr_cmd(d, offset, tx);

        memcpy(&tx[n], buf, chunk);
        rc = bsl_i2c_handle_xfer(d->bus, d->addr, tx, n + chunk, NULL, 0U);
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

unsigned bsl_eeprom_handle_size(bsl_eeprom_handle_t self)
{
    struct bsl_eeprom_dev *d = self;

    if (d == NULL || d->ready == 0U) {
        return 0U;
    }
    return (unsigned)d->size;
}

const char *bsl_eeprom_handle_model(bsl_eeprom_handle_t self)
{
    struct bsl_eeprom_dev *d = self;

    if (d == NULL || d->ready == 0U) {
        return "unknown";
    }
    return d->model;
}

static bsl_node_t s_bsl_eeprom_node = {
    "eeprom",
    &s_eeprom_devs[0],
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

bsl_eeprom_handle_t bsl_eeprom_open(unsigned index)
{
    if (index >= BSL_EEPROM_MAX_INSTANCES) {
        return 0;
    }
    /* index 记在描述符里，init 用它决定解析 DTB 的第几个 atmel,at24 节点。 */
    s_eeprom_devs[index].index = (uint8_t)index;
    (void)bsl_eeprom_register_node();
    return &s_eeprom_devs[index];
}

bsl_err_t bsl_eeprom_handle_init(bsl_eeprom_handle_t self)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_eeprom_dev_init(self);
}
