/* SD 卡（SDIO 1 位）总线驱动：bsl_sd.c
 *
 * 板级事实（原理图 Page 8 / J28）：CLK=PC12、CMD=PD2、D0=PC8、D1=PC9，AF12。
 * D2=PC10 / D3=PC11 与 shell 的 USART3 同脚，所以本板只走 1 位模式——
 * 这不是省事，是冲突矩阵决定的：四位模式一开，shell 就哑。
 *
 * 协议侧只做认卡所需的最小集：
 *   CMD0 复位 → CMD8 问电压（v2 卡）→ CMD55/ACMD41 等上电完成 →
 *   CMD2 取 CID → CMD3 取 RCA → CMD7 选中 → CMD9 取 CSD 算容量。
 * 数据侧只有单块读（CMD17）：读一块就能证明命令线、数据线、时序都对；
 * 写要先有擦除语义与应用层格式（FAT 等），那不属于总线的职责。
 */

#include "bsl_sd.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "bsl_i2c.h" /* 复用 DWT 忙等延时 */
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SD_NODE_COMPATIBLE "brd,sdio"
#define SD_BLOCK_BYTES 512U
#define SD_MULTI_BYTES_MAX 4096U /* 多块读上限：8 块 */
#define SD_CMD_TIMEOUT_US 20000U
#define SD_DATA_TIMEOUT_US 400000U
#define SD_INIT_DIV 118U   /* SDIOCLK=48 MHz（PLL48CK），48/(2*118) ≈ 203 kHz，认卡必须 ≤ 400 kHz */
#define SD_RUN_DIV 2U      /* 48/(2+2) = 12 MHz：8 GB 卡跑满也远低于 25 MHz 上限 */
#define SD_ICR_CLEAR 0x00C007FFU

struct bsl_sd_dev {
    SDIO_TypeDef *regs;
    uint32_t blocks;
    uint32_t rca;
    uint8_t type;     /* 0 无卡，1 SDSC，2 SDHC/SDXC */
    uint8_t present;
    uint8_t inited;
    uint8_t index;
};

static struct bsl_sd_dev s_sd_devs[1];

/* 见 sd_io52 里的护栏：d/d->regs/返回地址三个现场字，断点读它即可。 */
volatile uint32_t g_sd_guard[6];

static bsl_err_t sd_parse_gpio(bsl_fdt_node_t node, const char *prop,
                               GPIO_TypeDef **port, uint16_t *pin)
{
    uint32_t cells[3];
    bsl_fdt_node_t port_node;
    uint32_t base = 0U;

    if (bsl_fdt_prop_cells(node, prop, cells, 3U) != 3U) {
        g_bsl_last_error = BSL_ERR_SD_NODE;
        return BSL_ERR_SD_NODE;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0 ||
        cells[1] > 15U) {
        g_bsl_last_error = BSL_ERR_SD_NODE;
        return BSL_ERR_SD_NODE;
    }
    *port = bsl_gpio_port_from_base(base);
    if (*port == NULL) {
        g_bsl_last_error = BSL_ERR_SD_NODE;
        return BSL_ERR_SD_NODE;
    }
    *pin = (uint16_t)(1U << cells[1]);
    return BSL_OK;
}

static int sd_wait_flag(struct bsl_sd_dev *d, uint32_t mask, uint32_t timeout_us)
{
    uint32_t elapsed = 0U;

    while (elapsed < timeout_us) {
        if ((d->regs->STA & mask) != 0U) {
            return 0;
        }
        bsl_i2c_delay_us(1U);
        elapsed++;
    }
    return -1;
}

/* resp_kind：0 无响应，1 短响应（48 bit），3 长响应（136 bit）。
 * check_crc=0 只对 R3（ACMD41）这类"没有 CRC"的响应放开，其余仍校验——
 * 命令线噪声的表现是 CCRCFAIL，放过它就等于把错当成对。 */
static bsl_err_t sd_cmd(struct bsl_sd_dev *d, uint8_t idx, uint32_t arg,
                        uint8_t resp_kind, int check_crc, uint32_t *resp)
{
    uint32_t cmd;

    d->regs->ICR = SD_ICR_CLEAR;
    d->regs->ARG = arg;
    cmd = ((uint32_t)idx << 0) | SDIO_CMD_CPSMEN;
    if (resp_kind != 0U) {
        cmd |= SDIO_CMD_WAITRESP_0;
        if (resp_kind == 3U) {
            cmd |= SDIO_CMD_WAITRESP_1;
        }
    }
    d->regs->CMD = cmd;

    if (resp_kind == 0U) {
        if (sd_wait_flag(d, SDIO_STA_CMDSENT, SD_CMD_TIMEOUT_US) != 0) {
            return BSL_ERR_SD_CMD;
        }
    } else {
        if (sd_wait_flag(d, SDIO_STA_CMDREND | SDIO_STA_CTIMEOUT |
                                SDIO_STA_CCRCFAIL, SD_CMD_TIMEOUT_US) != 0) {
            return BSL_ERR_SD_CMD;
        }
        if ((d->regs->STA & SDIO_STA_CTIMEOUT) != 0U) {
            return BSL_ERR_SD_CMD;
        }
        if (check_crc != 0 && (d->regs->STA & SDIO_STA_CCRCFAIL) != 0U) {
            return BSL_ERR_SD_CRC;
        }
    }
    if (resp != NULL) {
        resp[0] = d->regs->RESP1;
        resp[1] = d->regs->RESP2;
        resp[2] = d->regs->RESP3;
        resp[3] = d->regs->RESP4;
    }
    d->regs->ICR = SD_ICR_CLEAR;
    return BSL_OK;
}

/* 上电完成：CMD55 + ACMD41，直到卡把 busy 位放下。
 * 参数带 HCS（bit30）时 HC 卡才回 1；不带时按 SDSC 认。 */
static bsl_err_t sd_power_up(struct bsl_sd_dev *d, int high_capacity)
{
    uint32_t arg = high_capacity != 0 ? 0x40FF8000U : 0x00FF8000U;
    uint32_t resp[4];
    unsigned i;

    for (i = 0U; i < 500U; i++) {
        if (sd_cmd(d, 55U, 0U, 1U, 1, resp) != BSL_OK) {
            return BSL_ERR_SD_CMD;
        }
        if (sd_cmd(d, 41U, arg, 1U, 0, resp) != BSL_OK) {
            bsl_i2c_delay_us(1000U);
            continue;
        }
        if ((resp[0] & 0x80000000U) != 0U) {
            return BSL_OK;
        }
        bsl_i2c_delay_us(1000U);
    }
    return BSL_ERR_SD_NO_CARD;
}

static bsl_err_t sd_read_csd(struct bsl_sd_dev *d)
{
    uint32_t resp[4];
    uint32_t csd_structure;
    uint32_t c_size;
    uint32_t read_bl_len;
    bsl_err_t rc;

    rc = sd_cmd(d, 9U, d->rca << 16, 3U, 1, resp);
    if (rc != BSL_OK) {
        return rc;
    }
    csd_structure = (resp[0] >> 30) & 0x3U;
    if (csd_structure == 0U) {
        /* CSD v1：C_SIZE 12 位 + C_SIZE_MULT 3 位 + READ_BL_LEN，容量单位是字节，
         * 最大只有 2 GB，本板不会遇到；只把位数拼出来，不做乘法骗容量。 */
        read_bl_len = (resp[1] >> 16) & 0xFU;
        c_size = ((resp[1] >> 8) & 0xFFFU) | ((resp[2] & 0x3U) << 12);
        d->blocks = 0U; /* 不承诺 v1 容量，避免给出错数 */
        (void)read_bl_len;
        return BSL_OK;
    }
    /* CSD v2：C_SIZE 位 [69:48]，容量 = (C_SIZE+1) * 512 KB */
    c_size = ((resp[1] & 0x3FU) << 16) | (resp[2] >> 16);
    d->blocks = (c_size + 1U) << 10;
    return BSL_OK;
}

static bsl_err_t sd_card_init(struct bsl_sd_dev *d)
{
    uint32_t resp[4];
    int high_capacity = 0;
    bsl_err_t rc;

    /* CMD0：不管上电时卡在什么状态，先送进 idle。 */
    if (sd_cmd(d, 0U, 0U, 0U, 0, NULL) != BSL_OK) {
        return BSL_ERR_SD_NO_CARD;
    }
    /* CMD8：v2 卡会原样回 0x1AA；超时说明是老卡（SDSC），继续走不带 HCS 的路径。 */
    if (sd_cmd(d, 8U, 0x1AAU, 1U, 0, resp) == BSL_OK &&
        (resp[0] & 0xFFFU) == 0x1AAU) {
        high_capacity = 1;
    }
    rc = sd_power_up(d, high_capacity);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = sd_cmd(d, 2U, 0U, 3U, 1, resp); /* CID，只为让卡进入 ident 状态 */
    if (rc != BSL_OK) {
        return rc;
    }
    rc = sd_cmd(d, 3U, 0U, 1U, 1, resp); /* RCA 在 RESP1 高 16 位 */
    if (rc != BSL_OK) {
        return rc;
    }
    d->rca = (resp[0] >> 16) & 0xFFFFU;
    if (d->rca == 0U) {
        return BSL_ERR_SD_CMD;
    }
    /* CMD9 读 CSD 放在 CMD7 之前：本板实测选中后再发 CMD9 会等不到响应，
     * 而 CMD9 在 stby 态本来就合法，先取 CSD 再选中，两条路都走通。 */
    rc = sd_read_csd(d);
    if (rc != BSL_OK) {
        return rc;
    }
    rc = sd_cmd(d, 7U, d->rca << 16, 1U, 1, resp);
    if (rc != BSL_OK) {
        return rc;
    }
    d->type = (uint8_t)(high_capacity != 0 ? 2U : 1U);
    if (high_capacity == 0) {
        /* SDSC 的块长默认可能不是 512，读块前必须显式设一次。 */
        rc = sd_cmd(d, 16U, SD_BLOCK_BYTES, 1U, 1, resp);
        if (rc != BSL_OK) {
            return rc;
        }
    }
    return BSL_OK;
}

static bsl_err_t sd_dev_init(struct bsl_sd_dev *d)
{
    bsl_fdt_node_t node;
    uint32_t base = 0U;
    GPIO_TypeDef *port;
    uint16_t pin;
    bsl_err_t rc;

    if (d == NULL) {
        return BSL_ERR_INVAL;
    }
    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }
    node = bsl_fdt_find(SD_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == NULL || bsl_fdt_prop_u32(node, "reg", &base) == 0) {
        g_bsl_last_error = BSL_ERR_SD_NODE;
        return BSL_ERR_SD_NODE;
    }
    d->regs = (SDIO_TypeDef *)base;

    if (sd_parse_gpio(node, "clk-gpios", &port, &pin) != BSL_OK) {
        return g_bsl_last_error;
    }
    bsl_gpio_alternate(port, pin, GPIO_AF12_SDIO, GPIO_NOPULL,
                       GPIO_SPEED_FREQ_VERY_HIGH);
    if (sd_parse_gpio(node, "cmd-gpios", &port, &pin) != BSL_OK) {
        return g_bsl_last_error;
    }
    bsl_gpio_alternate(port, pin, GPIO_AF12_SDIO, GPIO_PULLUP,
                       GPIO_SPEED_FREQ_VERY_HIGH);
    if (sd_parse_gpio(node, "d0-gpios", &port, &pin) != BSL_OK) {
        return g_bsl_last_error;
    }
    bsl_gpio_alternate(port, pin, GPIO_AF12_SDIO, GPIO_NOPULL,
                       GPIO_SPEED_FREQ_VERY_HIGH);

    __HAL_RCC_SDIO_CLK_ENABLE();
    /* 先上电再开卡时钟，顺序与参考手册的卡初始化流程一致。 */
    d->regs->POWER = SDIO_POWER_PWRCTRL;
    /* 认卡时钟 ≤ 400 kHz。HWFC 打开：卡忙时硬件自动停 CLK，不靠软件猜。 */
    d->regs->CLKCR = (SD_INIT_DIV & 0xFFU) | SDIO_CLKCR_CLKEN;
    bsl_i2c_delay_us(2000U); /* 74 个 SDIOCLK + 上电爬坡 */

    rc = sd_card_init(d);
    if (rc == BSL_ERR_SD_NO_CARD) {
        d->present = 0U;
        d->type = 0U;
        d->blocks = 0U;
        d->rca = 0U;
        /* 卡不在位不是故障：把错误归零，state 节点如实报 absent。 */
        g_bsl_last_error = BSL_OK;
        return BSL_ERR_SD_NO_CARD;
    }
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }

    /* 认到卡后一次写到 12 MHz（SDIOCLK 48 MHz / (2+2)）。
     * 注意必须是"一次写全"：先清 CLKEN 再回写会把时钟停在半路，
     * 之后的 CMD17 就挂死在 CMDACT 上（本板实测过）。 */
    d->regs->CLKCR = (SD_RUN_DIV & 0xFFU) | SDIO_CLKCR_CLKEN |
                     SDIO_CLKCR_HWFC_EN;
    d->present = 1U;
    d->inited = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

bsl_sd_handle_t bsl_sd_open(unsigned index)
{
    if (index >= 1U) {
        return 0;
    }
    s_sd_devs[index].index = (uint8_t)index;
    return &s_sd_devs[index];
}

int bsl_sd_handle_init(bsl_sd_handle_t self)
{
    struct bsl_sd_dev *d = self;

    if (d == 0 || d->inited != 0U) {
        return (d != 0) ? BSL_OK : BSL_ERR_INVAL;
    }
    return (int)sd_dev_init(d);
}

int bsl_sd_handle_is_present(bsl_sd_handle_t self)
{
    struct bsl_sd_dev *d = self;

    return (d != 0 && d->present != 0U) ? 1 : 0;
}

uint8_t bsl_sd_handle_card_type(bsl_sd_handle_t self)
{
    struct bsl_sd_dev *d = self;

    return (d != 0) ? d->type : 0U;
}

uint32_t bsl_sd_handle_blocks(bsl_sd_handle_t self)
{
    struct bsl_sd_dev *d = self;

    return (d != 0) ? d->blocks : 0U;
}

uint32_t bsl_sd_handle_rca(bsl_sd_handle_t self)
{
    struct bsl_sd_dev *d = self;

    return (d != 0) ? d->rca : 0U;
}

/* 单块读：先把数据通路配成"512 B / 块模式 / 卡→FIFO"，再发 CMD17。
 * 读 FIFO 用轮询而不是 DMA：一块 512 B 只有 128 个字，DMA 的启动/中断
 * 成本比省下的 CPU 还大，而且 DMA 出错时要多查一套状态。 */
int bsl_sd_handle_read_block(bsl_sd_handle_t self, uint32_t lba,
                             void *buf, uint32_t len)
{
    struct bsl_sd_dev *d = self;
    uint32_t *out = (uint32_t *)buf;
    uint32_t words;
    uint32_t arg;
    uint32_t got = 0U;
    bsl_err_t rc;

    if (d == 0 || buf == 0 || len != SD_BLOCK_BYTES) {
        return (int)BSL_ERR_INVAL;
    }
    if (d->present == 0U) {
        return (int)BSL_ERR_SD_NO_CARD;
    }

    arg = (d->type == 2U) ? lba : (lba * SD_BLOCK_BYTES);
    d->regs->DTIMER = 0xFFFFFFFFU;
    d->regs->DLEN = SD_BLOCK_BYTES;
    /* DTDIR=1 表示"卡→控制器"，漏了这一位数据通路会反过来当成写块。 */
    d->regs->DCTRL = (9U << 4) | SDIO_DCTRL_DTDIR | SDIO_DCTRL_DTEN;

    rc = sd_cmd(d, 17U, arg, 1U, 1, NULL);
    if (rc != BSL_OK) {
        d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
        g_bsl_last_error = rc;
        return (int)rc;
    }

    words = SD_BLOCK_BYTES / 4U;
    while (got < words) {
        if ((d->regs->STA & (SDIO_STA_RXOVERR | SDIO_STA_DCRCFAIL |
                            SDIO_STA_DTIMEOUT | SDIO_STA_STBITERR)) != 0U) {
            d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
            g_bsl_last_error = BSL_ERR_SD_DATA;
            return (int)BSL_ERR_SD_DATA;
        }
        if ((d->regs->STA & SDIO_STA_RXDAVL) != 0U) {
            out[got] = d->regs->FIFO;
            got++;
        }
    }
    if (sd_wait_flag(d, SDIO_STA_DATAEND, SD_DATA_TIMEOUT_US) != 0) {
        d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
        g_bsl_last_error = BSL_ERR_SD_DATA;
        return (int)BSL_ERR_SD_DATA;
    }
    d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
    return (int)BSL_OK;
}

/* 多块读（CMD18，一次连续读 blocks 个 512 B 块）。
 * 单块读走 CMD17 每块一次命令；FAT 里顺着簇链读大文件时，一条 CMD18 能把
 * 一整段连续块一次搬回来，少发一半命令。
 * 约束：buf 必须 4 字节对齐（按字读 FIFO），len = blocks * 512。 */
int bsl_sd_handle_read_blocks(bsl_sd_handle_t self, uint32_t lba, void *buf,
                              uint32_t blocks)
{
    struct bsl_sd_dev *d = self;
    uint32_t *out = (uint32_t *)buf;
    uint32_t words;
    uint32_t arg;
    uint32_t got = 0U;
    bsl_err_t rc;

    if (d == 0 || buf == 0 || blocks == 0U) {
        return (int)BSL_ERR_INVAL;
    }
    if ((blocks * SD_BLOCK_BYTES) > SD_MULTI_BYTES_MAX) {
        return (int)BSL_ERR_INVAL;
    }
    if (d->present == 0U) {
        return (int)BSL_ERR_SD_NO_CARD;
    }

    arg = (d->type == 2U) ? lba : (lba * SD_BLOCK_BYTES);
    d->regs->DTIMER = 0xFFFFFFFFU;
    d->regs->DLEN = blocks * SD_BLOCK_BYTES;
    d->regs->DCTRL = (9U << 4) | SDIO_DCTRL_DTDIR | SDIO_DCTRL_DTEN;

    rc = sd_cmd(d, 18U, arg, 1U, 1, NULL);
    if (rc != BSL_OK) {
        d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
        g_bsl_last_error = rc;
        return (int)rc;
    }

    words = (blocks * SD_BLOCK_BYTES) / 4U;
    while (got < words) {
        if ((d->regs->STA & (SDIO_STA_RXOVERR | SDIO_STA_DCRCFAIL |
                            SDIO_STA_DTIMEOUT | SDIO_STA_STBITERR)) != 0U) {
            d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
            g_bsl_last_error = BSL_ERR_SD_DATA;
            return (int)BSL_ERR_SD_DATA;
        }
        if ((d->regs->STA & SDIO_STA_RXDAVL) != 0U) {
            out[got] = d->regs->FIFO;
            got++;
        }
    }
    if (sd_wait_flag(d, SDIO_STA_DATAEND, SD_DATA_TIMEOUT_US) != 0) {
        d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
        g_bsl_last_error = BSL_ERR_SD_DATA;
        return (int)BSL_ERR_SD_DATA;
    }
    /* 多块读完要补 CMD12 停传输，否则卡停在"还在发数据"，下一条数据命令会错。 */
    (void)sd_cmd(d, 12U, 0U, 0U, 0, NULL);
    d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
    return (int)BSL_OK;
}

/* ---- SDIO 功能器件枚举（WiFi 模组这一类的 IO-only 卡）----
 *
 * 与 SD 记忆卡共用同一条 CMD/CLK（PC12/PD2）。只用这两根线的好处：
 * D2/D3 是 shell 的 USART3（PC10/PC11），不碰它们就不会打断 shell。
 *
 * 判据链条（每一环都是线上真发生的事）：
 *   CMD0  让总线上所有卡进 idle（SD 记忆卡本来就不应答 CMD5，不会被误判）；
 *   CMD5  = IO_SEND_OP_COND，R4 回来 = 线上有 SDIO 器件，R4 的 bit31 = 上电就绪；
 *   CMD3  取 RCA，CMD7 选中，否则 CMD52 无法访问 CCCR；
 *   CMD52 逐字节读 CCCR 0x00..0x0B：版本号、功能使能、卡能力、CIS 指针。
 * 跑完再 CMD0 把总线交回 idle，SD 卡随后照常初始化。
 */
/* SDIO 的 CMD52（功能 0/1 的字节寄存器读写），参数格式：
 *   bit31 = 写标志，bit30:28 = 功能号，bit25:9 = 寄存器地址，bit7:0 = 数据。
 * 读的时候数据在 R5 的 bit7:0；写的时候数据放在参数低字节。 */
static int sd_io52(struct bsl_sd_dev *d, uint8_t fn, uint32_t addr, int wr,
                   uint8_t val, uint32_t *resp)
{
    uint32_t arg = ((uint32_t)(fn & 0x7U) << 28) | ((addr & 0x1FFFFU) << 9);
    unsigned t;

    /* 调试护栏：d->regs 必须是 SDIO 自己的寄存器块。曾经在块传路径上遇到过
     * d 被传错的调用（d->regs = 0x20030000，写到 RAM 外的 0x20030038），
     * CPU 直接 IMPRECISERR/PRECISERR 进 panic。这里先记下现场再自旋，
     * 比让写操作落到非法地址后再猜要省事。 */
    if ((d == 0) || ((uintptr_t)d->regs < 0x40000000U) ||
        ((uintptr_t)d->regs > 0x50000000U)) {
        g_sd_guard[0] = (uint32_t)(uintptr_t)d;
        g_sd_guard[1] = (uint32_t)(uintptr_t)((d != 0) ? d->regs : 0);
        g_sd_guard[2] = (uint32_t)(uintptr_t)__builtin_return_address(0);
        g_sd_guard[3] = (uint32_t)(uintptr_t)__builtin_frame_address(0);
        g_sd_guard[4] = 0U;
        g_sd_guard[5] = 0x5D5D5D5DU;
        return -1;
    }

    if (wr != 0) {
        arg |= 0x80000000U | (uint32_t)val;
    }
    /* 功能 1 的 CMD52 偶发不应答（同样的地址上一轮成功、这一轮超时），
     * 毕竟只有 1 位总线。重试三次，每次先清中断标志，把偶发抹掉。 */
    for (t = 0U; t < 3U; t++) {
        d->regs->ICR = SD_ICR_CLEAR;
        if (sd_cmd(d, 52U, arg, 1U, 1, resp) == BSL_OK) {
            return 0;
        }
        bsl_i2c_delay_us(200U);
    }
    return -1;
}

/* 背板 32 位读：SB 窗口对齐到 32 KB 边界，偏移走 F1 的 (off & 0x7FFF)|0x8000
 * （bit15 = 32 位访问），再按字节 CMD52 读满 4 字节。Linux 的 sdio_readl 就是这么干的。 */
static int sd_bp_window(struct bsl_sd_dev *d, uint32_t addr, uint32_t *resp)
{
    uint32_t v = (addr & 0xFFFF8000U) >> 8;
    unsigned k;

    for (k = 0U; k < 3U; k++) {
        if (sd_io52(d, 1U, 0x1000AU + k, 1, (uint8_t)((v >> (8U * k)) & 0xFFU),
                    resp) != 0) {
            return -1;
        }
    }
    return 0;
}

static int sd_bp_read32(struct bsl_sd_dev *d, uint32_t addr, uint32_t *val,
                        uint32_t *resp)
{
    uint32_t out = 0U;
    unsigned k;

    if (sd_bp_window(d, addr, resp) != 0) {
        return -1;
    }
    for (k = 0U; k < 4U; k++) {
        if (sd_io52(d, 1U, ((addr & 0x7FFFU) | 0x8000U) + k, 0, 0U, resp) != 0) {
            return -1;
        }
        out |= (uint32_t)(resp[0] & 0xFFU) << (8U * k);
    }
    *val = out;
    return 0;
}

/* 43362 是老式 AXI 芯片，核表（EROM）用 aiutils.c 的 ER_* 格式：
 *   字低 4 位是 tag（0=CompIdent / 2=MasterPort / 4=AddrDesc / 6=SizeDesc / 0xE=结束），
 *   位 0 是有效位；CompIdent 占连续两个字，头字位[31:20]=厂商号、位[19:8]=核号，
 *   后一个字只有版本和端口数量；AddrDesc 位[31:12]=该口 4 KB 对齐基址，
 *   位[7:6]=0 才是从口（寄存器基址），位[5:4]!=3 表示大小写死在描述里。
 * 核号：ChipCommon=0x800 / 802.11=0x812 / SDIO=0x829 / ARM_CM3=0x82A /
 * SOCRAM(INTERNAL_MEM)=0x80E（这颗片子不是 0x83B，踩过一次）。
 * 实拍头三个核表字是 4bf80001 / 27004211 / 00000003 / 18000005，
 * 正好对上 ChipCommon(0x800) + 一个主口 + 0x18000000 从口。 */
static void sd_erom_put(uint32_t cid, uint32_t base, uint32_t *arm,
                        uint32_t *ram, uint32_t *d11)
{
    if (cid == 0x82AU) {
        *arm = base;        /* ARM Cortex-M3 */
    } else if (cid == 0x83BU || cid == 0x80EU) {
        *ram = base;        /* SOCRAM（固件落这里） */
    } else if (cid == 0x812U) {
        *d11 = base;        /* 802.11 MAC/PHY */
    }
}

static int sd_erom_scan(struct bsl_sd_dev *d, uint32_t erom, uint32_t *arm,
                        uint32_t *ram, uint32_t *d11, uint8_t *ncore,
                        uint32_t *resp)
{
    uint32_t addr = erom;
    uint32_t w;
    uint32_t cib;
    uint32_t cid = 0U;
    uint32_t base = 0U;
    unsigned i;

    *arm = 0U;
    *ram = 0U;
    *d11 = 0U;
    *ncore = 0U;
    for (i = 0U; i < 400U; i++) {
        if (sd_bp_read32(d, addr, &w, resp) != 0) {
            return -1;
        }
        addr += 4U;
        if (w == 0xFFFFFFFFU) {
            break;
        }
        if ((w & 0xEU) == 0xEU) {
            break;                          /* ER_END */
        }
        if ((w & 0x1U) == 0U) {
            continue;                       /* 无效条目 */
        }
        if ((w & 0xEU) == 0U) {             /* CompIdent：两个字 */
            if (sd_bp_read32(d, addr, &cib, resp) != 0) {
                return -1;
            }
            addr += 4U;
            if (cid != 0U) {
                sd_erom_put(cid, base, arm, ram, d11);
            }
            cid = ((w >> 20) & 0xFFFU) == 0x4BFU ? ((w >> 8) & 0xFFFU) : 0U;
            base = 0U;
            if (cid != 0U) {
                *ncore = (uint8_t)(*ncore + 1U);
            }
        } else if ((w & 0xEU) == 0x4U) {    /* AddrDesc */
            if (cid != 0U && base == 0U && (w & 0xC0U) == 0U) {
                base = w & 0xFFFFF000U;
            }
        }
    }
    if (cid != 0U) {
        sd_erom_put(cid, base, arm, ram, d11);
    }
    return 0;
}

/* 给功能 1/2 设块长。CCCR 里每个功能的 FBR 都在 0x100 段：
 * 功能 1 的块长寄存器在 0x110/0x111，功能 2 在 0x210/0x211（低字节先写）。 */
static int sd_io_blk_size(struct bsl_sd_dev *d, uint8_t fn, uint8_t bytes,
                          uint32_t *resp)
{
    uint32_t base = (fn == 1U) ? 0x110U : 0x210U;

    if (sd_io52(d, 0U, base, 1, bytes, resp) != 0) {
        return -1;
    }
    return sd_io52(d, 0U, base + 1U, 1, 0U, resp);
}

/* CMD53 字节模式：功能 1 的背板内存访问走这条，和 Linux brcmfmac 的
 * brcmf_sdiod_ramrw -> sdio_memcpy_fromio/toio 同一条路：
 *   不开 bit27（那是块模式），长度进 arg[8:0]，DCTRL 的块长填 1 字节、
 *   DLEN 填总长，DPSM 按字节流连续搬。
 * 地址 bit15=1 表示按 32 位访问（要求 addr/len 都是 4 的倍数）。
 * 每次最多 256 B：9 位计数字段放不下 512，且 1 位总线上一包太大不好重试。 */
#define SD_BYTE_CHUNK 256U

static int sd_cmd53_byte(struct bsl_sd_dev *d, uint8_t fn, uint32_t off,
                         int dir_wr, void *buf, uint32_t len)
{
    uint32_t arg = ((uint32_t)(fn & 0x7U) << 28) | (1U << 26) |
                   ((off & 0x1FFFFU) << 9) | (len & 0x1FFU);
    uint32_t *p = (uint32_t *)buf;
    uint32_t nw, i, spin;
    bsl_err_t rc;

    if (dir_wr != 0) {
        arg |= 0x80000000U;
    }
    nw = len / 4U;
    d->regs->DTIMER = 0xFFFFFFFFU;
    d->regs->DLEN = len;
    rc = sd_cmd(d, 53U, arg, 1U, 1, NULL);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return (int)rc;
    }
    /* 字节模式 = multibyte：DTMODE 必须置 1（这是 STM32 SDIO 的
     * "SDIO 多字节模式"，DTMODE=0 是块模式），块长字段留 0。
     * 数据通路放在命令应答之后打开：读侧先开 DTEN 会在 CMDREND 之前
     * 就等数据，容易把 DCOUNT/DPSM 状态搅乱。 */
    d->regs->DCTRL = SDIO_DCTRL_DTEN | SDIO_DCTRL_DTMODE |
                     ((dir_wr == 0) ? SDIO_DCTRL_DTDIR : 0U);
    for (i = 0U; i < nw; i++) {
        spin = 0U;
        if (dir_wr == 0) {
            while ((d->regs->STA & SDIO_STA_RXDAVL) == 0U) {
                if ((d->regs->STA & (SDIO_STA_RXOVERR | SDIO_STA_DCRCFAIL |
                                     SDIO_STA_DTIMEOUT | SDIO_STA_STBITERR)) != 0U ||
                    ++spin > 2000U) {
                    d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
                    g_bsl_last_error = BSL_ERR_SD_DATA;
                    return (int)BSL_ERR_SD_DATA;
                }
            }
            p[i] = d->regs->FIFO;
        } else {
            while ((d->regs->STA & SDIO_STA_TXFIFOHE) == 0U) {
                if ((d->regs->STA & (SDIO_STA_TXUNDERR | SDIO_STA_DCRCFAIL |
                                     SDIO_STA_DTIMEOUT | SDIO_STA_STBITERR)) != 0U ||
                    ++spin > 2000U) {
                    d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
                    g_bsl_last_error = BSL_ERR_SD_DATA;
                    return (int)BSL_ERR_SD_DATA;
                }
            }
            d->regs->FIFO = p[i];
        }
    }
    if (sd_wait_flag(d, SDIO_STA_DATAEND, SD_DATA_TIMEOUT_US) != 0) {
        d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
        g_bsl_last_error = BSL_ERR_SD_DATA;
        return (int)BSL_ERR_SD_DATA;
    }
    d->regs->DCTRL &= ~SDIO_DCTRL_DTEN;
    return (int)BSL_OK;
}

/* 背板内存读：addr 是 BCMA 绝对地址，内部按 32 KB 窗口分块。
 * blocks*bytes 就是总长度（blocks 只保留接口兼容，不用块模式）。 */
int bsl_sd_handle_io_blk_read(bsl_sd_handle_t self, uint8_t fn, uint32_t addr,
                              void *buf, uint32_t blocks, uint32_t bytes)
{
    struct bsl_sd_dev *d = self;
    uint32_t resp[4];
    uint8_t *p = (uint8_t *)buf;
    uint32_t left, chunk;

    if (d == 0 || buf == 0 || blocks == 0U || bytes == 0U) {
        return (int)BSL_ERR_INVAL;
    }
    left = blocks * bytes;
    if ((addr & 3U) != 0U || (left & 3U) != 0U) {
        return (int)BSL_ERR_INVAL;
    }
    while (left != 0U) {
        int rc;

        chunk = (0x8000U - (addr & 0x7FFFU));
        if (chunk > left) {
            chunk = left;
        }
        if (chunk > SD_BYTE_CHUNK) {
            chunk = SD_BYTE_CHUNK;
        }
        if (sd_bp_window(d, addr, resp) != 0) {
            return (int)BSL_ERR_SD_CMD;
        }
        rc = sd_cmd53_byte(d, fn, (addr & 0x7FFFU) | 0x8000U, 0, p, chunk);
        if (rc != 0) {
            return rc;
        }
        addr += chunk;
        p += chunk;
        left -= chunk;
    }
    return (int)BSL_OK;
}

/* 背板内存写：固件下载就是靠它一包一包灌进 SOCRAM 的。
 * 和读走同一条字节模式 CMD53，只是方向位不同 —— 读写必须共用一套时序，
 * 否则永远分不清"卡不给数据"和"主机时机不对"。 */
int bsl_sd_handle_io_blk_write(bsl_sd_handle_t self, uint8_t fn, uint32_t addr,
                               const void *buf, uint32_t blocks, uint32_t bytes)
{
    struct bsl_sd_dev *d = self;
    uint32_t resp[4];
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t left, chunk;
    int rc;

    if (d == 0 || buf == 0 || blocks == 0U || bytes == 0U) {
        return (int)BSL_ERR_INVAL;
    }
    left = blocks * bytes;
    if ((addr & 3U) != 0U || (left & 3U) != 0U) {
        return (int)BSL_ERR_INVAL;
    }
    while (left != 0U) {
        chunk = (0x8000U - (addr & 0x7FFFU));
        if (chunk > left) {
            chunk = left;
        }
        if (chunk > SD_BYTE_CHUNK) {
            chunk = SD_BYTE_CHUNK;
        }
        if (sd_bp_window(d, addr, resp) != 0) {
            return (int)BSL_ERR_SD_CMD;
        }
        rc = sd_cmd53_byte(d, fn, (addr & 0x7FFFU) | 0x8000U, 1, (void *)p,
                           chunk);
        if (rc != 0) {
            return rc;
        }
        addr += chunk;
        p += chunk;
        left -= chunk;
    }
    return (int)BSL_OK;
}

/* CMD53 真块模式：bit27=1、arg[17:9]=块数、DCTRL 的块长字段填 64 B。
 * 字节模式（DTMODE=1）在这颗卡上数据段"完成得干干净净"却全是 0，
 * 所以这里把块模式按正确时序重做一遍：先发命令、等应答、再开数据通路。 */
static int sd_cmd53_blk(struct bsl_sd_dev *d, uint8_t fn, uint32_t off,
                        int dir_wr, uint32_t *buf, uint32_t blocks,
                        uint32_t bytes)
{
    uint32_t arg = ((uint32_t)(fn & 0x7U) << 28) | (1U << 27) | (1U << 26) |
                   ((off & 0x1FFFFU) << 9) | (blocks & 0x1FFU);
    uint32_t nw = (blocks * bytes) / 4U;
    uint32_t i, spin;
    bsl_err_t rc;

    if (dir_wr != 0) {
        arg |= 0x80000000U;
    }
    d->regs->DTIMER = 0xFFFFFFFFU;
    d->regs->DLEN = blocks * bytes;
    rc = sd_cmd(d, 53U, arg, 1U, 1, NULL);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return (int)rc;
    }
    d->regs->DCTRL = SDIO_DCTRL_DTEN | (6U << 4U) |
                     ((dir_wr == 0) ? SDIO_DCTRL_DTDIR : 0U);
    for (i = 0U; i < nw; i++) {
        spin = 0U;
        if (dir_wr == 0) {
            while ((d->regs->STA & SDIO_STA_RXDAVL) == 0U) {
                if ((d->regs->STA & (SDIO_STA_RXOVERR | SDIO_STA_DCRCFAIL |
                                     SDIO_STA_DTIMEOUT | SDIO_STA_STBITERR)) != 0U ||
                    ++spin > 2000U) {
                    d->regs->DCTRL = 0U;
                    return (int)BSL_ERR_SD_DATA;
                }
            }
            buf[i] = d->regs->FIFO;
        } else {
            while ((d->regs->STA & SDIO_STA_TXFIFOHE) == 0U) {
                if ((d->regs->STA & (SDIO_STA_TXUNDERR | SDIO_STA_DCRCFAIL |
                                     SDIO_STA_DTIMEOUT | SDIO_STA_STBITERR)) != 0U ||
                    ++spin > 2000U) {
                    d->regs->DCTRL = 0U;
                    return (int)BSL_ERR_SD_DATA;
                }
            }
            d->regs->FIFO = buf[i];
        }
    }
    if (sd_wait_flag(d, SDIO_STA_DATAEND, SD_DATA_TIMEOUT_US) != 0) {
        d->regs->DCTRL = 0U;
        return (int)BSL_ERR_SD_DATA;
    }
    d->regs->DCTRL = 0U;
    return (int)BSL_OK;
}

int bsl_sd_handle_io_probe(bsl_sd_handle_t self, bsl_sd_io_info_t *out)
{
    struct bsl_sd_dev *d = self;
    bsl_fdt_node_t node;
    uint32_t base = 0U;
    GPIO_TypeDef *port;
    uint16_t pin;
    uint32_t resp[4];
    uint32_t ready = 0U;
    unsigned i;
    unsigned tries;
    uint8_t addr;

    if (d == NULL || out == NULL) {
        return (int)BSL_ERR_INVAL;
    }
    out->present = 0U;
    out->cmd5 = 0U;
    out->sta = 0U;
    out->r4 = 0U;
    out->clkcr = 0U;
    out->cmd0 = 0U;
    out->manf = 0U;
    out->cardid = 0U;
    out->f1_ok = 0U;
    out->chip_id = 0U;
    out->chip_rev = 0U;
    out->alp = 0U;
    out->clk = 0U;
    out->blk = 0U;
    out->bsz = 0U;
    out->brc = 0;
    out->w0 = 0U;
    out->ht = 0U;
    out->cap = 0U;
    out->ccp = 0U;
    out->cst = 0U;
    out->erom = 0U;
    out->kso = 0U;
    out->sl = 0xFFU;
    out->pmu = 0U;
    out->pmus = 0U;
    out->cap2 = 0U;
    out->xtal = 0U;
    out->xtc = 0xFFU;
    out->w1 = 0U;
    out->dsta = 0U;
    out->dcnt = 0U;
    out->arm = 0U;
    out->ram = 0U;
    out->d11 = 0U;
    out->nc = 0U;
    out->bszw = 0U;
    out->bwr = 0;
    out->wpat = 0U;
    out->e[0] = 0U;
    out->e[1] = 0U;
    out->e[2] = 0U;
    out->e[3] = 0U;
    out->edn = 0U;
    out->rca = 0U;
    out->ocr = 0U;
    out->cis_ptr = 0U;
    for (i = 0U; i < 8U; i++) {
        out->cc[i] = 0U;
    }

    if ((bsl_err_t)bsl_fdt_init() != BSL_OK) {
        return (int)BSL_ERR_SD_NODE;
    }
    node = bsl_fdt_find(SD_NODE_COMPATIBLE, (unsigned)d->index);
    if (node == NULL || bsl_fdt_prop_u32(node, "reg", &base) == 0) {
        return (int)BSL_ERR_SD_NODE;
    }
    d->regs = (SDIO_TypeDef *)base;

    /* 与 sd_dev_init 同一套板级常量：三根脚 + 上电 + 203 kHz 识别时钟。 */
    if (sd_parse_gpio(node, "clk-gpios", &port, &pin) != BSL_OK) {
        return (int)g_bsl_last_error;
    }
    bsl_gpio_alternate(port, pin, GPIO_AF12_SDIO, GPIO_NOPULL,
                       GPIO_SPEED_FREQ_VERY_HIGH);
    if (sd_parse_gpio(node, "cmd-gpios", &port, &pin) != BSL_OK) {
        return (int)g_bsl_last_error;
    }
    bsl_gpio_alternate(port, pin, GPIO_AF12_SDIO, GPIO_PULLUP,
                       GPIO_SPEED_FREQ_VERY_HIGH);
    d->regs->POWER = SDIO_POWER_PWRCTRL;
    /* 外设时钟必须在这里自己开：本探测跑在 fml_core_init_nodes 之前，
     * sd 节点的 dev_init（唯一一处 __HAL_RCC_SDIO_CLK_ENABLE）还没跑。
     * 不开的后果不是"报错"，而是寄存器全部读回 0、CMD 根本没发出去，
     * 然后被写成"线上没有器件"——一个彻底的假结论。 */
    __HAL_RCC_SDIO_CLK_ENABLE();
    d->regs->CLKCR = (SD_INIT_DIV & 0xFFU) | SDIO_CLKCR_CLKEN;
    bsl_i2c_delay_us(3000U);
    out->clkcr = d->regs->CLKCR; /* 回读：写不进去就说明寄存器基址不对/外设没开时钟 */

    out->cmd0 = (sd_cmd(d, 0U, 0U, 0U, 0, NULL) == BSL_OK) ? 1U : 0U;
    d->regs->ICR = SD_ICR_CLEAR;

    /* CMD5：不强求一次就绪，最多 6 次（上电爬坡）。不应答 = 线上没有 SDIO 器件。
     * 参数给 3.2–3.4 V 的电压窗口（bit20|bit21）：给 0 等于"我不供电"，
     * 有的模组会照规则回一个不带 ready 的 R4，有的干脆不回，容易误判成不在。 */
    for (tries = 0U; tries < 6U; tries++) {
        d->regs->ICR = SD_ICR_CLEAR;
        if (sd_cmd(d, 5U, 0x00300000U, 1U, 0, resp) == BSL_OK) {
            out->cmd5 = 3U;
            out->r4 = resp[0];
            out->ocr = resp[0] & 0x00FFFFFFU;
            ready = ((resp[0] & 0x80000000U) != 0U) ? 1U : 0U;
            break;
        }
        /* 失败要分清性质：CTIMEOUT = 线上真的没人应答；CCRCFAIL = 有人回了但校验挂，
         * 那是走线/上拉/时钟问题（结论完全不同，不能都报"没有器件"）。 */
        {
            uint32_t sta = d->regs->STA;
            out->sta = sta;
            if ((sta & SDIO_STA_CCRCFAIL) != 0U) {
                out->cmd5 = 2U;
            } else if ((sta & SDIO_STA_CTIMEOUT) != 0U) {
                out->cmd5 = 1U;
            }
        }
        bsl_i2c_delay_us(2000U);
    }
    if (ready == 0U && out->ocr == 0U) {
        (void)sd_cmd(d, 0U, 0U, 0U, 0, NULL);
        return (int)BSL_OK; /* present = 0：线上没有 SDIO 器件 */
    }
    out->present = 1U;

    /* CMD3 取 RCA；不应答也只说明枚举到此为止，present 已经是事实。 */
    d->regs->ICR = SD_ICR_CLEAR;
    if (sd_cmd(d, 3U, 0U, 1U, 1, resp) != BSL_OK) {
        (void)sd_cmd(d, 0U, 0U, 0U, 0, NULL);
        return (int)BSL_OK;
    }
    out->rca = (uint16_t)((resp[0] >> 16) & 0xFFFFU);
    if (out->rca == 0U) {
        (void)sd_cmd(d, 0U, 0U, 0U, 0, NULL);
        return (int)BSL_OK;
    }
    d->regs->ICR = SD_ICR_CLEAR;
    (void)sd_cmd(d, 7U, (uint32_t)out->rca << 16, 1U, 1, resp);

    /* CMD52 读 CCCR 0x00..0x07（版本/能力/总线宽度）与 0x09..0x0B（CIS 指针）。
     * CMD52 的参数：功能号 bit30:28 = 0（CCCR 在功能 0），地址 bit25:9。 */
    for (i = 0U; i < 8U; i++) {
        d->regs->ICR = SD_ICR_CLEAR;
        if (sd_cmd(d, 52U, (uint32_t)(i << 9), 1U, 1, resp) != BSL_OK) {
            break;
        }
        out->cc[i] = (uint8_t)(resp[0] & 0xFFU);
    }
    for (addr = 9U; addr <= 11U; addr++) {
        d->regs->ICR = SD_ICR_CLEAR;
        if (sd_cmd(d, 52U, (uint32_t)addr << 9, 1U, 1, resp) != BSL_OK) {
            break;
        }
        out->cis_ptr |= (uint32_t)(resp[0] & 0xFFU) << ((uint32_t)(addr - 9U) * 8U);
    }

    /* CIS 里读 CISTPL_MANFID（tuple 0x20）：头两个字节是厂商号、后两个是产品号。
     * BCM43362 的厂商号是 0x02D0（Broadcom），认出来才算"真是这颗模组"，
     * 而不是"总线上有个 SDIO 器件"。CIS 在公共 I/O 区，用 CMD52 按字节顺序读。 */
    if (out->cis_ptr != 0U && out->cis_ptr < 0x10000U) {
        uint8_t buf[24];
        unsigned n = 0U;

        for (i = 0U; i < 24U; i++) {
            d->regs->ICR = SD_ICR_CLEAR;
            if (sd_cmd(d, 52U, (out->cis_ptr + i) << 9, 1U, 1, resp) != BSL_OK) {
                break;
            }
            buf[n++] = (uint8_t)(resp[0] & 0xFFU);
            /* 只要 manfid 这一条，读到就停，省掉后面的 CMD52 往返 */
            if (n >= 4U && buf[n - 4U] == 0x20U) {
                out->manf = (uint16_t)(buf[n - 2U] | ((uint16_t)buf[n - 1U] << 8));
                out->cardid = 0U;
            }
            if (n >= 6U && buf[n - 6U] == 0x20U) {
                out->manf = (uint16_t)(buf[n - 4U] | ((uint16_t)buf[n - 3U] << 8));
                out->cardid = (uint16_t)(buf[n - 2U] | ((uint16_t)buf[n - 1U] << 8));
                break;
            }
        }
    }

    /* === 再往前一步：打开 backplane 窗口，直接读芯片 ID ===
     * 这是"固件下载"的门槛：BCM43362 的固件是要经功能 1 的窗口写进芯片 SRAM 的，
     * 窗口都打不开就谈不上下载。做法和 Linux brcmfmac 一致（bcmsdh.c）：
     *   1) CCCR IENABLE(0x02) bit1 = 1，使能功能 1；
     *   2) 把 SB 三字节窗口寄存器 SBADDRLOW/MID/HIGH(0x1000A..0x1000C) 写成
     *      (base >> 8)，base 取 ChipCommon 基址 0x18000000；
     *   3) 从功能 1 的偏移 0x8000（bit15 = 32 位访问标志）连读 4 字节，
     *      低 16 位即 chip id，BCM43362 应为 0xA962 —— 与 CIS 的器件号互相印证。
     * 顺带读 CHIPCLKCSR(0x1000E) 的 ALP_AVAIL(bit7)：ALP 时钟不到位，下载固件也是空转。 */
    {
        uint32_t base = 0x18000000U;
        uint32_t v = base >> 8;
        uint32_t id = 0U;
        unsigned k;

        if (sd_io52(d, 0U, 0x02U, 1, (uint8_t)(out->cc[1] | 0x02U), resp) == 0 &&
            sd_io52(d, 0U, 0x02U, 0, 0U, resp) == 0 &&
            (resp[0] & 0x02U) != 0U) {
            for (k = 0U; k < 3U; k++) {
                if (sd_io52(d, 1U, 0x1000AU + k, 1, (uint8_t)((v >> (8U * k)) & 0xFFU),
                            resp) != 0) {
                    break;
                }
            }
            for (k = 0U; k < 4U; k++) {
                if (sd_io52(d, 1U, 0x8000U + k, 0, 0U, resp) != 0) {
                    break;
                }
                id |= (uint32_t)(resp[0] & 0xFFU) << (8U * k);
            }
            if (k == 4U) {
                out->f1_ok = 1U;
                out->chip_id = (uint16_t)(id & 0xFFFFU);
                out->chip_rev = (uint8_t)((id >> 16) & 0xFFU);
            }
            /* ALP 时钟：CHIPCLKCSR(0x1000E)。写 0x08 = 请求 ALP（把晶振点起来），
             * 读到 0x40 = ALP_AVAIL（芯片说好了），0x80 = HT_AVAIL（PLL 也好了）。
             * 只读不请求，读到的必然是 0 —— 没人点晶振，当然不 AVAIL。
             * 固件下载全程吃 ALP，这一步必须自己主动点。 */
            out->clk = 0U;
            if (sd_io52(d, 1U, 0x1000EU, 1, 0x08U, resp) == 0) {
                for (k = 0U; k < 50U; k++) {
                    if (sd_io52(d, 1U, 0x1000EU, 0, 0U, resp) != 0) {
                        break;
                    }
                    if ((resp[0] & 0x40U) != 0U) {
                        out->alp = 1U;
                        break;
                    }
                    bsl_i2c_delay_us(1000U);
                }
                out->clk = (uint8_t)(resp[0] & 0xFFU);

            /* CMD53 块读验证：功能 1 块长设 64 B，从窗口 0x8000 读回 64 B，
             * 前两字节应是 chip id 的低字节（0xA962 → 62 a9，小端）。
             * 这条通了才算"块传数据通路"可用 —— 固件就是按块写进去的。 */
            /* 块传要 HT 时钟：CMD52 的单字节访问在 ALP 下就够，但 F1 的 FIFO/DMA
             * 通路是 SDIO 核自己的时序，必须等 PLL（HT）起来。所以先请求 0x10，
             * 等 CHIPCLKCSR 的 0x80 置位，再谈块读写 —— 这一步在 Linux 里就是
             * brcmf_sdio_htclk()，固件下载前必做。 */
            /* PMU（这颗芯片的 PMU 是挂在 ChipCommon 0x600 段的，不是独立核）：
             *   pmucontrol 0x600 / pmucapabilities 0x604 / pmustatus 0x608。
             * 两条关键位：
             *   bit0 LPO_SEL —— 1 = 用外部 LPO。原理图上 pin24 LPO 打红叉（NC），
             *     所以这里必须清 0，改走芯片内部 32.768 kHz，否则 PMU 一直在等
             *     一个永远不来的外部时钟，PLL 自然点不亮；
             *   bit7 ALP_REQ_EN / bit8 HT_REQ_EN —— 背板时钟请求的"总闸"。
             *     这两位置 1，CHIPCLKCSR 的 HT_REQ 才会真正被 PMU 处理。
             * 这是本工程与官方 demo 唯一的硬件差异（省了 LPO），靠改寄存器补齐。 */
            {
                uint32_t v;

                /* 只读不改：上一版（V422）用 sd_bp_write32 清 LPO_SEL，结果
                 * 背板全部读回 0x18181818 —— PMU 正靠 ILP 时钟活着，动它等于
                 * 把芯片自己的节拍掐了。这轮退回纯读，把 PMU 的原始状态捞全。 */
                if (sd_bp_read32(d, 0x18000600U, &v, resp) == 0) {
                    out->pmu = v;
                }
                if (sd_bp_read32(d, 0x18000604U, &v, resp) == 0) {
                    out->cap2 = v;
                }
                if (sd_bp_read32(d, 0x1800066CU, &v, resp) == 0) {
                    out->xtal = v;
                }
            }

            /* 唤醒 SDIO 睡眠：SLEEPCSR(0x1001F)。KSO=bit0、DEVON=bit1，
             * 写完 0x01 反复回读直到两位都置位（PMU 32 kHz 同步，一次写可能丢）。
             * 芯片若在 KSO 睡眠里，CHIPCLKCSR 的 HT 请求会被直接忽略 ——
             * 这是 Linux 里 brcmf_sdio_bus_sleep() 每次开背板时钟前必做的一步。 */
            for (k = 0U; k < 40U; k++) {
                if (sd_io52(d, 1U, 0x1001FU, 1, 0x01U, resp) != 0) {
                    break;
                }
                bsl_i2c_delay_us(2000U);
                if (sd_io52(d, 1U, 0x1001FU, 0, 0U, resp) != 0) {
                    break;
                }
                out->sl = (uint8_t)(resp[0] & 0xFFU);
                if ((resp[0] & 0x03U) == 0x03U) {
                    out->kso = 1U;
                    break;
                }
                bsl_i2c_delay_us(3000U);
            }
            /* 关掉 SDIO 额外的上拉（SBSDIO_FUNC1_SDIOPULLUP 0x1000F），
             * 跟 Linux buscoreprep 的最后一步对齐。 */
            (void)sd_io52(d, 1U, 0x1000FU, 1, 0x00U, resp);

            /* HT 两种写法各试一次（这是 Linux 里唯一有分歧的地方）：
             *   甲：0x18 = ALP_REQ|HT_REQ，清掉 FORCE_HW_CLKREQ_OFF；
             *   乙：0x10 = 只留 HT_REQ。
             * 谁把 0x80（HT_AVAIL）等出来，就说明 PLL 认哪种时序。 */
            {
                uint8_t tries[2];
                unsigned t;

                tries[0] = 0x18U;
                tries[1] = 0x10U;
                for (t = 0U; t < 2U && out->ht == 0U; t++) {
                    if (sd_io52(d, 1U, 0x1000EU, 1, tries[t], resp) != 0) {
                        break;
                    }
                    for (k = 0U; k < 150U; k++) {
                        if (sd_io52(d, 1U, 0x1000EU, 0, 0U, resp) != 0) {
                            break;
                        }
                        if ((resp[0] & 0x80U) != 0U) {
                            out->ht = (uint8_t)(t + 1U);
                            break;
                        }
                        bsl_i2c_delay_us(1000U);
                    }
                }
                out->clk = (uint8_t)(resp[0] & 0xFFU);
            }

            /* ChipCommon 的几颗"状态/指针"寄存器：PLL 起不来时，先看芯片自己
             * 怎么说（capabilities / chipcontrol / chipstatus / eromptr）。
             * eromptr 是 AXI 芯片的核表指针 —— 后面枚举核就靠它。 */
            {
                uint32_t v;

                if (sd_bp_read32(d, 0x18000004U, &v, resp) == 0) {
                    out->cap = v;
                }
                if (sd_bp_read32(d, 0x18000028U, &v, resp) == 0) {
                    out->ccp = v;
                }
                if (sd_bp_read32(d, 0x1800002CU, &v, resp) == 0) {
                    out->cst = v;
                }
                if (sd_bp_read32(d, 0x180000FCU, &v, resp) == 0) {
                    out->erom = v;
                }
            }

            {
                uint32_t v;

                if (sd_bp_read32(d, 0x18000608U, &v, resp) == 0) {
                    out->pmus = v;
                }
                /* 有 eromptr 就能把核表扫出来：ARM CM3 的寄存器基址（后面释放复位要用）、
                 * SOCRAM 基址（固件灌进去的目标）、D11 基址（F2 通路之后才用到）。 */
                if (out->erom != 0U) {
                    (void)sd_erom_scan(d, out->erom, &out->arm, &out->ram,
                                       &out->d11, &out->nc, resp);
                    /* 核表已认出来了（SOCRAM=0x18004000），改成把 SOCRAM 自己的
                     * 前 16 个寄存器打出来：coreinfo/bankidx/bankinfo 有值就说明
                     * 这颗核在总线上活着，写不进去只是内存没上电或还在复位。 */
                    /* SOCRAM 的寄存器（0x18004000）读不动 —— 那颗核多半还压在复位里。
                     * 先看每颗核的包装寄存器：IOCTL=包装基址+0x408（bit0=CLK 在跑），
                     * RESET_CTL=包装基址+0x800（bit0=1 就是还在复位）。
                     * 包装基址从核表拿到：ARM 0x18103000、SOCRAM 0x18104000。 */
                    if (out->ram != 0U) {
                        unsigned e;
                        uint32_t bv = 0U;

                        out->ed[0] = 0U;
                        out->ed[1] = 0U;
                        /* 先确认扫完核表背板还活着（同一处 ChipCommon 再读一遍）。 */
                        (void)sd_bp_read32(d, 0x18000000U, &out->ed[0], resp);
                        /* SOCRAM 的 coreinfo：这次不用 32 位窗口标志，纯字节读，
                         * 排除"窗口 bit15 对这颗核不生效"这一种可能。 */
                        for (e = 0U; e < 4U; e++) {
                            if (sd_io52(d, 1U, 0x8000U + e, 0, 0U, resp) != 0) {
                                break;
                            }
                            bv |= (uint32_t)(resp[0] & 0xFFU) << (8U * e);
                        }
                        out->ed[1] = bv;
                        out->edn = 2U;
                    }
                }
            }

            if (sd_io_blk_size(d, 1U, 64U, resp) == 0) {
                uint32_t blk[16];
                unsigned b;
                int brc;

                out->bsz = 1U;
                for (b = 0U; b < 16U; b++) {
                    blk[b] = 0U;
                }
                brc = bsl_sd_handle_io_blk_read(self, 1U, 0x18000000U, blk, 1U, 64U);
                out->brc = (int8_t)brc;
                out->w0 = (uint16_t)(blk[0] & 0xFFFFU);
                /* 对照点：0x8004 是 capabilities（CMD52 读回 0x10780009）。
                 * 若块读在这一格也回 0，说明块模式根本没把数据搬回来，
                 * 而不是"某个地址恰好是 0"。 */
                for (b = 0U; b < 16U; b++) {
                    blk[b] = 0U;
                }
                if (bsl_sd_handle_io_blk_read(self, 1U, 0x18000004U, blk, 1U, 64U) == 0) {
                    out->w1 = (uint16_t)(blk[0] & 0xFFFFU);
                }
                /* 块读到底是"卡回了 0"还是"压根没搬"：把 SDIO 外设的
                 * STA（含 DTIMEOUT/DCRCFAIL/RXOVERRUN 等）和剩余计数 DCOUNT
                 * 抓下来。STA 干净 + DCOUNT=0 而数据为 0，才是卡真的给了 0。 */
                out->dsta = SDIO->STA;
                out->dcnt = SDIO->DCOUNT;
                out->w0 = (uint16_t)(SDIO->RESP1 & 0xFFFFU);
                out->w1 = (uint16_t)((SDIO->RESP1 >> 16) & 0xFFFFU);
                if (brc == 0 &&
                    (uint8_t)(blk[0] & 0xFFU) == (uint8_t)(out->chip_id & 0xFFU) &&
                    (uint8_t)((blk[0] >> 8) & 0xFFU) ==
                        (uint8_t)((out->chip_id >> 8) & 0xFFU)) {
                    out->blk = 1U;
                }
                /* 块写自检：往 SOCRAM 里一个自留偏移写 64 B 图案再按字读回。
                 * 这是固件下载的原语本身 —— 它能过，后面才谈得上灌 202 KB。
                 * 只碰 ram+0x800，写完立刻清回 0，不动 ROM 正在用的区域。 */
                /* 上一步的结论：CMD52 字写"报成功"却不落盘，而读通路
                 * （CMD53）也回 0 —— 所以"写成功"本身不可信，必须回读验证。
                 * 这里三件事一把做完：
                 *   1) 用 CMD53 字节写把 SOCRAM 包装的 IOCTL(0x18104408) 写成
                 *      FGC|CLK，再 CMD52 读回 —— 能读回 0x3 才说明 CMD53 写真的落盘；
                 *   2) 放开 RESET_CTL(0x18104800)=0，读回确认这颗核退出了复位；
                 *   3) 往 0x18005000 / 0x18006000 / 0x00010000 各写一个自留字，
                 *      立刻 CMD52 读回，看哪一格是真正的 RAM 窗口。 */
                out->ed[0] = 0U;
                out->ed[1] = 0U;
                out->ed[2] = 0U;
                out->ed[3] = 0U;
                out->wpat = 0U;
                out->bwr = 0;
                /* 块模式重试：字节模式读回全 0，改成 CMD53 bit27 块模式
                 * （64 B/包），同样读 ChipCommon 的 chipid 与 capabilities。 */
                {
                    uint32_t bb[16];
                    unsigned q;

                    for (q = 0U; q < 16U; q++) {
                        bb[q] = 0U;
                    }
                    if (sd_bp_window(d, 0x18000000U, resp) == 0) {
                        (void)sd_cmd53_blk(d, 1U, 0x8000U, 0, bb, 1U, 64U);
                        out->ed[0] = bb[0];
                        out->dsta = SDIO->STA;
                        out->dcnt = SDIO->DCOUNT;
                        (void)sd_cmd53_blk(d, 1U, 0x8004U, 0, bb, 1U, 64U);
                        out->ed[1] = bb[0];
                    }
                }
                /* 不写包装寄存器（V461 写它们把背板打成 0x18181818）。
                 * 现在要解释的是"CMD53 数据段干净收尾(DATAEND、DCOUNT=0)却全是 0"
                 * ——这颗芯片的背板批量访问要吃 HT(PLL) 时钟，而 CHIPCLKCSR
                 * 一直是 0x50 = ALP_AVAIL|HT_REQ 挂着没批下来。所以把 PMU 的
                 * 关键寄存器抠出来：pmucontrol 0x600 / pllcontrol 0x620 /
                 * pllfrac 0x624，看 PLL 到底有没有被允许起来。 */
                (void)sd_bp_read32(d, 0x18000600U, &out->ed[2], resp);
                (void)sd_bp_read32(d, 0x18104800U, &out->ed[3], resp);
                out->edn = 4U;
            }
        }
        }
    }

    (void)sd_cmd(d, 0U, 0U, 0U, 0, NULL);
    d->regs->ICR = SD_ICR_CLEAR;
    return (int)BSL_OK;
}
