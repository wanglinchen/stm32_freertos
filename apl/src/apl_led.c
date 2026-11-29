/* 应用层 LED 入口：apl_led.c
 * 具体功能由本文件发起；实际 fml 实现通过 fml_core 链表取得，不直接调用
 * fml_led_* 的具体实现。应用策略（呼吸/渐变效果编排、按键切换）留在这一层或后续 app。
 *
 * 句柄链：apl_led_handle -> fml_led_handle -> bsl_led_handle。
 * LED app 任务也在这里注册：apl_led 的构造函数把任务节点挂进 apl_core
 * 链表，main 的 apl_core_start_tasks() 再按链表创建；任务入口才拿功能句柄并初始化。
 */

#include "apl_led.h"

#include "apl_core.h"
#include "osl_boot.h"
#include "osl_health.h"
#include "osl_thread.h"

#define APL_LED_TASK_NAME "led"
#define APL_LED_TASK_PRIORITY 1U
#define APL_LED_LEVEL_MAX 100U
#define APL_LED_BREATH_STEP 5U
#define APL_LED_BREATH_DELAY_MS 20U
#define APL_LED_GRADIENT_STEPS 20U
#define APL_LED_GRADIENT_DELAY_MS 30U

struct apl_led_dev {
    const apl_led_ops_t *ops;
    fml_led_handle_t fml;
};

static int apl_led_dev_init(apl_led_handle_t self)
{
    if (self == 0 || self->fml == 0) {
        return APL_LED_ERR_INIT;
    }
    return (fml_led_handle_init(self->fml) == 0) ? APL_LED_OK : APL_LED_ERR_INIT;
}

static int apl_led_dev_set(apl_led_handle_t self, fml_led_color_t color)
{
    if (self == 0 || self->fml == 0) {
        return APL_LED_ERR_ARG;
    }
    return fml_led_handle_set(self->fml, color);
}

static int apl_led_dev_set_level(apl_led_handle_t self,
                                 uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0 || self->fml == 0) {
        return APL_LED_ERR_ARG;
    }
    return fml_led_handle_set_level(self->fml, red, green, blue);
}

static const apl_led_ops_t s_apl_led_ops = {
    apl_led_dev_init,
    apl_led_dev_set,
    apl_led_dev_set_level,
};

static struct apl_led_dev s_apl_led_dev = {
    &s_apl_led_ops,
    0,
};

typedef struct {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} apl_led_level_t;

static void apl_led_write(apl_led_handle_t self, const apl_led_level_t *level)
{
    (void)apl_led_handle_set_level(self, level->red, level->green, level->blue);
}

/* 单色呼吸：0 -> 100% -> 0，只点亮一个通道。 */
static void apl_led_breathe(apl_led_handle_t self, unsigned channel)
{
    uint8_t level;
    apl_led_level_t color;

    for (level = 0U; level <= APL_LED_LEVEL_MAX; level += APL_LED_BREATH_STEP) {
        color.red = (channel == 0U) ? level : 0U;
        color.green = (channel == 1U) ? level : 0U;
        color.blue = (channel == 2U) ? level : 0U;
        apl_led_write(self, &color);
        osl_thread_delay_ms(APL_LED_BREATH_DELAY_MS);
    }
    for (level = APL_LED_LEVEL_MAX; level > 0U; level -= APL_LED_BREATH_STEP) {
        uint8_t fade = (uint8_t)(level - APL_LED_BREATH_STEP);

        color.red = (channel == 0U) ? fade : 0U;
        color.green = (channel == 1U) ? fade : 0U;
        color.blue = (channel == 2U) ? fade : 0U;
        apl_led_write(self, &color);
        osl_thread_delay_ms(APL_LED_BREATH_DELAY_MS);
    }
}

/* 彩灯渐变：红 -> 黄 -> 绿 -> 青 -> 蓝 -> 品红 -> 红，整数线性插值。 */
static void apl_led_gradient(apl_led_handle_t self)
{
    static const apl_led_level_t anchors[] = {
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

    for (i = 0U; i + 1U < (sizeof(anchors) / sizeof(anchors[0])); i++) {
        const apl_led_level_t *from = &anchors[i];
        const apl_led_level_t *to = &anchors[i + 1U];

        for (step = 0U; step <= APL_LED_GRADIENT_STEPS; step++) {
            int16_t t = (int16_t)step;
            apl_led_level_t color;

            color.red = (uint8_t)((int16_t)from->red
                + (((int16_t)to->red - (int16_t)from->red) * t)
                    / (int16_t)APL_LED_GRADIENT_STEPS);
            color.green = (uint8_t)((int16_t)from->green
                + (((int16_t)to->green - (int16_t)from->green) * t)
                    / (int16_t)APL_LED_GRADIENT_STEPS);
            color.blue = (uint8_t)((int16_t)from->blue
                + (((int16_t)to->blue - (int16_t)from->blue) * t)
                    / (int16_t)APL_LED_GRADIENT_STEPS);
            apl_led_write(self, &color);
            osl_thread_delay_ms(APL_LED_GRADIENT_DELAY_MS);
        }
    }
}

static void apl_led_play(apl_led_handle_t self) __attribute__((noreturn));

/* 上电表演：红呼吸 -> 绿呼吸 -> 蓝呼吸 -> 彩灯渐变，循环。 */
static void apl_led_play(apl_led_handle_t self)
{
    for (;;) {
        apl_led_breathe(self, 0U);
        apl_led_breathe(self, 1U);
        apl_led_breathe(self, 2U);
        apl_led_gradient(self);
    }
}

static void apl_led_task(void *arg)
{
    apl_led_handle_t led;
    int ok;

    (void)arg;

    led = apl_led_open();
    ok = (apl_led_handle_init(led) == APL_LED_OK)
            && (apl_led_handle_set_level(led, 0U, 0U, 0U) == 0);
    /* 初始化链已经走完，此处只采初始化峰值；动画循环不重复采，
     * 避免把初始化阶段的低水位覆盖成运行期某一帧。失败路径也采，便于读故障现场。 */
    osl_health_stack_mark(OSL_HEALTH_SLOT_LED);
    if (!ok) {
        osl_boot_stage_note(OSL_BOOT_STAGE_LED_FAIL);
        for (;;) {
            osl_thread_delay_ms(1000U);
        }
    }

    osl_boot_stage_note(OSL_BOOT_STAGE_OK);
    apl_led_play(led);
}

apl_led_handle_t apl_led_open(void)
{
    if (s_apl_led_dev.fml == 0) {
        s_apl_led_dev.fml = fml_led_open();
    }
    if (s_apl_led_dev.fml == 0) {
        return 0;
    }
    return &s_apl_led_dev;
}

int apl_led_handle_init(apl_led_handle_t self)
{
    if (self == 0 || self->ops == 0 || self->ops->init == 0) {
        return APL_LED_ERR_INIT;
    }
    return self->ops->init(self);
}

int apl_led_handle_set(apl_led_handle_t self, fml_led_color_t color)
{
    if (self == 0 || self->ops == 0 || self->ops->set == 0) {
        return APL_LED_ERR_ARG;
    }
    return self->ops->set(self, color);
}

int apl_led_handle_set_level(apl_led_handle_t self,
                             uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0 || self->ops == 0 || self->ops->set_level == 0) {
        return APL_LED_ERR_ARG;
    }
    return self->ops->set_level(self, red, green, blue);
}

int apl_led_init(void)
{
    return apl_led_handle_init(apl_led_open());
}

int apl_led_set(fml_led_color_t color)
{
    return apl_led_handle_set(apl_led_open(), color);
}

int apl_led_set_level(uint8_t red, uint8_t green, uint8_t blue)
{
    return apl_led_handle_set_level(apl_led_open(), red, green, blue);
}

static apl_task_t s_apl_led_task = {
    APL_LED_TASK_NAME,
    apl_led_task,
    OSL_THREAD_STACK_WORDS_DEFAULT,
    APL_LED_TASK_PRIORITY,
    0,
};

int apl_led_register_task(void)
{
    return apl_core_register_task(&s_apl_led_task);
}

static void __attribute__((constructor)) apl_led_register_task_ctor(void)
{
    (void)apl_led_register_task();
}
