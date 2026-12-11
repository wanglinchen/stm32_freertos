/* 板载 NAND Flash（W29N01HVSINA，1 Gb，FMC NAND Bank3）：bsl_nand.c
 * 寄存器级驱动：FMC PCR3/SR3/PMEM3/PATT3 + 命令/地址/数据三个窗口。
 * 头注释里的取舍（为什么默认不启用、ECC 与映射留给谁）见 bsl_nand.h。
 */

#include "bsl_nand.h"

#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define NAND_NODE_COMPATIBLE "micron,w29n01"

/* FMC NAND Bank3 三个窗口：A16 = CLE、A17 = ALE（8 位总线按字节访问）。
 * 这三个地址是控制器映射，不是板级引脚，写在这里不算散落常量。 */
#define NAND_WIN_DATA ((volatile uint8_t *)0x80000000U)
#define NAND_WIN_CMD ((volatile uint8_t *)0x80010000U)
#define NAND_WIN_ADDR ((volatile uint8_t *)0x80020000U)

/* PCR3 位（RM0090 的 FMC_PCR）：PBKEN=2、PTYP=3、PWID[5:4]、ECCEN=6、ECCPS[19:17]。
 * 本驱动走软件轮询 R/B，所以 PWAITEN 保持 0。 */
#define NAND_PCR_PBKEN 0x00000004U
#define NAND_PCR_PTYP 0x00000008U
#define NAND_PCR_PWID_8BIT 0x00000000U
#define NAND_PCR_ECCEN 0x00000040U
#define NAND_PCR_ECCPS_512 0x00000000U

/* 时序：HCLK 168 MHz 下 1 个 FMC 周期约 5.95 ns，W29N01 的 tCLS/tALS ≥ 10 ns、
 * tWP/tRP ≥ 12 ns，SET/WAIT/HOLD/HIZ 取 2/3/2/1 已留一倍以上余量。 */
#define NAND_TIM_SET 0x02U
#define NAND_TIM_WAIT 0x03U
#define NAND_TIM_HOLD 0x02U
#define NAND_TIM_HIZ 0x01U
#define NAND_TIM_ATT_SET 0x02U
#define NAND_TIM_ATT_WAIT 0x05U
#define NAND_TIM_ATT_HOLD 0x02U
#define NAND_TIM_ATT_HIZ 0x01U

#define NAND_CMD_RESET 0xFFU
#define NAND_CMD_READ_ID 0x90U
#define NAND_CMD_READ 0x00U
#define NAND_CMD_READ_TRUE 0x30U
#define NAND_CMD_PROGRAM 0x80U
#define NAND_CMD_PROGRAM_TRUE 0x10U
#define NAND_CMD_ERASE 0x60U
#define NAND_CMD_ERASE_TRUE 0xD0U
#define NAND_CMD_STATUS 0x70U

#define NAND_ST_READY 0x40U /* bit6 = 1：器件空闲 */
#define NAND_ST_FAIL 0x01U  /* bit0 = 1：上一次擦/写失败 */

/* W29N01 容量：1 Gb = 128 MB，块 128 KB，页 2 KB + 64 B 备用区。
 * DTB 给了 page-size/block-size/size 时以 DTB 为准，这几个只是回落值。 */
#define NAND_TOTAL_SIZE 0x08000000U
#define NAND_BLOCK_SIZE 0x00020000U
#define NAND_PAGE_SIZE 2048U
#define NAND_SPARE_SIZE 64U

/* 状态轮询上限：擦一块最坏 10 ms，按每次读 SR 约 2 us 估，留到 8000 次。 */
#define NAND_POLL_TRIES 8000U

/* init 填一次、之后只读。 */
static bsl_nand_geometry_t s_nand_geo;
static uint8_t s_nand_ready;

static uint32_t nand_pack_timing(uint32_t set, uint32_t wait, uint32_t hold, uint32_t hiz)
{
    return (set & 0xFFU) | ((wait & 0xFFU) << 8) | ((hold & 0xFFU) << 16) | ((hiz & 0xFFU) << 24);
}

/* 一组 gpios 每 3 格是 <&port pin flags>；flags 忽略（FMC 脚固定复用）。 */
static bsl_err_t nand_config_group(bsl_fdt_node_t node, const char *prop, unsigned want)
{
    uint32_t cells[24];
    unsigned i;
    unsigned got;

    if (want * 3U > 24U) {
        return BSL_ERR_NAND_PINS;
    }
    got = bsl_fdt_prop_cells(node, prop, cells, want * 3U);
    if (got != want * 3U) {
        return BSL_ERR_NAND_PINS;
    }
    for (i = 0U; i < want; i++) {
        bsl_fdt_node_t port_node = bsl_fdt_by_phandle(cells[i * 3U]);
        uint32_t base = 0U;
        uint32_t pin = cells[i * 3U + 1U];
        GPIO_TypeDef *port;

        if (port_node == 0 || bsl_fdt_prop_u32(port_node, "reg", &base) == 0 || pin > 15U) {
            return BSL_ERR_NAND_PINS;
        }
        port = (GPIO_TypeDef *)base;
        bsl_gpio_alternate(port, (uint16_t)(1U << pin), GPIO_AF12_FMC,
                           GPIO_NOPULL, GPIO_SPEED_FREQ_VERY_HIGH);
    }
    return BSL_OK;
}

/* 引脚全来自 DTB；缺任何一组就拒绝，避免"配一半"把总线挂死。 */
static bsl_err_t nand_config_pins(bsl_fdt_node_t node)
{
    static const char *const props[6] = {
        "data-gpios", /* DQ0..DQ7：PD14 PD15 PD0 PD1 PE7..PE10 */
        "cle-gpios",
        "ale-gpios",
        "ce-gpios",
        "re-gpios",
        "we-gpios",
    };
    unsigned i;
    bsl_err_t rc;

    for (i = 0U; i < 6U; i++) {
        unsigned want = (i == 0U) ? 8U : 1U;

        rc = nand_config_group(node, props[i], want);
        if (rc != BSL_OK) {
            return rc;
        }
    }
    return BSL_OK;
}

static void nand_cmd(uint8_t v)
{
    *NAND_WIN_CMD = v;
}

static void nand_addr(uint8_t v)
{
    *NAND_WIN_ADDR = v;
}

static uint8_t nand_data_read(void)
{
    return *NAND_WIN_DATA;
}

static void nand_data_write(uint8_t v)
{
    *NAND_WIN_DATA = v;
}

/* 轮询状态字节：bit6 就绪后看 bit0 判成功/失败。 */
static bsl_err_t nand_wait_ready(void)
{
    unsigned tries;
    uint8_t st = 0U;

    for (tries = 0U; tries < NAND_POLL_TRIES; tries++) {
        nand_cmd(NAND_CMD_STATUS);
        st = nand_data_read();
        if ((st & NAND_ST_READY) != 0U) {
            return ((st & NAND_ST_FAIL) != 0U) ? BSL_ERR_NAND_PROGRAM : BSL_OK;
        }
    }
    return BSL_ERR_NAND_TIMEOUT;
}

/* 5 拍地址：列低、列高 + 页 3 字节。 */
static void nand_address(uint32_t col, uint32_t page)
{
    nand_addr((uint8_t)(col & 0xFFU));
    nand_addr((uint8_t)((col >> 8) & 0xFFU));
    nand_addr((uint8_t)(page & 0xFFU));
    nand_addr((uint8_t)((page >> 8) & 0xFFU));
    nand_addr((uint8_t)((page >> 16) & 0xFFU));
}

bsl_err_t bsl_nand_probe(void)
{
    bsl_fdt_node_t node = bsl_fdt_find(NAND_NODE_COMPATIBLE, 0);
    const char *status;

    if (node == 0) {
        return BSL_ERR_NAND_NODE;
    }
    status = bsl_fdt_prop_string(node, "status");
    /* 本板常态：status = "disabled"（与 SDRAM 互斥）。这里只读表，不碰 FMC。 */
    if (status != 0 && status[0] == 'd' && status[1] == 'i') {
        return BSL_ERR_NAND_NODE;
    }
    return BSL_OK;
}

bsl_err_t bsl_nand_init(void)
{
    bsl_fdt_node_t node;
    bsl_err_t rc;

    rc = bsl_nand_probe();
    if (rc != BSL_OK) {
        s_nand_ready = 0U;
        return rc;
    }
    node = bsl_fdt_find(NAND_NODE_COMPATIBLE, 0);
    rc = nand_config_pins(node);
    if (rc != BSL_OK) {
        s_nand_ready = 0U;
        return rc;
    }

    /* 几何以 DTB 为准，缺属性才回落。 */
    if (bsl_fdt_prop_u32(node, "page-size", &s_nand_geo.page_size) == 0) {
        s_nand_geo.page_size = NAND_PAGE_SIZE;
    }
    if (bsl_fdt_prop_u32(node, "block-size", &s_nand_geo.block_size) == 0) {
        s_nand_geo.block_size = NAND_BLOCK_SIZE;
    }
    if (bsl_fdt_prop_u32(node, "size", &s_nand_geo.total_size) == 0) {
        s_nand_geo.total_size = NAND_TOTAL_SIZE;
    }
    s_nand_geo.block_pages = s_nand_geo.block_size / s_nand_geo.page_size;
    if (s_nand_geo.page_size < 256U || s_nand_geo.page_size > 4096U ||
        s_nand_geo.block_pages == 0U) {
        s_nand_geo.page_size = NAND_PAGE_SIZE;
        s_nand_geo.block_size = NAND_BLOCK_SIZE;
        s_nand_geo.total_size = NAND_TOTAL_SIZE;
        s_nand_geo.block_pages = NAND_BLOCK_SIZE / NAND_PAGE_SIZE;
    }
    s_nand_geo.spare_size = NAND_SPARE_SIZE;

    /* 时序与位宽：8 位总线、硬件 ECC 按 512 B 一段。 */
    FMC_Bank2_3->PMEM3 = nand_pack_timing(NAND_TIM_SET, NAND_TIM_WAIT, NAND_TIM_HOLD, NAND_TIM_HIZ);
    FMC_Bank2_3->PATT3 = nand_pack_timing(NAND_TIM_ATT_SET, NAND_TIM_ATT_WAIT,
                                         NAND_TIM_ATT_HOLD, NAND_TIM_ATT_HIZ);
    FMC_Bank2_3->PCR3 = NAND_PCR_PBKEN | NAND_PCR_PTYP | NAND_PCR_PWID_8BIT |
                        NAND_PCR_ECCEN | NAND_PCR_ECCPS_512;

    nand_cmd(NAND_CMD_RESET);
    rc = nand_wait_ready();
    if (rc != BSL_OK) {
        s_nand_ready = 0U;
        return rc;
    }
    s_nand_ready = 1U;
    return bsl_nand_read_id(s_nand_geo.id);
}

bsl_err_t bsl_nand_read_id(uint8_t id[5])
{
    unsigned i;

    if (id == 0) {
        return BSL_ERR_INVAL;
    }
    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    nand_cmd(NAND_CMD_READ_ID);
    nand_addr(0x00U);
    for (i = 0U; i < 5U; i++) {
        id[i] = nand_data_read();
    }
    /* Micron 厂商码 0x2C；不对就当这颗片子没接上（或 ALE/CLE 反了）。 */
    if (id[0] != 0x2CU) {
        return BSL_ERR_NAND_ID;
    }
    return BSL_OK;
}

bsl_err_t bsl_nand_status(uint8_t *st)
{
    if (st == 0) {
        return BSL_ERR_INVAL;
    }
    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    nand_cmd(NAND_CMD_STATUS);
    *st = nand_data_read();
    return BSL_OK;
}

bsl_err_t bsl_nand_geometry(bsl_nand_geometry_t *out)
{
    if (out == 0) {
        return BSL_ERR_INVAL;
    }
    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    *out = s_nand_geo;
    return BSL_OK;
}

bsl_err_t bsl_nand_read_page(uint32_t page, uint8_t *buf, uint32_t *ecc_out)
{
    uint32_t i;
    uint32_t ecc_i = 0U;
    bsl_err_t rc;

    if (buf == 0) {
        return BSL_ERR_INVAL;
    }
    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    if (page >= (s_nand_geo.total_size / s_nand_geo.page_size)) {
        return BSL_ERR_INVAL;
    }
    nand_cmd(NAND_CMD_READ);
    nand_address(0U, page);
    nand_cmd(NAND_CMD_READ_TRUE);
    rc = nand_wait_ready();
    if (rc != BSL_OK) {
        return rc;
    }
    for (i = 0U; i < s_nand_geo.page_size; i++) {
        buf[i] = nand_data_read();
        /* 每满 512 B 取一次硬件 ECC 码（ECCPS=512）。 */
        if (((i + 1U) % 512U) == 0U) {
            if (ecc_out != 0 && ecc_i < 4U) {
                ecc_out[ecc_i] = FMC_Bank2_3->ECCR3;
            }
            ecc_i++;
        }
    }
    return BSL_OK;
}

bsl_err_t bsl_nand_read_spare(uint32_t page, uint8_t *buf, unsigned len)
{
    unsigned i;
    bsl_err_t rc;

    if (buf == 0 || len == 0U || len > NAND_SPARE_SIZE) {
        return BSL_ERR_INVAL;
    }
    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    nand_cmd(NAND_CMD_READ);
    nand_address(s_nand_geo.page_size, page);
    nand_cmd(NAND_CMD_READ_TRUE);
    rc = nand_wait_ready();
    if (rc != BSL_OK) {
        return rc;
    }
    for (i = 0U; i < len; i++) {
        buf[i] = nand_data_read();
    }
    return BSL_OK;
}

bsl_err_t bsl_nand_program_page(uint32_t page, const uint8_t *buf)
{
    uint32_t i;

    if (buf == 0) {
        return BSL_ERR_INVAL;
    }
    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    if (page >= (s_nand_geo.total_size / s_nand_geo.page_size)) {
        return BSL_ERR_INVAL;
    }
    nand_cmd(NAND_CMD_PROGRAM);
    nand_address(0U, page);
    for (i = 0U; i < s_nand_geo.page_size; i++) {
        nand_data_write(buf[i]);
    }
    nand_cmd(NAND_CMD_PROGRAM_TRUE);
    return nand_wait_ready();
}

bsl_err_t bsl_nand_erase_block(uint32_t block)
{
    uint32_t page;

    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    if (block >= (s_nand_geo.total_size / s_nand_geo.block_size)) {
        return BSL_ERR_INVAL;
    }
    page = block * s_nand_geo.block_pages;
    nand_cmd(NAND_CMD_ERASE);
    nand_addr((uint8_t)(page & 0xFFU));
    nand_addr((uint8_t)((page >> 8) & 0xFFU));
    nand_addr((uint8_t)((page >> 16) & 0xFFU));
    nand_cmd(NAND_CMD_ERASE_TRUE);
    return nand_wait_ready();
}

bsl_err_t bsl_nand_bad_block(uint32_t block, int *bad)
{
    uint8_t mark = 0xFFU;
    bsl_err_t rc;

    if (bad == 0) {
        return BSL_ERR_INVAL;
    }
    if (s_nand_ready == 0U) {
        return BSL_ERR_NAND_NOT_READY;
    }
    rc = bsl_nand_read_spare(block * s_nand_geo.block_pages, &mark, 1U);
    if (rc != BSL_OK) {
        return rc;
    }
    *bad = (mark != 0xFFU) ? 1 : 0; /* 出厂坏块：备用区第 0 字节不是 0xFF */
    return BSL_OK;
}

bsl_err_t bsl_nand_selftest(int destructive, uint8_t *page_buf)
{
    bsl_nand_geometry_t geo;
    uint32_t page;
    uint32_t last_block;
    int bad = 0;
    uint8_t st = 0U;
    bsl_err_t rc;

    rc = bsl_nand_init();
    if (rc != BSL_OK) {
        return rc;
    }
    rc = bsl_nand_status(&st);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = bsl_nand_geometry(&geo);
    if (rc != BSL_OK) {
        return rc;
    }
    last_block = (geo.total_size / geo.block_size) - 1U;
    page = last_block * geo.block_pages;
    /* 页缓冲由调用方给：2 KB 落 .bss 会顶穿 16 KB 预算，落栈会顶穿 shell
     * 栈，所以本层不自己备缓冲。page_buf 为空只验 ID/状态/坏块标记。 */
    if (page_buf != 0) {
        rc = bsl_nand_read_page(page, page_buf, 0);
        if (rc != BSL_OK) {
            return rc;
        }
    }
    rc = bsl_nand_bad_block(last_block, &bad);
    if (rc != BSL_OK) {
        return rc;
    }
    if (destructive != 0 && page_buf != 0) {
        rc = bsl_nand_erase_block(last_block);
        if (rc != BSL_OK) {
            return rc;
        }
        rc = bsl_nand_program_page(page, page_buf);
        if (rc != BSL_OK) {
            return rc;
        }
    }
    return BSL_OK;
}
