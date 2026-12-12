/* WiFi 模组 AP6181（BCM43362，SDIO）枚举层：bsl_wifi.c
 *
 * 只做"这颗模组在不在、SDIO 认不认得出"这一段，不碰固件、不碰数据通路。
 * 总线的读写全部借 bsl_sd 的 SDIO 主控实现（同一块 SDIO 外设、同一组引脚），
 * 本文件只负责 SDIO 协议语义：节点是否存在、status 是不是 disabled、结果怎么呈现。
 */

#include "bsl_wifi.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "bsl_i2c.h" /* 复用 DWT 微秒延时 */
#include "bsl_sd.h"

#include <stdint.h>

/* WIFI_EN 拉高给模组上电。DTB 的 wifi-en-gpios = <&gpioB 13 0>，高有效；
 * 这根脚原属 NAND R/B 与 USB VBUS 感知，两者都已让路（NAND disabled、
 * USB 写 NOVBUSSENS=1），所以这里可以独占它。
 * 不拉高就发 CMD5 是错的：模组没电不会应答，"探测不到"变成假结论。 */
static GPIO_TypeDef *s_en_port;
static uint16_t s_en_pin;

static int wifi_set_en(bsl_fdt_node_t node, int level)
{
    uint32_t cells[3];
    bsl_fdt_node_t port_node;
    uint32_t base = 0U;
    GPIO_TypeDef *port;
    uint16_t pin;

    if (bsl_fdt_prop_cells(node, "wifi-en-gpios", cells, 3U) != 3U) {
        return 0;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0 ||
        cells[1] > 15U) {
        return 0;
    }
    port = bsl_gpio_port_from_base(base);
    if (port == NULL) {
        return 0;
    }
    s_en_port = port;
    s_en_pin = (uint16_t)(1U << cells[1]);
    pin = (uint16_t)(1U << cells[1]);
    bsl_gpio_clock_enable(port);
    bsl_gpio_output(port, pin, GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
    /* BSRR 一个寄存器写两个位：高 16 位清、低 16 位置，不会读改写打架。 */
    port->BSRR = (level != 0) ? pin : ((uint32_t)pin << 16);
    bsl_i2c_delay_us(20000U); /* BCM43362 上电到 SDIO 能应答 ≈ 十几 ms */
    return 1;
}

/* WL_HOST_WAKE 的无表探针：模组上电后这根脚由 BCM43362 的输出级驱动
 * （datasheet 5.2 表里 pin13 类型就是 O，推挽输出），要么高要么低；
 * 模组没电/没贴时这根线只剩板上的高阻节点，读数完全跟着 MCU 的上下拉走。
 * 判据只用"改上下拉有没有变化"：
 *   下拉读一次、上拉读一次：
 *   两次不同 → 线上没有驱动源，跟着我们拉（高阻），记 1；
 *   两次都是高 → 被外部拉高，记 2；两次都是低 → 被外部拉低，记 3。
 * 注意别把这两件事写反：高阻一定"跟着拉变"，被驱动一定"拉不动"。 */
static uint8_t wifi_wake_state(bsl_fdt_node_t node)
{
    uint32_t cells[3];
    bsl_fdt_node_t port_node;
    uint32_t base = 0U;
    GPIO_TypeDef *port;
    uint16_t pin;
    uint32_t pd;
    uint32_t pu;

    if (bsl_fdt_prop_cells(node, "wifi-wake-gpios", cells, 3U) != 3U) {
        return 0U;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0 ||
        cells[1] > 15U) {
        return 0U;
    }
    port = bsl_gpio_port_from_base(base);
    if (port == NULL) {
        return 0U;
    }
    pin = (uint16_t)(1U << cells[1]);
    bsl_gpio_clock_enable(port);
    bsl_gpio_input(port, pin, GPIO_PULLDOWN);
    bsl_i2c_delay_us(50U); /* 上下拉是 30–50 kΩ，几十 us 才稳 */
    pd = (port->IDR & pin) ? 1U : 0U;
    bsl_gpio_input(port, pin, GPIO_PULLUP);
    bsl_i2c_delay_us(50U);
    pu = (port->IDR & pin) ? 1U : 0U;
    bsl_gpio_input(port, pin, GPIO_NOPULL);
    if (pd != pu) {
        return 1U; /* 高阻：拉得动，没人驱动 */
    }
    return (uint8_t)(pd != 0U ? 2U : 3U);
}

/* LPO 的补钟：datasheet 给 LPO 的有效输入是 32.768 kHz、1.6–3.3 Vpp 的方波/正弦，
 * 而底板原理图 Page5 上 U10 第 24 脚（LPO）是悬空的。板上现成的 32.768 kHz 就是
 * LSE（日志里 lse 32768），F4 的 MCO1 可以直接把它送到一个引脚上：
 * RCC_CFGR.MCO1 = 01(LSE)、MCO1PRE = /1，引脚走 AF0。拿到方波后飞一根线到 U10 pin24。
 * PA8 是唯一同时具备 RCC_MCO_1 又在板上空着的脚（原用途是摄像头 CLKIN，无插座）。
 * 只为这个用途存在：DTB 里没有 lpo-mco1-gpios 就完全不动，免得影响别处。 */
static void wifi_lpo_clock(bsl_fdt_node_t node)
{
    uint32_t cells[3];
    bsl_fdt_node_t port_node;
    uint32_t base = 0U;
    GPIO_TypeDef *port;
    uint16_t pin;

    if (bsl_fdt_prop_cells(node, "lpo-mco1-gpios", cells, 3U) != 3U) {
        return;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0 ||
        cells[1] > 15U) {
        return;
    }
    port = bsl_gpio_port_from_base(base);
    if (port == NULL) {
        return;
    }
    pin = (uint16_t)(1U << cells[1]);
    __HAL_RCC_GPIOA_CLK_ENABLE();
    /* 先切 LSE、再出脚：MCO 选择位写 01 才是 LSE（00 是 HSI）。 */
    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_MCO1 | RCC_CFGR_MCO1PRE)) | RCC_CFGR_MCO1_0;
    bsl_gpio_clock_enable(port);
    bsl_gpio_alternate(port, pin, GPIO_AF0_MCO, GPIO_NOPULL, GPIO_SPEED_FREQ_HIGH);
}

static void put_str(char *dst, unsigned cap, unsigned *pos, const char *s)
{
    unsigned i = 0U;

    if (dst == 0 || pos == 0 || s == 0) {
        return;
    }
    while (s[i] != '\0') {
        if (*pos + 1U < cap) {
            dst[(*pos)++] = s[i];
        }
        i++;
    }
    dst[*pos] = '\0';
}

static void put_hex(char *dst, unsigned cap, unsigned *pos, uint32_t v,
                    unsigned nibbles)
{
    static const char hex[] = "0123456789abcdef";
    unsigned n = nibbles;

    while (n > 0U) {
        n--;
        if (*pos + 1U < cap) {
            dst[(*pos)++] = hex[(v >> (n * 4U)) & 0xFU];
        }
    }
    dst[*pos] = '\0';
}

int bsl_wifi_probe(bsl_wifi_info_t *out)
{
    bsl_fdt_node_t node;
    bsl_sd_io_info_t io;
    bsl_sd_handle_t sd;
    const char *status;
    unsigned i;

    if (out == 0) {
        return (int)BSL_ERR_INVAL;
    }
    out->node_ok = 0U;
    out->node_disabled = 0U;
    out->present = 0U;
    out->cmd5 = 0U;
    out->sta = 0U;
    out->r4 = 0U;
    out->clkcr = 0U;
    out->cmd0 = 0U;
    out->en_drive = 0U;
    out->en_rb = 2U;
    out->wake = 0U;
    out->rca = 0U;
    out->ocr = 0U;
    out->cis_ptr = 0U;
    for (i = 0U; i < 8U; i++) {
        out->cc[i] = 0U;
    }

    if ((bsl_err_t)bsl_fdt_init() != BSL_OK) {
        return (int)BSL_ERR_WIFI_NODE;
    }
    node = bsl_fdt_find(BSL_WIFI_COMPATIBLE, 0U);
    if (node == NULL) {
        return (int)BSL_ERR_WIFI_NODE;
    }
    out->node_ok = 1U;
    status = bsl_fdt_prop_string(node, "status");
    if (status != NULL && status[0] == 'd' && status[1] == 'i') {
        out->node_disabled = 1U;
    }

    /* 节点 disabled 是"本工程不启用它"的决定，不等于总线上没东西；
     * 探测只发只读命令（CMD0/5/3/7/52）并最后 CMD0 归还总线，可以照跑。
     *
     * 关键时序：WL_REG_ON 现在被板上 R72(10K) 上拉到 3V3_WIFI，也就是"一上电就是高"。
     * 直接拉高不会再产生上升沿，模组可能停在旧状态；datasheet 要求这根脚
     * "必须被驱动高或低、不能悬空"，且上电复位是靠 低→高 这个边沿。
     * 所以按"先拉低 20 ms（打复位）→ 再拉高 20 ms（等内部稳压器爬坡）→ CMD5"来做，
     * 失败再整轮复位重试一次。 */
    sd = bsl_sd_open(0U);
    if (sd == 0) {
        return (int)BSL_ERR_WIFI_BUS;
    }
    wifi_lpo_clock(node); /* 先把 32.768 kHz 放到 PA8 上（DTB 开了才有） */
    out->en_drive = (uint8_t)wifi_set_en(node, 0); /* 先压住 REG_ON 打一次复位 */
    out->en_drive = (uint8_t)wifi_set_en(node, 1);
    if (out->en_drive != 0U && s_en_port != NULL) {
        /* 输出后 IDR 仍能读到引脚真实电平：读到 0 说明有东西把这根脚拽住 */
        out->en_rb = (uint8_t)((s_en_port->IDR & s_en_pin) != 0U ? 1U : 0U);
    }
    if (bsl_sd_handle_io_probe(sd, &io) != 0) {
        return (int)BSL_ERR_WIFI_BUS;
    }
    out->wake = wifi_wake_state(node); /* EN=高时模组应该有电，此时读唤醒脚最有意义 */
    if (io.present != 0U) {
        out->en_level = 1U;
    } else {
        /* 第二轮：再走一遍 低→高，给内部 ROM 更长的启动时间。
         * 极性反相的可能也在这里一并试：把 EN 压到低再探一次。 */
        wifi_set_en(node, 0);
        wifi_set_en(node, 1);
        if (bsl_sd_handle_io_probe(sd, &io) != 0) {
            return (int)BSL_ERR_WIFI_BUS;
        }
        if (io.present != 0U) {
            out->en_level = 1U;
        } else {
            wifi_set_en(node, 0);
            if (bsl_sd_handle_io_probe(sd, &io) != 0) {
                return (int)BSL_ERR_WIFI_BUS;
            }
            if (io.present != 0U) {
                out->en_level = 0U;
            } else {
                out->en_level = 0xFFU; /* 两种极性都试过，仍无器件 */
                wifi_set_en(node, 1);
                if (out->wake == 1U) { /* 高阻再确认一次，排除单次读数凑巧 */
                    out->wake = wifi_wake_state(node);
                }
            }
        }
    }
    out->present = io.present;
    out->cmd5 = io.cmd5;
    out->dsta = io.dsta;
    out->r4 = io.r4;
    out->clkcr = io.clkcr;
    out->cmd0 = io.cmd0;
    out->rca = io.rca;
    out->ocr = io.ocr;
    out->cis_ptr = io.cis_ptr;
    out->manf = io.manf;
    out->cardid = io.cardid;
    out->f1_ok = io.f1_ok;
    out->chip_id = io.chip_id;
    out->alp = io.alp;
    out->clk = io.clk;
    out->blk = io.blk;
    out->bsz = io.bsz;
    out->brc = io.brc;
    out->w0 = io.w0;
    out->ht = io.ht;
    out->cap = io.cap;
    out->ccp = io.ccp;
    out->cst = io.cst;
    out->erom = io.erom;
    out->kso = io.kso;
    out->sl = io.sl;
    out->pmu = io.pmu;
    out->pmus = io.pmus;
    out->cap2 = io.cap2;
    out->xtal = io.xtal;
    out->xtc = io.xtc;
    out->w1 = io.w1;
    out->dsta = io.dsta;
    out->dcnt = io.dcnt;
    out->arm = io.arm;
    out->ram = io.ram;
    out->d11 = io.d11;
    out->wpat = io.wpat;
    out->e[0] = io.e[0];
    out->e[1] = io.e[1];
    out->e[2] = io.e[2];
    out->e[3] = io.e[3];
    out->edn = io.edn;
    for (unsigned k = 0U; k < 32U; k++) {
        out->ed[k] = io.ed[k];
    }
    out->nc = io.nc;
    out->bwr = io.bwr;
    for (i = 0U; i < 8U; i++) {
        out->cc[i] = io.cc[i];
    }
    return 0;
}

void bsl_wifi_text(const bsl_wifi_info_t *info, char *dst, unsigned cap)
{
    unsigned pos = 0U;

    if (dst == 0 || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (info == 0) {
        return;
    }
    if (info->node_ok == 0U) {
        put_str(dst, cap, &pos, "wifi: no dtb node");
        return;
    }
    if (info->present == 0U) {
        put_str(dst, cap, &pos, "wifi: none cmd5=");
        put_str(dst, cap, &pos, (info->cmd5 == 1U) ? "to"
                                   : (info->cmd5 == 2U ? "crc" : (info->cmd5 == 3U ? "r4" : "no")));
        put_str(dst, cap, &pos, (info->en_level == 0xFFU) ? " en=HL" : " en=H");
        put_str(dst, cap, &pos, " dsta=");
    put_hex(dst, cap, &pos, info->dsta, 8U);
    put_str(dst, cap, &pos, " dcnt=");
    put_hex(dst, cap, &pos, info->dcnt, 8U);
    put_str(dst, cap, &pos, " dsta=");
    put_hex(dst, cap, &pos, info->dsta, 8U);
    put_str(dst, cap, &pos, " dcnt=");
    put_hex(dst, cap, &pos, info->dcnt, 8U);
    put_str(dst, cap, &pos, " w=");
    put_hex(dst, cap, &pos, info->w0, 4U);
    put_hex(dst, cap, &pos, info->w1, 4U);
    put_str(dst, cap, &pos, " ed=");
        put_hex(dst, cap, &pos, info->en_drive, 1U);
        put_str(dst, cap, &pos, " er=");
        put_hex(dst, cap, &pos, info->en_rb, 1U);
        put_str(dst, cap, &pos, " c0=");
        put_hex(dst, cap, &pos, info->cmd0, 1U);
        put_str(dst, cap, &pos, " cr=");
        put_hex(dst, cap, &pos, info->clkcr, 4U);
        put_str(dst, cap, &pos, " st=");
        put_hex(dst, cap, &pos, info->sta, 8U);
        if (info->cmd5 == 3U) {
            put_str(dst, cap, &pos, " r4=");
            put_hex(dst, cap, &pos, info->r4, 8U);
        }
        /* 唤醒脚结论：hz=拉得动（没人驱动），hi/lo=被外部顶住 */
        put_str(dst, cap, &pos,
                (info->wake == 1U) ? " wake=hz"
                                   : (info->wake == 2U ? " wake=hi"
                                                       : (info->wake == 3U ? " wake=lo" : "")));
        return;
    }
    put_str(dst, cap, &pos, "wifi: io rca=");    put_hex(dst, cap, &pos, info->rca, 4U);
    put_str(dst, cap, &pos, " cc=");
    put_hex(dst, cap, &pos, info->cc[0], 2U);
    put_hex(dst, cap, &pos, info->cc[1], 2U);
    put_hex(dst, cap, &pos, info->cc[2], 2U);
    put_str(dst, cap, &pos, " manf=");
    put_hex(dst, cap, &pos, info->manf, 4U);
    put_str(dst, cap, &pos, " dev=");
    put_hex(dst, cap, &pos, info->cardid, 4U);
    put_str(dst, cap, &pos, " f1=");
    put_hex(dst, cap, &pos, info->f1_ok, 1U);
    put_str(dst, cap, &pos, " id=");
    put_hex(dst, cap, &pos, info->chip_id, 4U);
    put_str(dst, cap, &pos, " alp=");
    put_hex(dst, cap, &pos, info->alp, 1U);
    put_str(dst, cap, &pos, " clk=");
    put_hex(dst, cap, &pos, info->clk, 2U);
    put_str(dst, cap, &pos, " blk=");
    put_hex(dst, cap, &pos, info->blk, 1U);
    put_str(dst, cap, &pos, " bsz=");
    put_hex(dst, cap, &pos, info->bsz, 1U);
    put_str(dst, cap, &pos, " brc=");
    put_hex(dst, cap, &pos, (uint32_t)(info->brc < 0 ? 0xFU : 0U), 1U);
    put_str(dst, cap, &pos, " w0=");
    put_hex(dst, cap, &pos, info->w0, 4U);
    put_str(dst, cap, &pos, " ht=");
    put_hex(dst, cap, &pos, info->ht, 1U);

}

/* 第二行：ChipCommon 的芯片自述。日志行只有一百六十来字节，一行塞不下，
 * 拆成 "wifi: cc ..." 单独一行打。 */
void bsl_wifi_text_cc(const bsl_wifi_info_t *info, char *dst, unsigned cap)
{
    unsigned pos = 0U;

    if (dst == 0 || cap == 0U) {
        return;
    }
    put_str(dst, cap, &pos, "wifi: cc nc=");
    put_hex(dst, cap, &pos, info->nc, 2U);
    put_str(dst, cap, &pos, " arm=");
    put_hex(dst, cap, &pos, info->arm, 8U);
    put_str(dst, cap, &pos, " ram=");
    put_hex(dst, cap, &pos, info->ram, 8U);
    put_str(dst, cap, &pos, " pat=");
    put_hex(dst, cap, &pos, info->wpat, 8U);
    if (info->nc == 0U) {
        unsigned q;

        put_str(dst, cap, &pos, " e=");
        for (q = 0U; q < 4U; q++) {
            put_hex(dst, cap, &pos, info->e[q], 8U);
        }
    }
    put_str(dst, cap, &pos, " pmu=");
    put_hex(dst, cap, &pos, info->pmu, 8U);
    put_str(dst, cap, &pos, " st=");
    put_hex(dst, cap, &pos, info->pmus, 8U);
    put_str(dst, cap, &pos, " ed=");
    put_hex(dst, cap, &pos, info->ed[0], 8U);
    put_hex(dst, cap, &pos, info->ed[1], 8U);
    put_hex(dst, cap, &pos, info->ed[2], 8U);
    put_hex(dst, cap, &pos, info->ed[3], 8U);
    dst[pos] = '\0';
}

void bsl_wifi_text_erom(const bsl_wifi_info_t *info, char *dst, unsigned cap)
{
    unsigned pos = 0U;
    unsigned i;

    if (dst == 0 || cap == 0U) {
        return;
    }
    put_str(dst, cap, &pos, "wifi: wrap ai=");
    for (i = 0U; i < info->edn && i < 16U; i++) {
        put_str(dst, cap, &pos, " ");
        put_hex(dst, cap, &pos, info->ed[i], 8U);
    }
    dst[pos] = '\0';
}

void bsl_wifi_text_erom2(const bsl_wifi_info_t *info, char *dst, unsigned cap)
{
    unsigned pos = 0U;
    unsigned i;

    if (dst == 0 || cap == 0U) {
        return;
    }
    put_str(dst, cap, &pos, "wifi: erom+");
    for (i = 16U; i < info->edn && i < 32U; i++) {
        put_str(dst, cap, &pos, " ");
        put_hex(dst, cap, &pos, info->ed[i], 8U);
    }
    dst[pos] = '\0';
}
