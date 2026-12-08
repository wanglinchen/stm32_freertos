/* 板级显示控制器（LTDC）：bsl_ltdc.c
 * 目标板：野火 F429 挑战者 V2。屏接口走 U11（MS90C385B，RGB888→LVDS 纯并串），
 * 也就是"MCU 侧仍是并行 RGB 时序、屏侧是 LVDS 差分对"。所以软件只需要配 LTDC
 * 的并行侧；U11 没有任何寄存器，配不出错。
 *
 * 像素格式只落 RGB565：面板/转接板都是 5-6-5 的常用形态，24 根 RGB 线里真正
 * 带数据的是 R7-R3 / G7-G2 / B7-B3，低 3/2/3 位在 RGB565 下由 LTDC 驱动为 0。
 * 帧缓冲放在 SDRAM（0xD0000000 起），32 MB 里划一块出来即可；LTDC 是 AHB 主
 * 设备、按行读帧缓冲，800×480×2 B×60 Hz 约 46 MB/s，FMC 完全带得动。
 *
 * 上线顺序有一条硬约束：**帧缓冲所在的内存必须先能用**。SDRAM 不通时打开
 * LTDC 扫描，就是让 AHB 主设备去读一段没人应答的窗口 —— 总线挂死、整片停住，
 * 和 sdram 驱动注释里说的"访存挂死"是同一类故障。所以 init 里先查 SDRAM 容量，
 * 帧缓冲不在有效窗口内就拒绝启动 LTDC。
 */

#include "bsl_ltdc.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "bsl_sdram.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define LCD_NODE_COMPATIBLE "brd,ltdc-rgb"
#define LCD_NODE_PIN_MAX 15U
#define LCD_PLL_GUARD 100000U /* PLLSAI 锁定等待上限，纯防"时钟起不来时死等" */

/* 上电演示开关：默认关。打开后 init 末尾直接画彩条 + 开背光，用来在没有串口
 * 的情况下用眼睛判断"屏接上了、时序对不对"；排查版本才开，量产版靠 /dev/lcd 节点。 */
#ifndef BSL_LTDC_BOOT_DEMO
#define BSL_LTDC_BOOT_DEMO 1
#endif

/* 24 根 RGB + 4 根控制 = 28 个脚 × 3 格；引脚组分开声明，所以每组都在这个池里复用。 */
static uint32_t s_lcd_cells[24];

struct bsl_ltdc_dev {
    volatile uint16_t *fb; /* 帧缓冲（RGB565，2 B/像素） */
    uint32_t fb_addr;
    uint32_t fb_bytes;
    uint32_t width;
    uint32_t height;
    uint32_t hsw;
    uint32_t hbp;
    uint32_t hfp;
    uint32_t vsw;
    uint32_t vbp;
    uint32_t vfp;
    uint32_t pclk_hz;
    uint8_t bl_level;
    uint8_t index;
    uint8_t ready;
    uint8_t present;
    GPIO_TypeDef *bl_port;
    uint16_t bl_pin;
};

static struct bsl_ltdc_dev s_lcd_devs[BSL_LTDC_MAX_INSTANCES];

static int lcd_prop_u32(bsl_fdt_node_t node, const char *name, uint32_t *out)
{
    return bsl_fdt_prop_u32(node, name, out);
}

/* DTS 的 status 只有 "okay" 才算在位；"disabled" 或不写都按"没写=在位"处理。 */
static int lcd_status_okay(bsl_fdt_node_t node)
{
    const char *st = bsl_fdt_prop_string(node, "status");
    static const char okay[] = "okay";
    unsigned i = 0U;

    if (st == NULL) {
        return 1;
    }
    while (okay[i] != '\0' && st[i] == okay[i]) {
        i++;
    }
    return (okay[i] == '\0' && st[i] == '\0') ? 1 : 0;
}

/* 一组 gpios 每 3 格是 <&port pin flags>，只取 port 与 pin。 */
static bsl_err_t lcd_config_group(bsl_fdt_node_t node, const char *prop,
                                  unsigned min_pins, uint32_t alternate)
{
    unsigned cells;
    unsigned n;
    unsigned i;

    cells = bsl_fdt_prop_cells(node, prop, s_lcd_cells,
                               (unsigned)(sizeof s_lcd_cells / sizeof s_lcd_cells[0]));
    n = cells / 3U;
    if (n < min_pins) {
        g_bsl_last_error = BSL_ERR_LCD_PINS;
        return BSL_ERR_LCD_PINS;
    }
    for (i = 0U; i < n; i++) {
        bsl_fdt_node_t port_node;
        uint32_t base = 0U;
        GPIO_TypeDef *port;
        uint32_t pin_no = s_lcd_cells[i * 3U + 1U];

        port_node = bsl_fdt_by_phandle(s_lcd_cells[i * 3U]);
        if (port_node == NULL || lcd_prop_u32(port_node, "reg", &base) == 0 ||
            pin_no > 15U) {
            g_bsl_last_error = BSL_ERR_LCD_PINS;
            return BSL_ERR_LCD_PINS;
        }
        port = bsl_gpio_port_from_base(base);
        if (port == NULL) {
            g_bsl_last_error = BSL_ERR_LCD_PINS;
            return BSL_ERR_LCD_PINS;
        }
        bsl_gpio_clock_enable(port);
        bsl_gpio_alternate(port, (uint16_t)(1U << pin_no), alternate, GPIO_NOPULL,
                           GPIO_SPEED_FREQ_VERY_HIGH);
        /* 与 SDRAM 同一处踩过的坑：MODER 配成复用、AFR 数字段可能是 0（=AF0），
         * 那样引脚不出信号。这里复用完就地补写 AFR 并读回核对。 */
        {
            uint32_t afr_idx = pin_no >> 3U;
            uint32_t sh = (pin_no & 7U) * 4U;
            uint32_t af = port->AFR[afr_idx];

            af = (af & ~(0xFUL << sh)) | (alternate << sh);
            port->AFR[afr_idx] = af;
            if (((port->AFR[afr_idx] >> sh) & 0xFUL) != alternate) {
                g_bsl_last_error = BSL_ERR_LCD_PINS;
                return BSL_ERR_LCD_PINS;
            }
        }
    }
    return BSL_OK;
}

/* PLLSAI：系统的 168 MHz 主 PLL 不动，另开一条只给 LTDC 的 VCO。
 * 像素时钟 = PLLSAI_VCO / (R × DIVR)，其中 DIVR 只有 2/4/8/16 四档。 */
static bsl_err_t lcd_pllsai_setup(uint32_t pll_in, uint32_t n, uint32_t r,
                                 uint32_t div, uint32_t *pclk_out)
{
    uint32_t guard = LCD_PLL_GUARD;
    uint32_t div_code;

    if (pll_in == 0U || n < 50U || n > 432U || r < 2U || r > 7U) {
        g_bsl_last_error = BSL_ERR_LCD_PARAM;
        return BSL_ERR_LCD_PARAM;
    }
    switch (div) {
    case 2U:
        div_code = 0U;
        break;
    case 4U:
        div_code = 1U;
        break;
    case 8U:
        div_code = 2U;
        break;
    case 16U:
        div_code = 3U;
        break;
    default:
        g_bsl_last_error = BSL_ERR_LCD_PARAM;
        return BSL_ERR_LCD_PARAM;
    }

    RCC->CR &= ~RCC_CR_PLLSAION;
    while (guard != 0U && (RCC->CR & RCC_CR_PLLSAIRDY) != 0U) {
        guard--;
    }
    if (guard == 0U) {
        g_bsl_last_error = BSL_ERR_LCD_PLL;
        return BSL_ERR_LCD_PLL;
    }

    /* Q 段给 SAI 用，这里不改它（保持 HAL 初始化后的 7），只写 N/R。 */
    RCC->PLLSAICFGR = (n << RCC_PLLSAICFGR_PLLSAIN_Pos) |
                      (r << RCC_PLLSAICFGR_PLLSAIR_Pos);
    RCC->DCKCFGR = (RCC->DCKCFGR & ~RCC_DCKCFGR_PLLSAIDIVR) |
                   (div_code << RCC_DCKCFGR_PLLSAIDIVR_Pos);

    RCC->CR |= RCC_CR_PLLSAION;
    guard = LCD_PLL_GUARD;
    while (guard != 0U && (RCC->CR & RCC_CR_PLLSAIRDY) == 0U) {
        guard--;
    }
    if (guard == 0U) {
        g_bsl_last_error = BSL_ERR_LCD_PLL;
        return BSL_ERR_LCD_PLL;
    }

    /* VCO = pll_in × N，LTDC 时钟 = VCO / (R × DIVR) */
    *pclk_out = (pll_in * n) / (r * div);
    return BSL_OK;
}

static void lcd_program_timing(struct bsl_ltdc_dev *d, uint32_t gcr_extra)
{
    LTDC_TypeDef *l = LTDC;
    LTDC_Layer_TypeDef *lay = LTDC_Layer1;
    uint32_t hstart = d->hsw + d->hbp;
    uint32_t vstart = d->vsw + d->vbp;
    uint32_t hstop = hstart + d->width - 1U;
    uint32_t vstop = vstart + d->height - 1U;
    uint32_t total_w = d->hsw + d->hbp + d->width + d->hfp - 1U;
    uint32_t total_h = d->vsw + d->vbp + d->height + d->vfp - 1U;
    uint32_t pitch = d->width * 2U;

    l->GCR = 0U; /* 先关，配置期间不让扫描器读半套寄存器 */
    l->SSCR = ((d->hsw - 1U) << 16U) | (d->vsw - 1U);
    l->BPCR = ((hstart - 1U) << 16U) | (vstart - 1U);
    l->AWCR = ((hstop & 0xFFFFU) << 16U) | (vstop & 0xFFFFU);
    l->TWCR = ((total_w & 0xFFFFU) << 16U) | (total_h & 0xFFFFU);
    l->LIPCR = 0U;

    lay->CR = 0U;
    lay->WHPCR = ((hstop & 0xFFFFU) << 16U) | (hstart & 0xFFFFU);
    lay->WVPCR = ((vstop & 0xFFFFU) << 16U) | (vstart & 0xFFFFU);
    lay->PFCR = BSL_LTDC_FMT_RGB565;
    lay->CACR = 0U;
    lay->DCCR = 0U;
    lay->BFCR = 0x00000607U; /* 不混色：BF1=BF2=1，纯拷贝帧缓冲 */
    lay->CFBAR = d->fb_addr;
    lay->CFBLR = (pitch & 0x1FFFU) | ((pitch & 0x1FFFU) << 16U);
    lay->CFBLNR = d->height;
    lay->CR = LTDC_LxCR_LEN;

    /* GCR 最后写：极性位 + 使能。极性由屏手册决定，DTB 里给 0/1。 */
    l->GCR = gcr_extra | LTDC_GCR_LTDCEN;
    l->SRCR = LTDC_SRCR_VBR; /* 立即重装影子寄存器 */
}

static int lcd_fill(struct bsl_ltdc_dev *d, uint16_t rgb565)
{
    uint32_t i;
    uint32_t n = d->width * d->height;

    if (d->ready == 0U || d->fb == NULL) {
        return (int)BSL_ERR_LCD_NOT_READY;
    }
    for (i = 0U; i < n; i++) {
        d->fb[i] = rgb565;
    }
    return (int)BSL_OK;
}

bsl_ltdc_handle_t bsl_ltdc_open(unsigned index)
{
    if (index >= BSL_LTDC_MAX_INSTANCES) {
        return NULL;
    }
    return &s_lcd_devs[index];
}

int bsl_ltdc_handle_init(bsl_ltdc_handle_t self)
{
    bsl_fdt_node_t node;
    bsl_sdram_handle_t sdram;
    uint32_t pll_in = 0U;
    uint32_t n = 0U;
    uint32_t r = 0U;
    uint32_t div = 0U;
    uint32_t gcr_extra = 0U;
    uint32_t bl_base = 0U;
    uint32_t bl_pin = 0U;
    bsl_fdt_node_t bl_node;
    int rc;

    if (self == NULL) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->ready != 0U) {
        return (int)BSL_OK;
    }

    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return rc;
    }
    node = bsl_fdt_find(LCD_NODE_COMPATIBLE, (unsigned)self->index);
    if (node == NULL || lcd_status_okay(node) == 0) {
        g_bsl_last_error = BSL_ERR_LCD_NODE;
        return (int)BSL_ERR_LCD_NODE;
    }

    if (lcd_prop_u32(node, "width", &self->width) == 0 ||
        lcd_prop_u32(node, "height", &self->height) == 0 ||
        lcd_prop_u32(node, "hsw", &self->hsw) == 0 ||
        lcd_prop_u32(node, "hbp", &self->hbp) == 0 ||
        lcd_prop_u32(node, "hfp", &self->hfp) == 0 ||
        lcd_prop_u32(node, "vsw", &self->vsw) == 0 ||
        lcd_prop_u32(node, "vbp", &self->vbp) == 0 ||
        lcd_prop_u32(node, "vfp", &self->vfp) == 0 ||
        lcd_prop_u32(node, "pll-in-hz", &pll_in) == 0 ||
        lcd_prop_u32(node, "pllsai-n", &n) == 0 ||
        lcd_prop_u32(node, "pllsai-r", &r) == 0 ||
        lcd_prop_u32(node, "pllsai-divr", &div) == 0 ||
        lcd_prop_u32(node, "fb-addr", &self->fb_addr) == 0) {
        g_bsl_last_error = BSL_ERR_LCD_PARAM;
        return (int)BSL_ERR_LCD_PARAM;
    }
    /* 分辨率/前沿必须非零：任何一个为 0 都会算出非法寄存器值，屏上直接不刷新。 */
    if (self->width < 16U || self->width > 1024U || self->height < 16U ||
        self->height > 1024U || self->hsw == 0U || self->hbp == 0U ||
        self->hfp == 0U || self->vsw == 0U || self->vbp == 0U || self->vfp == 0U) {
        g_bsl_last_error = BSL_ERR_LCD_PARAM;
        return (int)BSL_ERR_LCD_PARAM;
    }
    self->fb_bytes = self->width * self->height * 2U;

    /* 1) 帧缓冲必须有真内存兜底，顺序不能和引脚配置调换。 */
    sdram = bsl_sdram_open(0U);
    if (sdram == NULL || bsl_sdram_handle_init(sdram) != BSL_OK) {
        g_bsl_last_error = BSL_ERR_LCD_FB;
        return (int)BSL_ERR_LCD_FB;
    }
    {
        uint32_t cap = bsl_sdram_handle_size(sdram);

        if (cap == 0U || self->fb_addr < 0xD0000000U ||
            (self->fb_addr - 0xD0000000U) + self->fb_bytes > cap) {
            g_bsl_last_error = BSL_ERR_LCD_FB;
            return (int)BSL_ERR_LCD_FB;
        }
    }
    self->fb = (volatile uint16_t *)self->fb_addr;

    /* 2) 引脚：RGB 与 4 根控制脚全走 AF14，背光单独一路普通 GPIO。 */
    if (lcd_config_group(node, "r-gpios", 8U, GPIO_AF14_LTDC) != BSL_OK ||
        lcd_config_group(node, "g-gpios", 8U, GPIO_AF14_LTDC) != BSL_OK ||
        /* B 组只要 7 根：B2 是 PD6，那根脚同时是 USART2_RX（RS-485 收），
         * 而 RGB565 用不到 B2（蓝只用 B7-B3）。少配一根就少拆一路串口。 */
        lcd_config_group(node, "b-gpios", 7U, GPIO_AF14_LTDC) != BSL_OK ||
        lcd_config_group(node, "hsync-gpios", 1U, GPIO_AF14_LTDC) != BSL_OK ||
        lcd_config_group(node, "vsync-gpios", 1U, GPIO_AF14_LTDC) != BSL_OK ||
        lcd_config_group(node, "de-gpios", 1U, GPIO_AF14_LTDC) != BSL_OK ||
        lcd_config_group(node, "clk-gpios", 1U, GPIO_AF14_LTDC) != BSL_OK) {
        return (int)g_bsl_last_error;
    }

    if (bsl_fdt_prop_cells(node, "backlight-gpios", s_lcd_cells, 3U) < 3U) {
        g_bsl_last_error = BSL_ERR_LCD_PINS;
        return (int)BSL_ERR_LCD_PINS;
    }
    bl_node = bsl_fdt_by_phandle(s_lcd_cells[0]);
    bl_pin = s_lcd_cells[1];
    if (bl_node == NULL || lcd_prop_u32(bl_node, "reg", &bl_base) == 0 || bl_pin > 15U) {
        g_bsl_last_error = BSL_ERR_LCD_PINS;
        return (int)BSL_ERR_LCD_PINS;
    }
    self->bl_port = bsl_gpio_port_from_base(bl_base);
    if (self->bl_port == NULL) {
        g_bsl_last_error = BSL_ERR_LCD_PINS;
        return (int)BSL_ERR_LCD_PINS;
    }
    self->bl_pin = (uint16_t)(1U << bl_pin);
    bsl_gpio_clock_enable(self->bl_port);
    bsl_gpio_output(self->bl_port, self->bl_pin, GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
    self->bl_level = 0U;
    HAL_GPIO_WritePin(self->bl_port, self->bl_pin, GPIO_PIN_RESET);

    /* 3) 像素时钟。 */
    if (lcd_pllsai_setup(pll_in, n, r, div, &self->pclk_hz) != BSL_OK) {
        return (int)g_bsl_last_error;
    }

    /* 4) 控制器时钟与寄存器。 */
    __HAL_RCC_LTDC_CLK_ENABLE();
    gcr_extra = 0U;
    if (bsl_fdt_prop_flag(node, "pclk-invert") != 0) {
        gcr_extra |= LTDC_GCR_PCPOL;
    }
    if (bsl_fdt_prop_flag(node, "de-invert") != 0) {
        gcr_extra |= LTDC_GCR_DEPOL;
    }
    if (bsl_fdt_prop_flag(node, "vsync-invert") != 0) {
        gcr_extra |= LTDC_GCR_VSPOL;
    }
    if (bsl_fdt_prop_flag(node, "hsync-invert") != 0) {
        gcr_extra |= LTDC_GCR_HSPOL;
    }
    lcd_program_timing(self, gcr_extra);

    /* 5) 帧缓冲先清成黑：屏一上电背光打开时不能是随机噪声。
     *    注意 ready 必须在 lcd_fill 之前置位：lcd_fill 内部有 ready==0 守卫，
     *    先清屏后置 ready 会让清屏静默失效，屏上留的是上电随机内容。 */
    self->present = 1U;
    self->ready = 1U;
    (void)lcd_fill(self, 0x0000U);

#if BSL_LTDC_BOOT_DEMO
    /* 上电演示：画 8 条竖彩条。新屏第一次上电、手上没有串口时靠它肉眼确认时序与
     * 颜色顺序；默认关，量产版用 /dev/lcd/bars 节点触发。 */
    (void)bsl_ltdc_handle_color_bars(self);
#endif
    /* 背光在清屏之后再开：先让屏上是干净的黑，再点亮，避免上电看到随机噪声。
     * 之后由 /dev/lcd/backlight 决定亮度/开关。 */
    (void)bsl_ltdc_handle_set_backlight(self, 1U);
    return (int)BSL_OK;
}

uint32_t bsl_ltdc_handle_width(bsl_ltdc_handle_t self)
{
    return (self == NULL) ? 0U : self->width;
}

uint32_t bsl_ltdc_handle_height(bsl_ltdc_handle_t self)
{
    return (self == NULL) ? 0U : self->height;
}

uint32_t bsl_ltdc_handle_pclk_hz(bsl_ltdc_handle_t self)
{
    return (self == NULL) ? 0U : self->pclk_hz;
}

uint32_t bsl_ltdc_handle_fb_addr(bsl_ltdc_handle_t self)
{
    return (self == NULL) ? 0U : self->fb_addr;
}

uint32_t bsl_ltdc_handle_fb_bytes(bsl_ltdc_handle_t self)
{
    return (self == NULL) ? 0U : self->fb_bytes;
}

int bsl_ltdc_handle_clear(bsl_ltdc_handle_t self, uint16_t rgb565)
{
    return lcd_fill(self, rgb565);
}

/* 8 条竖色彩条：白 黄 青 绿 品 红 蓝 黑。用来一眼判断"时序对不对、通道有没有串位"。 */
int bsl_ltdc_handle_color_bars(bsl_ltdc_handle_t self)
{
    static const uint16_t bars[8] = {
        0xFFFFU, 0xFFE0U, 0x07FFU, 0x07E0U, 0xF81FU, 0xF800U, 0x001FU, 0x0000U,
    };
    uint32_t x;
    uint32_t y;
    uint32_t bar_w;

    if (self == NULL || self->ready == 0U || self->fb == NULL) {
        return (int)BSL_ERR_LCD_NOT_READY;
    }
    bar_w = self->width / 8U;
    if (bar_w == 0U) {
        return (int)BSL_ERR_INVAL;
    }
    for (y = 0U; y < self->height; y++) {
        uint32_t row = y * self->width;

        for (x = 0U; x < self->width; x++) {
            uint32_t idx = x / bar_w;

            if (idx > 7U) {
                idx = 7U;
            }
            self->fb[row + x] = bars[idx];
        }
    }
    return (int)BSL_OK;
}

int bsl_ltdc_handle_set_backlight(bsl_ltdc_handle_t self, uint32_t on)
{
    if (self == NULL || self->bl_port == NULL) {
        return (int)BSL_ERR_INVAL;
    }
    self->bl_level = (uint8_t)((on != 0U) ? 1U : 0U);
    HAL_GPIO_WritePin(self->bl_port, self->bl_pin,
                      (on != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    return (int)BSL_OK;
}

uint32_t bsl_ltdc_handle_backlight(bsl_ltdc_handle_t self)
{
    return (self == NULL) ? 0U : (uint32_t)self->bl_level;
}

int bsl_ltdc_handle_regs(bsl_ltdc_handle_t self, uint32_t *out, unsigned count)
{
    if (self == NULL || out == NULL || count < BSL_LTDC_REGS_COUNT ||
        self->ready == 0U) {
        return (int)BSL_ERR_LCD_NOT_READY;
    }
    out[0] = LTDC->GCR;
    out[1] = LTDC->SSCR;
    out[2] = LTDC->BPCR;
    out[3] = LTDC->AWCR;
    out[4] = LTDC->TWCR;
    out[5] = LTDC_Layer1->CR;
    out[6] = LTDC_Layer1->PFCR;
    out[7] = LTDC_Layer1->CFBAR;
    out[8] = LTDC_Layer1->CFBLR;
    out[9] = LTDC_Layer1->CFBLNR;
    return (int)BSL_OK;
}


