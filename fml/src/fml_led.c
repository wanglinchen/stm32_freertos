/* 功能层 LED 控制：fml_led.c
 * 只做颜色/亮度语义到 bsl 的映射；引脚、极性、端口、TIM5 都在 bsl_led.c。
 *
 * 句柄链：
 *   apl_led -> fml_led_handle_t（本文件静态 dev）
 *          -> bsl_led_handle_t（init 时缓存，后续直接复用）
 *          -> bsl_led.c 的私有 TIM5 状态
 */

#include "fml_core.h"
#include "fml_led.h"

#include "bsl_led.h"

struct fml_led_dev {
    const fml_led_ops_t *ops;
    bsl_led_handle_t bsl;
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
    if (self == 0 || self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if ((unsigned)color > (unsigned)FML_LED_WHITE) {
        return (int)BSL_ERR_INVAL;
    }
    return (int)bsl_led_handle_set(self->bsl, (unsigned)color);
}

static int fml_led_dev_set_level(fml_led_handle_t self,
                                 uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0 || self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return (int)bsl_led_handle_set_level(self->bsl, red, green, blue);
}

static const fml_led_ops_t s_fml_led_ops = {
    fml_led_dev_init,
    fml_led_dev_set,
    fml_led_dev_set_level,
};

static struct fml_led_dev s_fml_led_dev = {
    &s_fml_led_ops,
    0,
};

static fml_node_t s_fml_led_node = {
    "led",
    &s_fml_led_ops,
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
    if (self == 0 || self->ops == 0 || self->ops->init == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return self->ops->init(self);
}

int fml_led_handle_set(fml_led_handle_t self, fml_led_color_t color)
{
    if (self == 0 || self->ops == 0 || self->ops->set == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return self->ops->set(self, color);
}

int fml_led_handle_set_level(fml_led_handle_t self,
                             uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0 || self->ops == 0 || self->ops->set_level == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return self->ops->set_level(self, red, green, blue);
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

void fml_led_register_node(void)
{
    (void)fml_core_register_node(&s_fml_led_node);
}
