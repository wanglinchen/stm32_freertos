/* 板级 SPI 总线（软件模拟）：bsl_spi.c
 * 目标板：野火 F429 挑战者 V2，SPI_FLASH 挂 SPI5 引脚 PF6=CS / PF7=SCK /
 * PF8=MISO(SO_IO1) / PF9=MOSI(SI_IO0)，引脚全部来自 DTB，本文件不写引脚常量。
 *
 * mode 0：空闲 SCK=低，MOSI 在下降沿换值、MISO 在上升沿采样（datasheet 时序）。
 * 每次位操作都有半周期延时，因此速度由 clock-frequency 决定，与 CPU 主频无关。
 */

#include "bsl_spi.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "bsl_i2c.h" /* 复用 bsl_i2c_delay_us 的 DWT 忙等 */
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SPI_NODE_COMPATIBLE "brd,spi-gpio"
#define SPI_DEFAULT_HZ 1000000U

struct bsl_spi_dev {
    GPIO_TypeDef *sck_port;
    uint16_t sck_pin;
    GPIO_TypeDef *mosi_port;
    uint16_t mosi_pin;
    GPIO_TypeDef *miso_port;
    uint16_t miso_pin;
    GPIO_TypeDef *cs_port;
    uint16_t cs_pin;
    uint32_t half_us;
    uint8_t index;
    uint8_t ready;
};

static struct bsl_spi_dev s_spi_devs[BSL_SPI_MAX_BUSES];

static void spi_sck(struct bsl_spi_dev *d, int high)
{
    HAL_GPIO_WritePin(d->sck_port, d->sck_pin,
                      (high != 0) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void spi_mosi(struct bsl_spi_dev *d, int high)
{
    HAL_GPIO_WritePin(d->mosi_port, d->mosi_pin,
                      (high != 0) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void spi_cs(struct bsl_spi_dev *d, int low)
{
    HAL_GPIO_WritePin(d->cs_port, d->cs_pin,
                      (low != 0) ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static int spi_miso(struct bsl_spi_dev *d)
{
    return (HAL_GPIO_ReadPin(d->miso_port, d->miso_pin) == GPIO_PIN_SET) ? 1 : 0;
}

/* 一根 gpios（<&port pin flags> 三格）解析成 port/pin，失败写 g_bsl_last_error。 */
static bsl_err_t spi_parse_gpio(bsl_fdt_node_t node, const char *prop,
                                GPIO_TypeDef **port, uint16_t *pin)
{
    uint32_t cells[3];
    bsl_fdt_node_t port_node;
    uint32_t base = 0U;

    if (bsl_fdt_prop_cells(node, prop, cells, 3U) != 3U) {
        g_bsl_last_error = BSL_ERR_SPI_GPIO;
        return BSL_ERR_SPI_GPIO;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0) {
        g_bsl_last_error = BSL_ERR_SPI_GPIO;
        return BSL_ERR_SPI_GPIO;
    }
    if (cells[1] > 15U) {
        g_bsl_last_error = BSL_ERR_SPI_GPIO;
        return BSL_ERR_SPI_GPIO;
    }
    *port = bsl_gpio_port_from_base(base);
    if (*port == NULL) {
        g_bsl_last_error = BSL_ERR_SPI_GPIO;
        return BSL_ERR_SPI_GPIO;
    }
    *pin = (uint16_t)(1U << cells[1]);
    return BSL_OK;
}

static bsl_err_t spi_dev_init(struct bsl_spi_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t hz = 0U;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    node = bsl_fdt_find(SPI_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == NULL) {
        g_bsl_last_error = BSL_ERR_SPI_NODE;
        return BSL_ERR_SPI_NODE;
    }
    rc = spi_parse_gpio(node, "sck-gpios", &d->sck_port, &d->sck_pin);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = spi_parse_gpio(node, "mosi-gpios", &d->mosi_port, &d->mosi_pin);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = spi_parse_gpio(node, "miso-gpios", &d->miso_port, &d->miso_pin);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = spi_parse_gpio(node, "cs-gpios", &d->cs_port, &d->cs_pin);
    if (rc != BSL_OK) {
        return rc;
    }
    if (bsl_fdt_prop_u32(node, "clock-frequency", &hz) == 0 || hz == 0U) {
        hz = SPI_DEFAULT_HZ;
    }
    d->half_us = (1000000U / hz + 1U) / 2U;
    if (d->half_us == 0U) {
        d->half_us = 1U;
    }

    bsl_gpio_clock_enable(d->sck_port);
    bsl_gpio_clock_enable(d->mosi_port);
    bsl_gpio_clock_enable(d->miso_port);
    bsl_gpio_clock_enable(d->cs_port);
    bsl_gpio_output(d->sck_port, d->sck_pin, GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
    bsl_gpio_output(d->mosi_port, d->mosi_pin, GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
    bsl_gpio_output(d->cs_port, d->cs_pin, GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
    bsl_gpio_input(d->miso_port, d->miso_pin, GPIO_PULLUP);

    spi_cs(d, 0); /* 释放片选 */
    spi_sck(d, 0); /* mode 0 空闲电平 */
    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_err_t bsl_spi_handle_init(bsl_spi_handle_t self)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return spi_dev_init(self);
}

bsl_err_t bsl_spi_handle_select(bsl_spi_handle_t self, int active)
{
    struct bsl_spi_dev *d = self;

    if (d == 0) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_SPI_NOT_READY;
    }
    spi_cs(d, (active != 0) ? 1 : 0);
    return BSL_OK;
}

bsl_err_t bsl_spi_handle_transfer(bsl_spi_handle_t self, const uint8_t *tx,
                                  uint8_t *rx, unsigned len)
{
    struct bsl_spi_dev *d = self;
    unsigned i;
    unsigned bit;

    if (d == 0 || len == 0U || (tx == 0 && rx == 0)) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_SPI_NOT_READY;
    }
    for (i = 0U; i < len; i++) {
        uint8_t out = (tx != 0) ? tx[i] : 0xFFU;
        uint8_t in = 0U;

        for (bit = 0U; bit < 8U; bit++) {
            spi_mosi(d, ((out & 0x80U) != 0U) ? 1 : 0);
            out = (uint8_t)(out << 1);
            bsl_i2c_delay_us(d->half_us);
            spi_sck(d, 1);
            bsl_i2c_delay_us(d->half_us);
            if (rx != 0) {
                in = (uint8_t)((uint8_t)(in << 1) | (uint8_t)spi_miso(d));
            }
            spi_sck(d, 0);
            bsl_i2c_delay_us(d->half_us);
        }
        if (rx != 0) {
            rx[i] = in;
        }
    }
    return BSL_OK;
}

static bsl_node_t s_bsl_spi_node = {
    "spi",
    &s_spi_devs[0],
    0,
};

void bsl_spi_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_spi_node);
}

static void __attribute__((constructor)) bsl_spi_register_node_ctor(void)
{
    bsl_spi_register_node();
}

bsl_spi_handle_t bsl_spi_open(unsigned index)
{
    if (index >= BSL_SPI_MAX_BUSES) {
        return 0;
    }
    s_spi_devs[index].index = (uint8_t)index;
    (void)bsl_spi_register_node();
    return &s_spi_devs[index];
}
