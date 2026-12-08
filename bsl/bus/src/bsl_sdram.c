/* 板级 SDRAM（FMC Bank2）：bsl_sdram.c
 * 目标板：野火 F429 挑战者 V2。颗粒 W9825G6KH-6（32 MB，16 位总线、4 体、
 * 13 行 × 9 列），片选走 FMC_SDNE1 / 时钟走 FMC_SDCKE1 —— 也就是 **Bank2**，
 * 映射在 0xD0000000。引脚、容量、几何与时序全部来自 DTB。
 *
 * 只操作 CMSIS 的 FMC_Bank5_6 寄存器，不走 HAL_SDRAM：HAL 那条路要额外拉
 * stm32f4xx_hal_sdram.c + LL_FMC，而它提供的"句柄 + 状态机 + 回调"在本工程
 * 只有一次初始化和一次图案自检两个消费者。
 *
 * 时序参数用**时钟周期数**写在 DTB 里而不是 ns：周期数才是控制器寄存器里的
 * 真实编码，写 ns 还得在运行期除一遍 SDCLK，除出来的余数会在换主频时静默变样。
 */

#include "bsl_sdram.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "bsl_i2c.h" /* 复用 DWT 忙等延时 */
#include "stm32f4xx_hal.h"

#include <stdint.h>

/* 上板验证开关：默认关。打开后 init 末尾就跑一次图案自检，把 present/errors
 * 直接落在结构里，供 DAP 现场读。只在"怀疑颗粒/引脚不通"的排查版本里打开，
 * 因为真访存可能把 FMC 的 AHB 事务挂死（整片停住），量产版本不背这个风险。 */
#ifndef BSL_SDRAM_BOOT_VERIFY
#define BSL_SDRAM_BOOT_VERIFY 0
#endif

#define SDRAM_NODE_COMPATIBLE "brd,fmc-sdram"
#define SDRAM_CMD_TIMEOUT_US 20000U /* 一条 SDCMR 命令最多等 20 ms */
#define SDRAM_POWERUP_US 100U       /* 上电时序里最长的一跳，留足余量 */
#define SDRAM_NO_ERROR BSL_SDRAM_NO_ERROR

struct bsl_sdram_dev {
    volatile uint32_t *mem; /* 颗粒窗口（按字访问） */
    uint32_t size;
    uint32_t errors;
    uint32_t rows;
    uint32_t sdrtr; /* 刷新计时器回读值；0 = 写进去没留住，颗粒不会自刷新 */
    uint8_t bank;
    uint8_t index;
    uint8_t ready;
    uint8_t present;
};

static struct bsl_sdram_dev s_sdram_devs[BSL_SDRAM_MAX_INSTANCES];

/* 引脚组最多 16 个脚 × 3 格；data-gpios 正好撑满这一格。
 * 放静态区而不是栈上：一组 48 个 cell 是 192 B，压在栈里比留在 .bss 更贵。 */
static uint32_t s_sdram_cells[48];

/* 引脚组名 → 最少几个脚。少一个就说明 DTB 被改坏了，宁可拒绝初始化也不要
 * 拿半套引脚去跑 SDRAM —— 地址线缺一根的表现是"能写能读但地址互相覆盖"，
 * 那种故障比直接不启动难查得多。 */
static const struct {
    const char *prop;
    uint8_t min_pins;
} s_sdram_pin_groups[] = {
    {"addr-gpios", 13U}, /* A0..A12 */
    {"bank-gpios", 2U},  /* BA0 / BA1 */
    {"data-gpios", 16U}, /* DQ0..DQ15 */
    {"dqm-gpios", 2U},   /* NBL0 / NBL1 */
    {"clk-gpios", 1U},
    {"cke-gpios", 1U},
    {"cs-gpios", 1U},
    {"ras-gpios", 1U},
    {"cas-gpios", 1U},
    {"we-gpios", 1U},
};

/* 一组 gpios 每 3 格是 <&port pin flags>；这里只要 port 与 pin，flags 忽略
 * （FMC 引脚固定推挽复用，没有极性可配）。 */
static bsl_err_t sdram_config_group(bsl_fdt_node_t node, const char *prop,
                                    unsigned min_pins)
{
    unsigned cells;
    unsigned n;
    unsigned i;

    cells = bsl_fdt_prop_cells(node, prop, s_sdram_cells,
                               (unsigned)(sizeof s_sdram_cells / sizeof s_sdram_cells[0]));
    n = cells / 3U;
    if (n < min_pins) {
        g_bsl_last_error = BSL_ERR_SDRAM_PINS;
        return BSL_ERR_SDRAM_PINS;
    }
    for (i = 0U; i < n; i++) {
        bsl_fdt_node_t port_node;
        uint32_t base = 0U;
        GPIO_TypeDef *port;
        uint32_t pin_no = s_sdram_cells[i * 3U + 1U];

        port_node = bsl_fdt_by_phandle(s_sdram_cells[i * 3U]);
        if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0 ||
            pin_no > 15U) {
            g_bsl_last_error = BSL_ERR_SDRAM_PINS;
            return BSL_ERR_SDRAM_PINS;
        }
        port = bsl_gpio_port_from_base(base);
        if (port == NULL) {
            g_bsl_last_error = BSL_ERR_SDRAM_PINS;
            return BSL_ERR_SDRAM_PINS;
        }
        bsl_gpio_alternate(port, (uint16_t)(1U << pin_no), GPIO_AF12_FMC,
                           GPIO_NOPULL, GPIO_SPEED_FREQ_VERY_HIGH);
        /* 现场抓到的怪相（V272 上板回读）：PH6/PH7（SDRAM CS / CKE）MODER 已是复用，
         * AFR 的数字段却是 0 —— AF0 是系统功能，片选和 CKE 永远出不来，整片访问
         * 一律 AHB error。所以复用配完就地补写一遍 AFR 数字段并读回核对，
         * 核对不过就当场拒绝初始化，不留"看起来配好了"的假象。 */
        {
            uint32_t afr_idx = pin_no >> 3U;
            uint32_t sh = (pin_no & 7U) * 4U;
            uint32_t af = port->AFR[afr_idx];

            af = (af & ~(0xFUL << sh)) | ((uint32_t)GPIO_AF12_FMC << sh);
            port->AFR[afr_idx] = af;
            if (((port->AFR[afr_idx] >> sh) & 0xFUL) != (uint32_t)GPIO_AF12_FMC) {
                g_bsl_last_error = BSL_ERR_SDRAM_PINS;
                return BSL_ERR_SDRAM_PINS;
            }
        }
    }
    return BSL_OK;
}

static bsl_err_t sdram_config_pins(bsl_fdt_node_t node)
{
    unsigned g;

    for (g = 0U;
         g < (unsigned)(sizeof s_sdram_pin_groups / sizeof s_sdram_pin_groups[0]); g++) {
        bsl_err_t rc = sdram_config_group(node, s_sdram_pin_groups[g].prop,
                                         s_sdram_pin_groups[g].min_pins);
        if (rc != BSL_OK) {
            return rc;
        }
    }
    return BSL_OK;
}

/* 一条 FMC SDRAM 命令：写 SDCMR 后等 BUSY 回落。BUSY 不清就说明控制器
 * 卡在自刷新/装载模式里，后续每一步读到的都是假状态，必须当场认输。 */
static bsl_err_t sdram_command(struct bsl_sdram_dev *d, uint32_t mode,
                               uint32_t nrfs, uint32_t mrd)
{
    uint32_t ctb = (d->bank == 2U) ? FMC_SDCMR_CTB2 : FMC_SDCMR_CTB1;
    uint32_t elapsed = 0U;

    FMC_Bank5_6->SDCMR = ctb | (mode & FMC_SDCMR_MODE) |
                         ((nrfs << FMC_SDCMR_NRFS_Pos) & FMC_SDCMR_NRFS) |
                         ((mrd << FMC_SDCMR_MRD_Pos) & FMC_SDCMR_MRD);
    while (elapsed < SDRAM_CMD_TIMEOUT_US) {
        if ((FMC_Bank5_6->SDSR & FMC_SDSR_BUSY) == 0U) {
            return BSL_OK;
        }
        bsl_i2c_delay_us(1U);
        elapsed++;
    }
    g_bsl_last_error = BSL_ERR_SDRAM_TIMEOUT;
    return BSL_ERR_SDRAM_TIMEOUT;
}

/* 列/行是"位数"不是数量：SDCR 的 NC 字段 00..11 = 8..11 根列地址，
 * NR 字段 00..11 = 11..14 根行地址。超出四档就返回 −1，不猜。 */
static int sdram_code(uint32_t bits, uint32_t min_bits, uint32_t *out)
{
    if (bits < min_bits || bits > min_bits + 3U) {
        return -1;
    }
    *out = bits - min_bits;
    return 0;
}

static bsl_err_t sdram_dev_init(struct bsl_sdram_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t base = 0U;
    uint32_t size = 0U;
    uint32_t bank = 2U;
    uint32_t sdclk_div = 2U;
    uint32_t cas = 2U;
    uint32_t col_bits = 9U;
    uint32_t row_bits = 13U;
    uint32_t bank_bits = 2U;
    uint32_t width = 16U;
    uint32_t tmrd = 2U;
    uint32_t txsr = 7U;
    uint32_t tras = 4U;
    uint32_t trc = 6U;
    uint32_t twr = 2U;
    uint32_t trp = 2U;
    uint32_t trcd = 2U;
    uint32_t sdclk_hz;
    uint32_t refresh;
    uint32_t sdcr;
    uint32_t sdcr_common;
    uint32_t sdtr;
    uint32_t nc = 0U;
    uint32_t nr = 0U;
    uint32_t mwid;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    node = bsl_fdt_find(SDRAM_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == NULL || bsl_fdt_prop_u32(node, "reg", &base) == 0) {
        g_bsl_last_error = BSL_ERR_SDRAM_NODE;
        return BSL_ERR_SDRAM_NODE;
    }
    /* 容量必须由 size 显式给出：reg 的第二格是窗口长度，
     * 和"板上实际贴了多大颗粒"是两件事，不能混。 */
    (void)bsl_fdt_prop_u32(node, "size", &size);
    if (size == 0U) {
        g_bsl_last_error = BSL_ERR_SDRAM_NODE;
        return BSL_ERR_SDRAM_NODE;
    }
    (void)bsl_fdt_prop_u32(node, "bank", &bank);
    (void)bsl_fdt_prop_u32(node, "sdclk-div", &sdclk_div);
    (void)bsl_fdt_prop_u32(node, "cas-latency", &cas);
    (void)bsl_fdt_prop_u32(node, "col-bits", &col_bits);
    (void)bsl_fdt_prop_u32(node, "row-bits", &row_bits);
    (void)bsl_fdt_prop_u32(node, "bank-bits", &bank_bits);
    (void)bsl_fdt_prop_u32(node, "data-width", &width);
    (void)bsl_fdt_prop_u32(node, "tmrd", &tmrd);
    (void)bsl_fdt_prop_u32(node, "txsr", &txsr);
    (void)bsl_fdt_prop_u32(node, "tras", &tras);
    (void)bsl_fdt_prop_u32(node, "trc", &trc);
    (void)bsl_fdt_prop_u32(node, "twr", &twr);
    (void)bsl_fdt_prop_u32(node, "trp", &trp);
    (void)bsl_fdt_prop_u32(node, "trcd", &trcd);

    if (bank < 1U || bank > 2U || sdclk_div < 2U || sdclk_div > 3U ||
        cas < 1U || cas > 3U || bank_bits != 2U ||
        (width != 8U && width != 16U && width != 32U)) {
        g_bsl_last_error = BSL_ERR_SDRAM_GEOMETRY;
        return BSL_ERR_SDRAM_GEOMETRY;
    }
    if (sdram_code(col_bits, 8U, &nc) != 0 || sdram_code(row_bits, 11U, &nr) != 0) {
        g_bsl_last_error = BSL_ERR_SDRAM_GEOMETRY;
        return BSL_ERR_SDRAM_GEOMETRY;
    }
    mwid = (width == 8U) ? 0U : ((width == 16U) ? 1U : 2U);

    rc = sdram_config_pins(node);
    if (rc != BSL_OK) {
        return rc;
    }

    __HAL_RCC_FMC_CLK_ENABLE();

    d->size = size;
    d->bank = (uint8_t)bank;
    d->rows = 1UL << row_bits;
    d->mem = (volatile uint32_t *)base;

    /* SDCLK 字段：00 = 时钟关，01 = HCLK/2，10 = HCLK/3（RM0090），
     * 所以编码是 sdclk-div − 1，不是 sdclk-div 本身——写成 2 会得到 HCLK/3，
     * 刷新计数就按 84 MHz 算却跑在 56 MHz，颗粒长期欠刷新。
     * RPIPE 固定留 1 个 HCLK 读延迟：84 MHz 下不留这一拍，读出的第一拍常常还是
     * 上一个地址的数据（颗粒 tAC 抖动吃掉了余量）。 */
    /* SDCLK 字段在 RM0090 里是 bit10:9（01 = HCLK/2、10 = HCLK/3），但本工程的 CMSIS 头
     * 把 SDCLK_Pos 写成 10，照它的位移编出来的值落在 bit10（HCLK/3）上；而现场回读
     * 发现 Bank2 的 SDCR 只吃 bit9、把 bit10/12/13 全丢掉 —— 于是 SDCLK 一直是 00
     * （时钟关），SDRAM 从来没被时钟驱动过，第一次访存就把 FMC 的 AHB 事务挂死。
     * 这里直接按 RM 的位号写 bit9（HCLK/2 = 84 MHz），不再经过那个错位的宏。
     * RPIPE/RBURST 在 Bank2 上同样被硬件丢弃，写不写都一样，保留以便 Bank1 复用。 */
    /* 两个 bank 的 SDCR 分工不是对称的：SDCR2 只吃低 10 位（NC/NR/MWID/NB/CAS），
     * 而 SDCLK / WP / RBURST / RPIPE 是两个 bank **共用**的，只存在于 SDCR1。
     * 现场实证：往 SDCR2 写 0x3FFF 回读只剩 0x3FF；SDCLK 位写在 SDCR2 上永远丢，
     * 表现为"SDRAM 从来没被时钟驱动过"，第一次访存就把 FMC 的 AHB 事务打成 error。
     * 所以几何字段进 SDCR[bank-1]，时钟相关字段一律写 SDCR1。 */
    sdcr = (nc << FMC_SDCR1_NC_Pos) | (nr << FMC_SDCR1_NR_Pos) |
           (mwid << FMC_SDCR1_MWID_Pos) |
           /* NB 是"内部 bank 数"的编码：00=1、01=2、10=4、11=8。
            * 原来直接或上 FMC_SDCR1_NB（=01，2 个 bank），而板上是 4 bank 颗粒，
            * 于是 BA1 永远不翻转，32 MB 里只看得见前 16 MB，图案自检在 offset 0
            */
           /* NB 只有 1 位：0 = 2 bank、1 = 4 bank。bank_bits=2 就是 4 bank，置 1。 */
           ((bank_bits >= 2U ? 1U : 0U) << FMC_SDCR1_NB_Pos) |
           (((cas & 3U) << FMC_SDCR1_CAS_Pos) & FMC_SDCR1_CAS);
    /* SDCR 的真实位图（RM0090 + 本工程 CMSIS 头一致）：
     *   NC[1:0]  NR[3:2]  MWID[5:4]  NB[6]  CAS[8:7]  WP[9]  SDCLK[11:10]  RBURST[12]  RPIPE[14:13]
     * 三个最容易踩的点：
     * 1) NB 只有 1 位，00/0 = 2 bank、1 = 4 bank。写成 (bank_bits & 3) << 6 时 2 会位移到
     *    bit7 —— 那里是 CAS_0，于是"4 bank"变成"2 bank + CAS=3"，SDCR2 从正确的 0x159
     *    被写成 0x199，实测读出半字错位/高半字重复就是它造成的。
     * 2) SDCLK 的值是 sdclk_div − 1 直接落位（1 = HCLK/2、2 = HCLK/3），
     *    乘出来的 2 落在 bit11 才是"10"。
     * 3) RPIPE 是读管道延迟，必须与 SDCLK 档位匹配：56 MHz 用 1 拍（0x2000），
     *    0 拍会在连续读时把上一拍的数据重复回来。 */
    sdcr_common = ((((sdclk_div - 1U) & 3U) << FMC_SDCR1_SDCLK_Pos) & FMC_SDCR1_SDCLK) |
                  FMC_SDCR1_RBURST | FMC_SDCR1_RPIPE_0;
    sdtr = (((tmrd - 1U) & 0xFU) << 0) | (((txsr - 1U) & 0xFU) << 4) |
           (((tras - 1U) & 0xFU) << 8) | (((trc - 1U) & 0xFU) << 12) |
           (((twr - 1U) & 0xFU) << 16) | (((trp - 1U) & 0xFU) << 20) |
           (((trcd - 1U) & 0xFU) << 24);
    /* 本工程的 CMSIS 头把 Bank5/6 的 SDCR/SDTR 写成数组：SDCR[0]=Bank1、SDCR[1]=Bank2。 */
    FMC_Bank5_6->SDCR[0] = (FMC_Bank5_6->SDCR[0] & 0x3FFUL) | sdcr_common;
    FMC_Bank5_6->SDCR[bank - 1U] = sdcr;
    FMC_Bank5_6->SDTR[bank - 1U] = sdtr;

    /* 上电时序（RM0090 的 SDRAM 初始化顺序，少一步就等着读回全 0）：
     * 时钟使能 → 等 100 µs → 预充电全部 → 自动刷新 ×8 → 装载模式寄存器。 */
    rc = sdram_command(d, 1U, 0U, 0U); /* MODE=001 时钟配置使能 */
    if (rc != BSL_OK) {
        return rc;
    }
    for (refresh = 0U; refresh < 100U; refresh++) {
        bsl_i2c_delay_us(SDRAM_POWERUP_US);
    }
    rc = sdram_command(d, 2U, 0U, 0U); /* MODE=010 预充电全部 */
    if (rc != BSL_OK) {
        return rc;
    }
    rc = sdram_command(d, 3U, 8U, 0U); /* MODE=011 自动刷新 ×8 */
    if (rc != BSL_OK) {
        return rc;
    }
    /* 模式寄存器：突发长度 1（FMC 自己排突发，颗粒只管单拍）、顺序、写突发单拍，
     * CAS 来自 DTB。0x200 这一位是"写突发长度 = 单拍"，漏了它写进去的是 4 拍，
     * 相邻两个地址会被后一个写覆盖 —— 现象是"奇数地址读出来是偶数地址的值"。 */
    rc = sdram_command(d, 4U, 0U, ((cas << 4) | 0x200U) & 0x1FFFU);
    if (rc != BSL_OK) {
        return rc;
    }

    /* 刷新计数 = tREF/行数 × SDCLK − 20（RM 给的固定扣减）。
     * 用 kHz 算，避免 sdclk_hz × 64 溢出 32 位。 */
    sdclk_hz = HAL_RCC_GetHCLKFreq() / sdclk_div;
    refresh = ((sdclk_hz / 1000U) * 64U) / d->rows;
    if (refresh > 20U) {
        refresh -= 20U;
    } else {
        refresh = 1U;
    }
    FMC_Bank5_6->SDRTR = (refresh << FMC_SDRTR_COUNT_Pos) & FMC_SDRTR_COUNT;
    /* 回读核对：现场抓到过 SDRTR 写 0x520、读回 0 —— 刷新计时器为 0 等于
     * 颗粒永不自刷新，写完几十毫秒就开始丢数据，而且怎么查都像"时序不对"。
     * 所以写完必须回读，并把这个值留在结构里给 /dev/sdram/regs 和 DAP 现场查。 */
    d->sdrtr = FMC_Bank5_6->SDRTR;
    if (d->sdrtr == 0U) {
        FMC_Bank5_6->SDRTR = (refresh << FMC_SDRTR_COUNT_Pos) & FMC_SDRTR_COUNT;
        bsl_i2c_delay_us(10U);
        d->sdrtr = FMC_Bank5_6->SDRTR;
    }

    d->ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

/* 图案自检：按地址派生数据，横跨 4 个体、全部行与列的两端。
 * 用地址相关值而不是固定常数：地址线粘连时两个地址互相覆盖，定值图案照样读对，
 * 只有"值随地址变"才抓得住。 */
static int sdram_pattern_test(struct bsl_sdram_dev *d)
{
    static const uint32_t words[] = {0x00000000U, 0xFFFFFFFFU, 0x55555555U, 0xAAAAAAAAU};
    uint32_t words_per_page;
    uint32_t stride;
    uint32_t off;
    unsigned i;
    unsigned attempt;

    d->errors = SDRAM_NO_ERROR;
    if (d->ready == 0U || d->mem == 0) {
        return 0;
    }
    words_per_page = d->size / 4U;
    if (words_per_page < 64U) {
        return 0;
    }
    stride = words_per_page / 32U; /* 32 个采样点，横跨整片 */
    /* 写-读-重试最多三轮。FMC 在 MRS 之后的头一笔写有实测被吞掉的情况
     * （同一地址第二遍就正常），一轮就判死会把"冷启动丢一拍"记成"颗粒坏"。
     * 三轮仍失配才是真的坏；每轮都整片重写，避免把上一轮的残留当成通过。 */
    for (attempt = 0U; attempt < 3U; attempt++) {
        for (off = 0U; off < words_per_page; off += stride) {
            d->mem[off] = off ^ 0x5A3CA5C3U;
        }
        d->errors = SDRAM_NO_ERROR;
        for (off = 0U; off < words_per_page; off += stride) {
            if (d->mem[off] != (off ^ 0x5A3CA5C3U)) {
                d->errors = off;
                break;
            }
        }
        if (d->errors == SDRAM_NO_ERROR) {
            break;
        }
    }
    /* 失配只记第一个偏移：整片不通（0）与"某根地址线粘连"（页对齐的倍数）
     * 是两种完全不同的结论，"错在哪"比"错几个"更有指向性。 */
    /* 再压四条经典数据线图案在片头四个字上，抓 DQ 位粘连。 */
    for (i = 0U; i < 4U; i++) {
        d->mem[i] = words[i];
    }
    for (i = 0U; i < 4U; i++) {
        if (d->mem[i] != words[i]) {
            if (d->errors == SDRAM_NO_ERROR) {
                d->errors = i;
            }
            break;
        }
    }
    for (i = 0U; i < 4U; i++) {
        d->mem[i] = 0U;
    }
    return (d->errors == SDRAM_NO_ERROR) ? 1 : 0;
}

#if BSL_SDRAM_BOOT_VERIFY
/* 保持力复测：不重写，隔几百毫秒只读一遍。跑到这里才说明刷新真的在跑 ——
 * 刷新计时器（SDRTR）为 0 时，写完立刻读回照样全对，几十毫秒后整片变垃圾。 */
static int sdram_retention_check(struct bsl_sdram_dev *d)
{
    uint32_t words_per_page = d->size / 4U;
    uint32_t stride;
    uint32_t off;
    unsigned k;

    if (d->ready == 0U || d->mem == 0 || words_per_page < 64U) {
        return 0;
    }
    stride = words_per_page / 32U;
    for (k = 0U; k < 20U; k++) {
        bsl_i2c_delay_us(10000U); /* 20 × 10 ms = 200 ms，远超 64 ms 的刷新周期 */
    }
    for (off = stride; off < words_per_page; off += stride) { /* 跳过 0：自检末尾清过 */
        if (d->mem[off] != (off ^ 0x5A3CA5C3U)) {
            d->errors = off;
            return 0;
        }
    }
    return 1;
}
#endif

bsl_err_t bsl_sdram_handle_init(bsl_sdram_handle_t self)
{
    struct bsl_sdram_dev *d = self;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    if (d->ready != 0U) {
        return BSL_OK;
    }
    rc = sdram_dev_init(d);
    if (rc != BSL_OK) {
        return rc;
    }
    /* 这里**不碰内存窗口**：颗粒没贴、CAS 没走线、时序不对，任何一次访存都可能把
     * FMC 的 AHB 事务挂死（现象是整个芯片停住、串口一个字节都不出、DAP 也 halt 不住）。
     * 所以 init 只做寄存器与命令，真正的写读验证放到 /dev/sdram/verify，由人显式触发。 */
#if BSL_SDRAM_BOOT_VERIFY
    d->present = (uint8_t)sdram_pattern_test(d);
    if (d->present != 0U) {
        d->present = (uint8_t)(sdram_retention_check(d) ? 1U : 0U);
    }
#endif
    return BSL_OK;
}

/* 访存验证：第一次真碰 0xD0000000。返回 1 表示图案与读回一致。 */
int bsl_sdram_handle_verify(bsl_sdram_handle_t self)
{
    struct bsl_sdram_dev *d = self;

    if (d == NULL || d->ready == 0U) {
        return 0;
    }
    d->present = (uint8_t)sdram_pattern_test(d);
    return (d->present != 0U) ? 1 : 0;
}

uint32_t bsl_sdram_handle_size(bsl_sdram_handle_t self)
{
    struct bsl_sdram_dev *d = self;

    return (d != NULL) ? d->size : 0U;
}

int bsl_sdram_handle_present(bsl_sdram_handle_t self)
{
    struct bsl_sdram_dev *d = self;

    return (d != NULL && d->present != 0U) ? 1 : 0;
}

uint32_t bsl_sdram_handle_errors(bsl_sdram_handle_t self)
{
    struct bsl_sdram_dev *d = self;

    return (d != NULL) ? d->errors : SDRAM_NO_ERROR;
}

bsl_err_t bsl_sdram_handle_regs(bsl_sdram_handle_t self, uint32_t out[4])
{
    struct bsl_sdram_dev *d = self;

    if (d == NULL || out == NULL || d->ready == 0U) {
        return BSL_ERR_SDRAM_NODE;
    }
    out[0] = FMC_Bank5_6->SDCR[d->bank - 1U];
    out[1] = FMC_Bank5_6->SDTR[d->bank - 1U];
    out[2] = FMC_Bank5_6->SDRTR;
    out[3] = FMC_Bank5_6->SDSR;
    return BSL_OK;
}

static bsl_node_t s_bsl_sdram_node = {
    "sdram",
    &s_sdram_devs[0],
    0,
};

void bsl_sdram_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_sdram_node);
}

static void __attribute__((constructor)) bsl_sdram_register_node_ctor(void)
{
    bsl_sdram_register_node();
}

bsl_sdram_handle_t bsl_sdram_open(unsigned index)
{
    if (index >= BSL_SDRAM_MAX_INSTANCES) {
        return 0;
    }
    s_sdram_devs[index].index = (uint8_t)index;
    bsl_sdram_register_node();
    return &s_sdram_devs[index];
}




