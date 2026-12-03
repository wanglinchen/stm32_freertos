/* 功能层 LED 控制：fml_led.c
 * 颜色/亮度映射、呼吸/渐变效果都在本层；引脚、极性、端口、TIM5 都在 bsl_led.c。
 *
 * 句柄链：
 *   apl_led -> fml_led_handle_t（本文件静态 dev）
 *          -> bsl_led_handle_t（init 时缓存，后续直接复用）
 *          -> bsl_led.c 的私有 TIM5 状态
 *
 * 效果函数只接受 delay 回调，不直接依赖 osl_thread_delay_ms；任务节拍由 apl 注入。
 */

#include "fml_core.h"
#include "fml_led.h"
#include "fml_vfs.h"

#include "bsl_led.h"

#include "fml_vfs_util.h"

#define FML_LED_LEVEL_MAX 100U
#define FML_LED_BREATH_STEP 5U
#define FML_LED_BREATH_DELAY_MS 20U
#define FML_LED_GRADIENT_STEPS 20U
#define FML_LED_GRADIENT_DELAY_MS 30U

typedef struct {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} fml_led_level_t;

/* 颜色枚举 -> 三通道亮度；bsl 只接收通道级数值，不再解释颜色名。 */
static const fml_led_level_t s_fml_led_colors[FML_LED_WHITE + 1U] = {
    {0U, 0U, 0U},       /* FML_LED_OFF */
    {100U, 0U, 0U},     /* FML_LED_RED */
    {0U, 100U, 0U},     /* FML_LED_GREEN */
    {100U, 100U, 0U},   /* FML_LED_YELLOW */
    {0U, 0U, 100U},     /* FML_LED_BLUE */
    {100U, 0U, 100U},   /* FML_LED_MAGENTA */
    {0U, 100U, 100U},   /* FML_LED_CYAN */
    {100U, 100U, 100U}, /* FML_LED_WHITE */
};

struct fml_led_dev {
    bsl_led_handle_t bsl;
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t manual;
};

static int fml_led_dev_init(fml_led_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_led_open();
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return (int)bsl_led_handle_init(self->bsl);
}

static int fml_led_dev_set(fml_led_handle_t self, fml_led_color_t color)
{
    const fml_led_level_t *level;
    int rc;

    if (self == 0 || self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if ((unsigned)color > (unsigned)FML_LED_WHITE) {
        return (int)BSL_ERR_INVAL;
    }
    level = &s_fml_led_colors[(unsigned)color];
    rc = (int)bsl_led_handle_set_level(
        self->bsl, level->red, level->green, level->blue);
    if (rc == 0) {
        self->red = level->red;
        self->green = level->green;
        self->blue = level->blue;
    }
    return rc;
}

static int fml_led_dev_set_level(fml_led_handle_t self,
                                 uint8_t red, uint8_t green, uint8_t blue)
{
    int rc;

    if (self == 0 || self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_led_handle_set_level(self->bsl, red, green, blue);
    if (rc == 0) {
        self->red = red;
        self->green = green;
        self->blue = blue;
    }
    return rc;
}

/* 动画专用写入口：手动接管期间不覆盖 shell 写入的亮度。 */
static int fml_led_effect_level(fml_led_handle_t self,
                                uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->manual != 0U) {
        return 0;
    }
    return fml_led_dev_set_level(self, red, green, blue);
}

static struct fml_led_dev s_fml_led_dev = {
    0,
    0U,
    0U,
    0U,
    0U,
};

static fml_node_t s_fml_led_node = {
    "led",
    &s_fml_led_dev,
    0,
};

static void __attribute__((constructor)) fml_led_register_node_ctor(void)
{
    fml_led_register_node();
}

fml_led_handle_t fml_led_open(void)
{
    const fml_node_t *node;

    fml_led_register_node();
    node = fml_core_find_node("led");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_led_handle_t)node->data;
}

int fml_led_handle_init(fml_led_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_led_dev_init(self);
}

int fml_led_handle_set(fml_led_handle_t self, fml_led_color_t color)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    self->manual = 0U;
    return fml_led_dev_set(self, color);
}

int fml_led_handle_set_level(fml_led_handle_t self,
                             uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    self->manual = 0U;
    return fml_led_dev_set_level(self, red, green, blue);
}

int fml_led_handle_set_manual_level(fml_led_handle_t self,
                                    uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    self->manual = 1U;
    return fml_led_dev_set_level(self, red, green, blue);
}

int fml_led_handle_get_level(fml_led_handle_t self,
                             uint8_t *red, uint8_t *green, uint8_t *blue)
{
    if (self == 0 || red == 0 || green == 0 || blue == 0) {
        return (int)BSL_ERR_INVAL;
    }
    *red = self->red;
    *green = self->green;
    *blue = self->blue;
    return 0;
}

int fml_led_handle_manual_active(fml_led_handle_t self)
{
    if (self == 0) {
        return 0;
    }
    return (self->manual != 0U) ? 1 : 0;
}

int fml_led_handle_release_manual(fml_led_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    self->manual = 0U;
    return 0;
}

int fml_led_init(void)
{
    return fml_led_handle_init(fml_led_open());
}

int fml_led_set(fml_led_color_t color)
{
    return fml_led_handle_set(fml_led_open(), color);
}

int fml_led_set_level(uint8_t red, uint8_t green, uint8_t blue)
{
    return fml_led_handle_set_level(fml_led_open(), red, green, blue);
}

/* 单色呼吸：0 -> 100% -> 0，只点亮一个通道。 */
void fml_led_handle_breathe(fml_led_handle_t self, unsigned channel,
                            fml_led_delay_fn delay)
{
    uint8_t level;
    fml_led_level_t color;

    if (self == 0 || delay == 0 || channel > 2U) {
        return;
    }

    for (level = 0U; level <= FML_LED_LEVEL_MAX; level += FML_LED_BREATH_STEP) {
        color.red = (channel == 0U) ? level : 0U;
        color.green = (channel == 1U) ? level : 0U;
        color.blue = (channel == 2U) ? level : 0U;
        (void)fml_led_effect_level(
            self, color.red, color.green, color.blue);
        delay(FML_LED_BREATH_DELAY_MS);
    }
    for (level = FML_LED_LEVEL_MAX; level > 0U; level -= FML_LED_BREATH_STEP) {
        uint8_t fade = (uint8_t)(level - FML_LED_BREATH_STEP);

        color.red = (channel == 0U) ? fade : 0U;
        color.green = (channel == 1U) ? fade : 0U;
        color.blue = (channel == 2U) ? fade : 0U;
        (void)fml_led_effect_level(
            self, color.red, color.green, color.blue);
        delay(FML_LED_BREATH_DELAY_MS);
    }
}

/* 彩灯渐变：红 -> 黄 -> 绿 -> 青 -> 蓝 -> 品红 -> 红，整数线性插值。 */
void fml_led_handle_gradient(fml_led_handle_t self, fml_led_delay_fn delay)
{
    static const fml_led_level_t anchors[] = {
        {100U, 0U, 0U},
        {100U, 100U, 0U},
        {0U, 100U, 0U},
        {0U, 100U, 100U},
        {0U, 0U, 100U},
        {100U, 0U, 100U},
        {100U, 0U, 0U},
    };
    unsigned i;
    unsigned step;

    if (self == 0 || delay == 0) {
        return;
    }

    for (i = 0U; i + 1U < (sizeof(anchors) / sizeof(anchors[0])); i++) {
        const fml_led_level_t *from = &anchors[i];
        const fml_led_level_t *to = &anchors[i + 1U];

        for (step = 0U; step <= FML_LED_GRADIENT_STEPS; step++) {
            int16_t t = (int16_t)step;
            fml_led_level_t color;

            color.red = (uint8_t)((int16_t)from->red
                + (((int16_t)to->red - (int16_t)from->red) * t)
                    / (int16_t)FML_LED_GRADIENT_STEPS);
            color.green = (uint8_t)((int16_t)from->green
                + (((int16_t)to->green - (int16_t)from->green) * t)
                    / (int16_t)FML_LED_GRADIENT_STEPS);
            color.blue = (uint8_t)((int16_t)from->blue
                + (((int16_t)to->blue - (int16_t)from->blue) * t)
                    / (int16_t)FML_LED_GRADIENT_STEPS);
            (void)fml_led_effect_level(
                self, color.red, color.green, color.blue);
            delay(FML_LED_GRADIENT_DELAY_MS);
        }
    }
}

/* 上电表演：红呼吸 -> 绿呼吸 -> 蓝呼吸 -> 彩灯渐变，循环。 */
void fml_led_handle_play(fml_led_handle_t self, fml_led_delay_fn delay)
{
    for (;;) {
        if (fml_led_handle_manual_active(self) != 0) {
            delay(FML_LED_BREATH_DELAY_MS);
            continue;
        }
        fml_led_handle_breathe(self, 0U, delay);
        fml_led_handle_breathe(self, 1U, delay);
        fml_led_handle_breathe(self, 2U, delay);
        fml_led_handle_gradient(self, delay);
    }
}

void fml_led_register_node(void)
{
    (void)fml_core_register_node(&s_fml_led_node);
}

/* ---- /dev/led VFS 节点：由 LED 模块自己创建并注册 ---- */

static int fml_led_vfs_read_mode(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_led_handle_t self = (fml_led_handle_t)ctx;

    (void)arg;
    if (self == 0) {
        return -1;
    }
    return fml_vfs_util_text(buf,
                             cap,
                             (fml_led_handle_manual_active(self) != 0) ?
                                 "manual" : "auto");
}

/* 手动接管：保持当前亮度，只把后续动画写入旁路掉。 */
static int fml_led_manual_acquire(fml_led_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    self->manual = 1U;
    return 0;
}

static int fml_led_vfs_write_mode(void *ctx, int arg, const char *value)
{
    fml_led_handle_t self = (fml_led_handle_t)ctx;

    (void)arg;
    if (self == 0) {
        return -1;
    }
    if (fml_vfs_util_eq(value, "auto") != 0) {
        return fml_led_handle_release_manual(self);
    }
    if (fml_vfs_util_eq(value, "manual") != 0) {
        return fml_led_manual_acquire(self);
    }
    return -1;
}

static int fml_led_vfs_read_channel(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_led_handle_t self = (fml_led_handle_t)ctx;
    uint8_t red = 0U;
    uint8_t green = 0U;
    uint8_t blue = 0U;
    uint8_t level;

    if (self == 0 || arg < 0 || arg > 2) {
        return -1;
    }
    if (fml_led_handle_get_level(self, &red, &green, &blue) != 0) {
        return -1;
    }
    if (arg == 0) {
        level = red;
    } else if (arg == 1) {
        level = green;
    } else {
        level = blue;
    }
    return fml_vfs_util_u32(buf, cap, (uint32_t)level);
}

static int fml_led_vfs_write_channel(void *ctx, int arg, const char *value)
{
    fml_led_handle_t self = (fml_led_handle_t)ctx;
    uint32_t parsed;
    uint8_t red = 0U;
    uint8_t green = 0U;
    uint8_t blue = 0U;

    if (self == 0 || arg < 0 || arg > 2) {
        return -1;
    }
    if (fml_vfs_util_parse_u32(value, &parsed) != 0 ||
        parsed > FML_LED_LEVEL_MAX) {
        return -1;
    }
    if (fml_led_handle_get_level(self, &red, &green, &blue) != 0) {
        return -1;
    }
    if (arg == 0) {
        red = (uint8_t)parsed;
    } else if (arg == 1) {
        green = (uint8_t)parsed;
    } else {
        blue = (uint8_t)parsed;
    }
    return fml_led_handle_set_manual_level(self, red, green, blue);
}

static const fml_vfs_node_t s_fml_led_vfs_nodes[] = {
    {"/dev/led", "rw", "LED mode: auto|manual",
     fml_led_vfs_read_mode, fml_led_vfs_write_mode,
     &s_fml_led_dev, 0, 0},
    {"/dev/led/r", "rw", "LED red 0..100",
     fml_led_vfs_read_channel, fml_led_vfs_write_channel,
     &s_fml_led_dev, 0, 1},
    {"/dev/led/g", "rw", "LED green 0..100",
     fml_led_vfs_read_channel, fml_led_vfs_write_channel,
     &s_fml_led_dev, 1, 2},
    {"/dev/led/b", "rw", "LED blue 0..100",
     fml_led_vfs_read_channel, fml_led_vfs_write_channel,
     &s_fml_led_dev, 2, 3},
};

static void __attribute__((constructor)) fml_led_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_led_vfs_nodes) /
                               sizeof(s_fml_led_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_led_vfs_nodes[i]);
    }
}
