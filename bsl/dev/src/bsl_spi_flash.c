/* 板载 SPI NOR Flash 驱动（W25Q256JV，32 MB）：bsl_spi_flash.c
 * 寄存器级驱动：JEDEC ID 对表、状态轮询、读、页写、扇区擦。
 * 文件系统与磨损均衡不在本层（见 bsl_spi_flash.h 头注释）。
 * 总线来自 bsl_spi（软件模拟），引脚来自 DTB，本文件不写引脚常量。
 */

#include "bsl_spi_flash.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_i2c.h" /* 复用 bsl_i2c_delay_us 做擦写等待 */
#include "bsl_spi.h"

#include <stdint.h>

#define NOR_NODE_COMPATIBLE "winbond,w25q256"
#define NOR_JEDEC_MFR_WINBOND 0xEFU
#define NOR_CAP_16MB 0x18U
#define NOR_CAP_32MB 0x19U
#define NOR_CAP_64MB 0x20U

#define NOR_CMD_WRITE_ENABLE 0x06U
#define NOR_CMD_READ_STATUS1 0x05U
#define NOR_CMD_READ_DATA 0x03U
#define NOR_CMD_PAGE_PROGRAM 0x02U
#define NOR_CMD_SECTOR_ERASE 0x20U
#define NOR_CMD_JEDEC_ID 0x9FU

#define NOR_STATUS_BUSY 0x01U
#define NOR_STATUS_WEL 0x02U

/* 擦写等待：页写典型 0.7 ms / 最大 3 ms，扇区擦典型 45 ms / 最大 400 ms。
 * 上限按最大值 ×1.5 给足，超了就报超时而不是无限等。 */
#define NOR_PROGRAM_POLL_US 200U
#define NOR_PROGRAM_TRIES 500U
#define NOR_ERASE_POLL_US 1000U
#define NOR_ERASE_TRIES 700U

struct bsl_spi_flash_dev {
    uint8_t index;
    uint8_t ready;
    uint8_t jedec[3];
    uint32_t dts_size;
    bsl_spi_handle_t bus;
};

static struct bsl_spi_flash_dev s_nor_devs[BSL_SPI_FLASH_MAX_INSTANCES];

/* 发一条"命令 + 可选 3 字节地址 + 可选数据"的事务。cs 由这里包住。 */
static bsl_err_t nor_cmd(struct bsl_spi_flash_dev *d, uint8_t cmd,
                         int with_addr, uint32_t addr, uint8_t *buf,
                         unsigned len, int reading)
{
    uint8_t head[4];
    unsigned head_len = with_addr ? 4U : 1U;
    bsl_err_t rc;

    if (d->bus == 0) {
        return BSL_ERR_NOR_NOT_READY;
    }
    head[0] = cmd;
    head[1] = (uint8_t)((addr >> 16) & 0xFFU);
    head[2] = (uint8_t)((addr >> 8) & 0xFFU);
    head[3] = (uint8_t)(addr & 0xFFU);

    rc = bsl_spi_handle_select(d->bus, 1);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = bsl_spi_handle_transfer(d->bus, head, 0, head_len);
    if (rc == BSL_OK && len != 0U) {
        if (reading != 0) {
            rc = bsl_spi_handle_transfer(d->bus, 0, buf, len);
        } else {
            rc = bsl_spi_handle_transfer(d->bus, buf, 0, len);
        }
    }
    (void)bsl_spi_handle_select(d->bus, 0);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
    }
    return rc;
}

static bsl_err_t nor_wait_idle(struct bsl_spi_flash_dev *d, uint32_t poll_us,
                               uint32_t tries)
{
    uint8_t status = 0U;
    uint32_t i;
    bsl_err_t rc;

    for (i = 0U; i < tries; i++) {
        rc = nor_cmd(d, NOR_CMD_READ_STATUS1, 0, 0U, &status, 1U, 1);
        if (rc != BSL_OK) {
            return rc;
        }
        if ((status & NOR_STATUS_BUSY) == 0U) {
            return BSL_OK;
        }
        bsl_i2c_delay_us(poll_us);
    }
    g_bsl_last_error = BSL_ERR_NOR_TIMEOUT;
    return BSL_ERR_NOR_TIMEOUT;
}

static bsl_err_t nor_write_enable(struct bsl_spi_flash_dev *d)
{
    bsl_err_t rc = nor_cmd(d, NOR_CMD_WRITE_ENABLE, 0, 0U, 0, 0U, 0);

    if (rc != BSL_OK) {
        return rc;
    }
    return BSL_OK;
}

static bsl_err_t nor_dev_init(struct bsl_spi_flash_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t bus_index = 0U;
    uint32_t size = 0U;
    uint8_t id[3];
    bsl_err_t rc;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    node = bsl_fdt_find(NOR_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == 0) {
        g_bsl_last_error = BSL_ERR_NOR_NODE;
        return BSL_ERR_NOR_NODE;
    }
    if (bsl_fdt_prop_u32(node, "bus-index", &bus_index) == 0) {
        bus_index = 0U;
    }
    d->dts_size = (bsl_fdt_prop_u32(node, "size", &size) != 0) ? size : 0U;

    if (d->bus == 0) {
        d->bus = bsl_spi_open((unsigned)bus_index);
    }
    if (d->bus == 0) {
        g_bsl_last_error = BSL_ERR_SPI_BUS;
        return BSL_ERR_SPI_BUS;
    }
    rc = bsl_spi_handle_init(d->bus);
    if (rc != BSL_OK) {
        return rc;
    }
    /* 上电后片选可能还残留低电平（上一轮复位在事务中途），先释放再读 ID。 */
    (void)bsl_spi_handle_select(d->bus, 0);
    bsl_i2c_delay_us(50U);

    rc = nor_cmd(d, NOR_CMD_JEDEC_ID, 0, 0U, id, 3U, 1);
    if (rc != BSL_OK) {
        return rc;
    }
    if (id[0] != NOR_JEDEC_MFR_WINBOND ||
        (id[2] != NOR_CAP_16MB && id[2] != NOR_CAP_32MB &&
         id[2] != NOR_CAP_64MB)) {
        g_bsl_last_error = BSL_ERR_NOR_ID;
        return BSL_ERR_NOR_ID;
    }
    d->jedec[0] = id[0];
    d->jedec[1] = id[1];
    d->jedec[2] = id[2];
    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_err_t bsl_spi_flash_handle_init(bsl_spi_flash_handle_t self)
{
    if (self == 0) {
        return BSL_ERR_INVAL;
    }
    return nor_dev_init(self);
}

bsl_err_t bsl_spi_flash_handle_id(bsl_spi_flash_handle_t self, uint8_t *out3)
{
    struct bsl_spi_flash_dev *d = self;
    bsl_err_t rc;

    if (d == 0 || out3 == 0) {
        return BSL_ERR_INVAL;
    }
    rc = nor_cmd(d, NOR_CMD_JEDEC_ID, 0, 0U, out3, 3U, 1);
    if (rc == BSL_OK) {
        d->jedec[0] = out3[0];
        d->jedec[1] = out3[1];
        d->jedec[2] = out3[2];
    }
    return rc;
}

bsl_err_t bsl_spi_flash_handle_status(bsl_spi_flash_handle_t self,
                                      uint8_t *status)
{
    struct bsl_spi_flash_dev *d = self;

    if (d == 0 || status == 0) {
        return BSL_ERR_INVAL;
    }
    return nor_cmd(d, NOR_CMD_READ_STATUS1, 0, 0U, status, 1U, 1);
}

bsl_err_t bsl_spi_flash_handle_size(bsl_spi_flash_handle_t self, uint32_t *size)
{
    struct bsl_spi_flash_dev *d = self;

    if (d == 0 || size == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->dts_size != 0U) {
        *size = d->dts_size;
        return BSL_OK;
    }
    if (d->jedec[2] == NOR_CAP_64MB) {
        *size = 64U * 1024U * 1024U;
    } else if (d->jedec[2] == NOR_CAP_32MB) {
        *size = 32U * 1024U * 1024U;
    } else if (d->jedec[2] == NOR_CAP_16MB) {
        *size = 16U * 1024U * 1024U;
    } else {
        return BSL_ERR_NOR_ID;
    }
    return BSL_OK;
}

bsl_err_t bsl_spi_flash_handle_read(bsl_spi_flash_handle_t self, uint32_t addr,
                                    uint8_t *buf, unsigned len)
{
    struct bsl_spi_flash_dev *d = self;

    if (d == 0 || buf == 0 || len == 0U) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_NOR_NOT_READY;
    }
    return nor_cmd(d, NOR_CMD_READ_DATA, 1, addr, buf, len, 1);
}

bsl_err_t bsl_spi_flash_handle_page_program(bsl_spi_flash_handle_t self,
                                            uint32_t addr, const uint8_t *data,
                                            unsigned len)
{
    struct bsl_spi_flash_dev *d = self;
    bsl_err_t rc;

    if (d == 0 || data == 0 || len == 0U || len > BSL_SPI_FLASH_PAGE_SIZE) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_NOR_NOT_READY;
    }
    /* 页内不越界是调用方的责任，但越界写会静默绕回本页开头（芯片行为），
     * 所以在边界上直接拒掉，比事后发现数据错位好。 */
    if ((addr % BSL_SPI_FLASH_PAGE_SIZE) + len > BSL_SPI_FLASH_PAGE_SIZE) {
        return BSL_ERR_INVAL;
    }
    rc = nor_wait_idle(d, NOR_PROGRAM_POLL_US, NOR_PROGRAM_TRIES);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = nor_write_enable(d);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = nor_cmd(d, NOR_CMD_PAGE_PROGRAM, 1, addr, (uint8_t *)data, len, 0);
    if (rc != BSL_OK) {
        return rc;
    }
    return nor_wait_idle(d, NOR_PROGRAM_POLL_US, NOR_PROGRAM_TRIES);
}

bsl_err_t bsl_spi_flash_handle_sector_erase(bsl_spi_flash_handle_t self,
                                            uint32_t addr)
{
    struct bsl_spi_flash_dev *d = self;
    bsl_err_t rc;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_NOR_NOT_READY;
    }
    addr &= ~(uint32_t)(BSL_SPI_FLASH_SECTOR_SIZE - 1U);
    rc = nor_wait_idle(d, NOR_ERASE_POLL_US, NOR_ERASE_TRIES);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = nor_write_enable(d);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = nor_cmd(d, NOR_CMD_SECTOR_ERASE, 1, addr, 0, 0U, 0);
    if (rc != BSL_OK) {
        return rc;
    }
    return nor_wait_idle(d, NOR_ERASE_POLL_US, NOR_ERASE_TRIES);
}

static bsl_node_t s_bsl_nor_node = {
    "spi_flash",
    &s_nor_devs[0],
    0,
};

void bsl_spi_flash_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_nor_node);
}

static void __attribute__((constructor)) bsl_spi_flash_register_node_ctor(void)
{
    bsl_spi_flash_register_node();
}

bsl_spi_flash_handle_t bsl_spi_flash_open(unsigned index)
{
    if (index >= BSL_SPI_FLASH_MAX_INSTANCES) {
        return 0;
    }
    s_nor_devs[index].index = (uint8_t)index;
    bsl_spi_flash_register_node();
    return &s_nor_devs[index];
}
