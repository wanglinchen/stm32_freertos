/* 显示功能层：fml_lcd.c
 * 把 bsl_ltdc 的"时序配上没有、帧缓冲在哪、能不能填屏"摊成 /dev/lcd 下的节点。
 * 启动期只配控制器、不动背光：屏上出现什么由人显式敲节点决定，避免上电就亮一块
 * 还没清过的帧缓冲。
 */

#include "fml_lcd.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"

#include <stdint.h>

struct fml_lcd_dev {
    bsl_ltdc_handle_t bsl;
    uint8_t inited;
};

static struct fml_lcd_dev s_fml_lcd_dev = {
    0, 0U,
};

static const char *lcd_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_LCD_NODE:
        return "absent:no-dtb-node";
    case (int)BSL_ERR_LCD_PARAM:
        return "absent:params";
    case (int)BSL_ERR_LCD_PINS:
        return "absent:bad-pins";
    case (int)BSL_ERR_LCD_FB:
        return "absent:no-framebuffer";
    case (int)BSL_ERR_LCD_PLL:
        return "absent:pllsai";
    default:
        return "absent:io";
    }
}

static const char *lcd_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_LCD_NODE:
        return "no lcd node in dtb";
    case (int)BSL_ERR_LCD_PARAM:
        return "timing/pll params missing or out of range";
    case (int)BSL_ERR_LCD_PINS:
        return "rgb/ctrl/backlight pin group failed";
    case (int)BSL_ERR_LCD_FB:
        return "framebuffer not inside ready sdram";
    case (int)BSL_ERR_LCD_PLL:
        return "pllsai will not lock";
    default:
        return "init failed";
    }
}

static int fml_lcd_dev_init(fml_lcd_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_ltdc_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = bsl_ltdc_handle_init(self->bsl);
    self->inited = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    return rc;
}

/* 十进制追加：fml_vfs_util_u32 是从头覆写的，拼多段文本时不能用它。 */
static void lcd_append_dec(char *buf, unsigned cap, uint32_t value)
{
    char digits[10];
    unsigned n = 0U;
    char one[2];

    one[1] = '\0';
    if (value == 0U) {
        (void)fml_vfs_util_append(buf, cap, "0");
        return;
    }
    while (value != 0U && n < sizeof digits) {
        digits[n] = (char)('0' + (value % 10U));
        value /= 10U;
        n++;
    }
    while (n > 0U) {
        n--;
        one[0] = digits[n];
        (void)fml_vfs_util_append(buf, cap, one);
    }
}

static int lcd_append_hex(char *buf, unsigned cap, uint32_t value)
{
    static const char hex[] = "0123456789abcdef";
    char text[9];
    unsigned i;

    text[8] = '\0';
    for (i = 0U; i < 8U; i++) {
        text[7U - i] = hex[(value >> (i * 4U)) & 0xFU];
    }
    return fml_vfs_util_append(buf, cap, text);
}

/* 十六进制解析：只给颜色码用，容忍 "0x" 前缀，最多 4 位（RGB565）。 */
static int lcd_parse_u32_hex(const char *text, uint32_t *out)
{
    uint32_t value = 0U;
    unsigned digits = 0U;

    if (text == 0 || out == 0) {
        return -1;
    }
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
    }
    while (*text != '\0') {
        uint32_t digit;
        char c = *text;

        if (c >= '0' && c <= '9') {
            digit = (uint32_t)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (uint32_t)(c - 'a') + 10U;
        } else if (c >= 'A' && c <= 'F') {
            digit = (uint32_t)(c - 'A') + 10U;
        } else {
            return -1;
        }
        if (digits >= 4U) {
            return -1;
        }
        value = (value << 4U) | digit;
        digits++;
        text++;
    }
    if (digits == 0U) {
        return -1;
    }
    *out = value;
    return 0;
}

static int fml_lcd_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_lcd_handle_t self = (fml_lcd_handle_t)ctx;
    uint32_t regs[BSL_LTDC_REGS_COUNT];
    unsigned i;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }
    buf[0] = '\0';

    switch (arg) {
    case 0: /* state */
        if (fml_lcd_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, lcd_absent_reason((int)g_bsl_last_error));
        }
        return fml_vfs_util_text(buf, cap, "present");

    case 1: /* info */
        if (fml_lcd_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        lcd_append_dec(buf, cap, bsl_ltdc_handle_width(self->bsl));
        if (fml_vfs_util_append(buf, cap, "x") != 0) {
            return -1;
        }
        lcd_append_dec(buf, cap, bsl_ltdc_handle_height(self->bsl));
        if (fml_vfs_util_append(buf, cap, " rgb565 pclk=") != 0) {
            return -1;
        }
        lcd_append_dec(buf, cap, bsl_ltdc_handle_pclk_hz(self->bsl));
        if (fml_vfs_util_append(buf, cap, " bl=") != 0) {
            return -1;
        }
        lcd_append_dec(buf, cap, bsl_ltdc_handle_backlight(self->bsl));
        return 0;

    case 2: /* fb */
        if (fml_lcd_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (fml_vfs_util_append(buf, cap, "0x") != 0) {
            return -1;
        }
        if (lcd_append_hex(buf, cap, bsl_ltdc_handle_fb_addr(self->bsl)) != 0) {
            return -1;
        }
        if (fml_vfs_util_append(buf, cap, " bytes=") != 0) {
            return -1;
        }
        lcd_append_dec(buf, cap, bsl_ltdc_handle_fb_bytes(self->bsl));
        return 0;

    case 3: /* backlight */
        if (fml_lcd_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap, bsl_ltdc_handle_backlight(self->bsl));

    case 4: /* regs */
        if (fml_lcd_dev_init(self) != (int)BSL_OK ||
            bsl_ltdc_handle_regs(self->bsl, regs, BSL_LTDC_REGS_COUNT) != 0) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        for (i = 0U; i < BSL_LTDC_REGS_COUNT; i++) {
            if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                return -1;
            }
            if (lcd_append_hex(buf, cap, regs[i]) != 0) {
                return -1;
            }
        }
        return 0;

    default:
        return -1;
    }
}

static int fml_lcd_vfs_write(void *ctx, int arg, const char *value)
{
    fml_lcd_handle_t self = (fml_lcd_handle_t)ctx;
    uint32_t v = 0U;

    if (self == 0 || value == 0) {
        return -1;
    }
    /* color 节点收颜色码，写成十六进制最自然（0xf800 = 红）；其余节点走十进制。 */
    if (arg == 0) {
        if (lcd_parse_u32_hex(value, &v) != 0) {
            return -1;
        }
    } else if (fml_vfs_util_parse_u32(value, &v) != 0) {
        return -1;
    }
    if (fml_lcd_dev_init(self) != (int)BSL_OK) {
        return -1;
    }

    switch (arg) {
    case 0: /* color：整屏填 RGB565 */
        return (bsl_ltdc_handle_clear(self->bsl, (uint16_t)(v & 0xFFFFU)) == (int)BSL_OK)
                   ? 0
                   : -1;
    case 1: /* bars：彩条 */
        if (v != 1U) {
            return -1;
        }
        return (bsl_ltdc_handle_color_bars(self->bsl) == (int)BSL_OK) ? 0 : -1;
    case 2: /* backlight：0/1 */
        if (v > 1U) {
            return -1;
        }
        return (bsl_ltdc_handle_set_backlight(self->bsl, v) == (int)BSL_OK) ? 0 : -1;
    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_lcd_vfs_nodes[] = {
    {"/dev/lcd/state", "r", "present | absent:reason",
     fml_lcd_vfs_read, 0, &s_fml_lcd_dev, 0, 96},
    {"/dev/lcd/info", "r", "WxH rgb565 pclk=<hz> bl=<0|1>",
     fml_lcd_vfs_read, 0, &s_fml_lcd_dev, 1, 97},
    {"/dev/lcd/fb", "r", "framebuffer address (hex) and byte size",
     fml_lcd_vfs_read, 0, &s_fml_lcd_dev, 2, 98},
    {"/dev/lcd/backlight", "rw", "write 1/0 to switch panel backlight (PD7)",
     fml_lcd_vfs_read, fml_lcd_vfs_write, &s_fml_lcd_dev, 3, 99},
    {"/dev/lcd/regs", "r", "GCR SSCR BPCR AWCR TWCR L1CR PFCR CFBAR CFBLR CFBLNR",
     fml_lcd_vfs_read, 0, &s_fml_lcd_dev, 4, 100},
    {"/dev/lcd/color", "w", "write RGB565 (e.g. 0xf800) to fill whole screen",
     0, fml_lcd_vfs_write, &s_fml_lcd_dev, 0, 101},
    {"/dev/lcd/bars", "w", "write 1 to draw 8 color bars",
     0, fml_lcd_vfs_write, &s_fml_lcd_dev, 1, 102},
};

static void __attribute__((constructor)) fml_lcd_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_lcd_vfs_nodes) /
                               sizeof(s_fml_lcd_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_lcd_vfs_nodes[i]);
    }
}

static int fml_lcd_node_init(void *data)
{
    (void)data;
    (void)fml_lcd_selftest();
    return 0;
}

static fml_node_t s_fml_lcd_node = {
    "lcd",
    &s_fml_lcd_dev,
    fml_lcd_node_init,
    0,
};

static void __attribute__((constructor)) fml_lcd_register_node_ctor(void)
{
    fml_lcd_register_node();
}

fml_lcd_handle_t fml_lcd_open(void)
{
    const fml_node_t *node;

    fml_lcd_register_node();
    node = fml_core_find_node("lcd");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_lcd_handle_t)node->data;
}

void fml_lcd_register_node(void)
{
    (void)fml_core_register_node(&s_fml_lcd_node);
}

/* 启动期只报"控制器配上了、分辨率多少"，不点背光、不填彩条：
 * 屏在不在、色彩对不对，靠 /dev/lcd/bars + /dev/lcd/backlight 现场看。 */
int fml_lcd_selftest(void)
{
    fml_lcd_handle_t self = fml_lcd_open();
    char text[48];
    int rc = fml_lcd_dev_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, "lcd", lcd_err_text(rc));
        /* 屏没接、排线没插是硬件事实，不是本次启动的故障（同 sdram/usb）。 */
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    text[0] = '\0';
    (void)fml_vfs_util_append(text, sizeof text, "ltdc on, ");
    lcd_append_dec(text, sizeof text, bsl_ltdc_handle_width(self->bsl));
    (void)fml_vfs_util_append(text, sizeof text, "x");
    lcd_append_dec(text, sizeof text, bsl_ltdc_handle_height(self->bsl));
    (void)fml_vfs_util_append(text, sizeof text, " rgb565, pclk ");
    lcd_append_dec(text, sizeof text, bsl_ltdc_handle_pclk_hz(self->bsl));
    (void)fml_vfs_util_append(text, sizeof text, " Hz, bl off");
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, "lcd", text);
    return 1;
}
