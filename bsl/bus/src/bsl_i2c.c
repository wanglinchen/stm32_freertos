/* 板级 I2C 总线（软件模拟）：bsl_i2c.c
 * 目标板：野火 F429 挑战者 V2，I2C1 走 PB6=SCL / PB7=SDA，板上已有外部上拉。
 *
 * 只做板级事实：从 DTB 解析两根线的 gpios 与 clock-frequency，配成开漏输出，
 * 然后提供起始/停止/字节收发四个原语。器件协议不在本层。
 *
 * 开漏的用法：写 1 = 释放，由上拉拉高；写 0 = 拉低。读电平直接读 IDR ——
 * 开漏输出时 IDR 仍反映引脚真实电平，所以不需要在输入/输出模式之间来回切，
 * 也就不会有切换瞬间的毛刺。
 */

#include "bsl_i2c.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define I2C_NODE_COMPATIBLE "brd,i2c-gpio"
#define I2C_DEFAULT_HZ 100000U
#define I2C_IDLE_US 10U
/* 从机卡在某个位上不放 SDA 时，主机补的时钟数：最多 8 位数据 + 1 个 ACK 位。 */
#define I2C_RECOVER_CLOCKS 9U

struct bsl_i2c_dev {
    GPIO_TypeDef *scl_port;
    uint16_t scl_pin;
    GPIO_TypeDef *sda_port;
    uint16_t sda_pin;
    uint32_t half_us;
    uint8_t index; /* DTB 里第几个 "brd,i2c-gpio"，决定 init 时解析哪个节点 */
    uint8_t ready;
    uint8_t busy;
    unsigned recover_count; /* 上电以来打过几次恢复时钟，给 /dev 体检用 */
};

static struct bsl_i2c_dev s_i2c_devs[BSL_I2C_MAX_BUSES];

void bsl_i2c_delay_us(uint32_t us)
{
    uint32_t start;
    uint32_t cycles;

    if (us == 0U) {
        return;
    }
    /* osl_boot 在启动早期已打开 TRCENA/CYCCNTENA；这里再置一次是幂等的，
     * 让本层在"没经过 osl_boot"的引导或单测路径上也拿得到真实时基。 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    cycles = us * (SystemCoreClock / 1000000U);
    start = DWT->CYCCNT;
    /* 无符号差值：CYCCNT 每 2^32/SystemCoreClock ≈ 23.8 s 回绕，减法仍然正确。 */
    while ((uint32_t)(DWT->CYCCNT - start) < cycles) {
    }
}

static void i2c_scl_write(struct bsl_i2c_dev *d, int high)
{
    HAL_GPIO_WritePin(d->scl_port, d->scl_pin,
                      (high != 0) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void i2c_sda_write(struct bsl_i2c_dev *d, int high)
{
    HAL_GPIO_WritePin(d->sda_port, d->sda_pin,
                      (high != 0) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static int i2c_sda_read(struct bsl_i2c_dev *d)
{
    return (HAL_GPIO_ReadPin(d->sda_port, d->sda_pin) == GPIO_PIN_SET) ? 1 : 0;
}

/* 总线恢复：从机读到半截被主机撒手（掉电、调试复位、时钟被打断）时，会一直
 * 拉着 SDA 低不放，此时任何 START 都不成立。标准解法是主机释放 SDA、只补时钟，
 * 让从机把剩下的位和 ACK 位走完，然后补一个 STOP 把它复位到空闲态。
 *
 * 9 个时钟的来源：从机最多还剩 8 个数据位 + 1 个 ACK 位没走完；补满之后它必然
 * 释放 SDA。这只是"把从机内部状态推完"，不是协议的一部分，所以不产生仲裁问题。
 * 结束后 SDA 仍为低只有两种可能：外设把线焊死/短路，或从机不支持这种复位——
 * 这时候交给上层报 BSL_ERR_I2C_BUS，不再重试（重试也救不回来）。 */
static void i2c_recover_internal(struct bsl_i2c_dev *d)
{
    unsigned i;

    i2c_sda_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 1);
    bsl_i2c_delay_us(d->half_us);

    for (i = 0U; i < I2C_RECOVER_CLOCKS; i++) {
        i2c_scl_write(d, 0);
        bsl_i2c_delay_us(d->half_us);
        i2c_scl_write(d, 1);
        bsl_i2c_delay_us(d->half_us);
    }

    /* 补 STOP：SCL 低时先把 SDA 拉低，再把 SCL 抬起来、最后释放 SDA。 */
    i2c_scl_write(d, 0);
    bsl_i2c_delay_us(d->half_us);
    i2c_sda_write(d, 0);
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
    i2c_sda_write(d, 1);
    bsl_i2c_delay_us(d->half_us);

    d->recover_count++;
}

/* 起始/重复起始共用：先释放 SDA，再把 SCL 拉高建立空闲态，然后在 SCL 高
 * 期间把 SDA 拉低。SCL 本来就高（首次起始）时多写一次高是安全的。 */
static bsl_err_t i2c_start(struct bsl_i2c_dev *d)
{
    i2c_sda_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
    if (i2c_sda_read(d) == 0) {
        /* 空闲时 SDA 还是低：从机把总线拉死了（掉电中途、时钟被复位等）。
         * 这里只报错，恢复由 i2c_start_retry() 或调用来做——原语本身不产生
         * 额外时钟，免得在"NACK 后正常 STOP"这类路径上凭空多打 9 个脉冲。 */
        return BSL_ERR_I2C_BUS;
    }
    i2c_sda_write(d, 0);
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 0);
    bsl_i2c_delay_us(d->half_us);
    return BSL_OK;
}

/* 起 START，遇到"从机拉着 SDA"就先打恢复时钟再重起一次。
 * 只重试一次：补完 9 个时钟还是起不来，说明是硬故障（短路/从机不支持复位），
 * 再循环只会把总线耗在这儿，不如把错误交给上层。 */
static bsl_err_t i2c_start_retry(struct bsl_i2c_dev *d)
{
    bsl_err_t rc = i2c_start(d);

    if (rc == BSL_OK) {
        return rc;
    }
    i2c_recover_internal(d);
    return i2c_start(d);
}

static void i2c_stop(struct bsl_i2c_dev *d)
{
    i2c_sda_write(d, 0);
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
    i2c_sda_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
}

/* 返回 1 = 从机 ACK，0 = NACK。 */
static int i2c_write_byte(struct bsl_i2c_dev *d, uint8_t value)
{
    unsigned i;
    int ack;

    for (i = 0U; i < 8U; i++) {
        i2c_sda_write(d, (value & 0x80U) != 0U);
        bsl_i2c_delay_us(d->half_us);
        i2c_scl_write(d, 1);
        bsl_i2c_delay_us(d->half_us);
        i2c_scl_write(d, 0);
        bsl_i2c_delay_us(d->half_us);
        value = (uint8_t)(value << 1);
    }
    i2c_sda_write(d, 1); /* 释放 SDA，把第 9 个时钟让给从机 */
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
    ack = (i2c_sda_read(d) == 0) ? 1 : 0;
    i2c_scl_write(d, 0);
    bsl_i2c_delay_us(d->half_us);
    return ack;
}

/* ack=1：读完这一字节给 ACK（还要继续读）；ack=0：给 NAK（最后一个字节）。 */
static uint8_t i2c_read_byte(struct bsl_i2c_dev *d, int ack)
{
    uint8_t value = 0U;
    unsigned i;

    i2c_sda_write(d, 1); /* 主机释放 SDA，交给从机驱动 */
    for (i = 0U; i < 8U; i++) {
        bsl_i2c_delay_us(d->half_us);
        i2c_scl_write(d, 1);
        bsl_i2c_delay_us(d->half_us);
        value = (uint8_t)((value << 1) | (i2c_sda_read(d) != 0 ? 1U : 0U));
        i2c_scl_write(d, 0);
    }
    i2c_sda_write(d, (ack != 0) ? 0 : 1);
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 1);
    bsl_i2c_delay_us(d->half_us);
    i2c_scl_write(d, 0);
    bsl_i2c_delay_us(d->half_us);
    i2c_sda_write(d, 1);
    return value;
}

static bsl_err_t bsl_i2c_dev_init(struct bsl_i2c_dev *d)
{
    bsl_fdt_node_t node;
    bsl_fdt_node_t port_node;
    uint32_t cells[3];
    uint32_t base = 0U;
    uint32_t hz = I2C_DEFAULT_HZ;
    unsigned i;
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
    /* 第 index 个节点：同一条定义同时服务第一条和第二条总线，不写第二套解析。 */
    node = bsl_fdt_find(I2C_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == NULL) {
        g_bsl_last_error = BSL_ERR_I2C_NODE;
        return BSL_ERR_I2C_NODE;
    }

    /* scl-gpios / sda-gpios 都是 <&port pin flags> 三格；同一段代码跑两遍。 */
    for (i = 0U; i < 2U; i++) {
        const char *prop = (i == 0U) ? "scl-gpios" : "sda-gpios";

        if (bsl_fdt_prop_cells(node, prop, cells, 3U) != 3U) {
            g_bsl_last_error = BSL_ERR_I2C_NODE;
            return BSL_ERR_I2C_NODE;
        }
        port_node = bsl_fdt_by_phandle(cells[0]);
        if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0) {
            g_bsl_last_error = BSL_ERR_I2C_GPIO;
            return BSL_ERR_I2C_GPIO;
        }
        if (cells[1] > 15U) {
            g_bsl_last_error = BSL_ERR_I2C_GPIO;
            return BSL_ERR_I2C_GPIO;
        }
        if (i == 0U) {
            d->scl_port = bsl_gpio_port_from_base(base);
            if (d->scl_port == NULL) {
                g_bsl_last_error = BSL_ERR_I2C_GPIO;
                return BSL_ERR_I2C_GPIO;
            }
            d->scl_pin = (uint16_t)(1U << cells[1]);
        } else {
            d->sda_port = bsl_gpio_port_from_base(base);
            if (d->sda_port == NULL) {
                g_bsl_last_error = BSL_ERR_I2C_GPIO;
                return BSL_ERR_I2C_GPIO;
            }
            d->sda_pin = (uint16_t)(1U << cells[1]);
        }
    }

    if (bsl_fdt_prop_u32(node, "clock-frequency", &hz) == 0 || hz == 0U) {
        hz = I2C_DEFAULT_HZ;
    }
    /* 半周期向上取整：100 kHz → 5 µs。宁可慢一点也不超速。 */
    d->half_us = (1000000U / hz + 1U) / 2U;
    if (d->half_us == 0U) {
        d->half_us = 1U;
    }

    bsl_gpio_clock_enable(d->scl_port);
    bsl_gpio_clock_enable(d->sda_port);
    bsl_gpio_output(d->scl_port, d->scl_pin, GPIO_MODE_OUTPUT_OD, GPIO_PULLUP);
    bsl_gpio_output(d->sda_port, d->sda_pin, GPIO_MODE_OUTPUT_OD, GPIO_PULLUP);
    i2c_sda_write(d, 1);
    i2c_scl_write(d, 1);
    bsl_i2c_delay_us(I2C_IDLE_US);
    /* 上电/复位时从机可能还停在上一轮事务里（主机先掉了电，从机没收到 STOP）：
     * 空闲态 SDA 仍为低就先打恢复时钟，别让第一次访问直接撞在 BUS 错误上。 */
    if (i2c_sda_read(d) == 0) {
        i2c_recover_internal(d);
    }

    d->ready = 1U;
    return BSL_OK;
}

bsl_err_t bsl_i2c_handle_xfer(bsl_i2c_handle_t self, uint8_t addr,
                              const uint8_t *tx, unsigned tx_len,
                              uint8_t *rx, unsigned rx_len)
{
    struct bsl_i2c_dev *d = self;
    unsigned i;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_I2C_NOT_READY;
    }
    if ((tx_len != 0U && tx == NULL) || (rx_len != 0U && rx == NULL) ||
        (tx_len == 0U && rx_len == 0U)) {
        return BSL_ERR_INVAL;
    }
    /* 位操作序列耗时是毫秒级（256 字节读约 23 ms），不关中断；只挡并发：
     * 两个调用方同时翻线会把双方的事务都搅坏。 */
    if (d->busy != 0U) {
        return BSL_ERR_IO;
    }
    d->busy = 1U;

    rc = i2c_start_retry(d);
    if (rc != BSL_OK) {
        d->busy = 0U;
        return rc;
    }
    if (i2c_write_byte(d, (uint8_t)(addr << 1)) == 0) {
        i2c_stop(d);
        d->busy = 0U;
        return BSL_ERR_I2C_NACK;
    }
    for (i = 0U; i < tx_len; i++) {
        if (i2c_write_byte(d, tx[i]) == 0) {
            i2c_stop(d);
            d->busy = 0U;
            return BSL_ERR_I2C_NACK;
        }
    }

    if (rx_len != 0U) {
        rc = i2c_start_retry(d); /* 重复起始 + 方向位翻成读 */
        if (rc != BSL_OK) {
            i2c_stop(d);
            d->busy = 0U;
            return rc;
        }
        if (i2c_write_byte(d, (uint8_t)((addr << 1) | 1U)) == 0) {
            i2c_stop(d);
            d->busy = 0U;
            return BSL_ERR_I2C_NACK;
        }
        for (i = 0U; i < rx_len; i++) {
            rx[i] = i2c_read_byte(d, (i + 1U < rx_len) ? 1 : 0);
        }
    }

    i2c_stop(d);
    d->busy = 0U;
    return BSL_OK;
}

bsl_err_t bsl_i2c_handle_probe(bsl_i2c_handle_t self, uint8_t addr)
{
    struct bsl_i2c_dev *d = self;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_I2C_NOT_READY;
    }
    if (d->busy != 0U) {
        return BSL_ERR_IO;
    }
    d->busy = 1U;

    rc = i2c_start_retry(d);
    if (rc != BSL_OK) {
        d->busy = 0U;
        return rc;
    }
    rc = (i2c_write_byte(d, (uint8_t)(addr << 1)) != 0) ? BSL_OK : BSL_ERR_I2C_NACK;
    i2c_stop(d);
    d->busy = 0U;
    return rc;
}

/* 主动做一次总线恢复，给 /dev 体检用：进入时 SDA 高说明总线本来就干净，
 * 打不打 9 个时钟都是无害的（从机空闲时会把它们当垃圾时钟忽略）。 */
bsl_err_t bsl_i2c_handle_recover(bsl_i2c_handle_t self)
{
    struct bsl_i2c_dev *d = self;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_I2C_NOT_READY;
    }
    if (d->busy != 0U) {
        return BSL_ERR_IO;
    }
    d->busy = 1U;
    i2c_recover_internal(d);
    /* 恢复后必须看到 SDA 回到高，否则就是硬故障（短路、从机焊死），再打时钟也没用。 */
    d->busy = 0U;
    return (i2c_sda_read(d) != 0) ? BSL_OK : BSL_ERR_I2C_BUS;
}

unsigned bsl_i2c_handle_recover_count(bsl_i2c_handle_t self)
{
    struct bsl_i2c_dev *d = self;

    return (d == NULL) ? 0U : d->recover_count;
}

/* 故障注入：读 addr 的一个寄存器，只送 1 个数据位时钟就撒手，让从机把该位一直
 * 驱住不放（SCL 停在高、SDA 由从机拉低），人为造出"总线被拉死"的现场。
 * 只有 addr 该寄存器最低位为 0（如 MPU6050 的 WHO_AM_I = 0x68）才一定成立；
 * 返回 BSL_OK 表示确实把 SDA 拉低了，可以接着验证恢复；返回 NACK 表示器件没
 * 应答、没造出故障。仅供验证，别在产品路径调用。 */
bsl_err_t bsl_i2c_handle_hold(bsl_i2c_handle_t self, uint8_t addr, uint8_t reg)
{
    struct bsl_i2c_dev *d = self;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready == 0U) {
        return BSL_ERR_I2C_NOT_READY;
    }
    if (d->busy != 0U) {
        return BSL_ERR_IO;
    }
    d->busy = 1U;

    rc = i2c_start(d);
    if (rc == BSL_OK && i2c_write_byte(d, (uint8_t)(addr << 1)) != 0 &&
        i2c_write_byte(d, reg) != 0) {
        rc = i2c_start(d); /* 重复起始，方向换成读 */
        if (rc == BSL_OK && i2c_write_byte(d, (uint8_t)((addr << 1) | 1U)) != 0) {
            /* 只把这 1 个位读出来，然后停在 SCL 高、SDA 释放给从机：
             * 从机还等着剩下的 7 位和 ACK 时钟，于是继续驱住当前位（0 = 低）。 */
            i2c_sda_write(d, 1);
            bsl_i2c_delay_us(d->half_us);
            i2c_scl_write(d, 1);
            bsl_i2c_delay_us(d->half_us);
            d->busy = 0U;
            return (i2c_sda_read(d) == 0) ? BSL_OK : BSL_ERR_I2C_BUS;
        }
    }
    /* 没造出故障就把总线收回空闲，别留半截事务。 */
    i2c_stop(d);
    d->busy = 0U;
    return (rc != BSL_OK) ? rc : BSL_ERR_I2C_NACK;
}

static bsl_node_t s_bsl_i2c_node = {
    "i2c",
    &s_i2c_devs[0],
    0,
};

static void __attribute__((constructor)) bsl_i2c_register_node_ctor(void)
{
    bsl_i2c_register_node();
}

void bsl_i2c_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_i2c_node);
}

bsl_i2c_handle_t bsl_i2c_open(unsigned index)
{
    if (index >= BSL_I2C_MAX_BUSES) {
        return 0;
    }
    /* index 记在描述符里，init 用它决定解析 DTB 的第几个节点。
     * 这里就把 index 写进去，保证"先 open 再 init"和"重复 open"都对。 */
    s_i2c_devs[index].index = (uint8_t)index;
    (void)bsl_i2c_register_node();
    return &s_i2c_devs[index];
}

bsl_err_t bsl_i2c_handle_init(bsl_i2c_handle_t self)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_i2c_dev_init(self);
}
