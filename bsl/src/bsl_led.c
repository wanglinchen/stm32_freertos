/* 板级 LED（RGB 三色）驱动：bsl_led.c
 * 目标板：野火 F429 挑战者 V2，RGB 三色接 PH10/PH11/PH12，共阳低电平点亮。
 * 三路都走 TIM5_CH1/2/3 的 AF2 PWM（20 kHz），支持 0–100% 亮度；
 * 接口与 DTB 契约见 bsl/inc/bsl_led.h；本层不 include fml。
 */

#include "bsl_led.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#define LED_CHANNEL_COUNT 3U
#define LED_FREQ_MIN_HZ 1000U
#define LED_FREQ_MAX_HZ 100000U
#define LED_LEVEL_MAX 100U

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t pin_index;
    uint8_t active_low;
    uint8_t channel; /* 1 = TIM5_CH1, 2 = CH2, 3 = CH3 */
} led_pin_t;

static led_pin_t s_pins[LED_CHANNEL_COUNT];
static TIM_HandleTypeDef s_tim;
static uint32_t s_arr;
static uint8_t s_ready;

static GPIO_TypeDef *port_from_base(uint32_t base)
{
    switch (base) {
    case GPIOA_BASE:
        return GPIOA;
    case GPIOB_BASE:
        return GPIOB;
    case GPIOC_BASE:
        return GPIOC;
    case GPIOD_BASE:
        return GPIOD;
    case GPIOE_BASE:
        return GPIOE;
    case GPIOF_BASE:
        return GPIOF;
    case GPIOG_BASE:
        return GPIOG;
    case GPIOH_BASE:
        return GPIOH;
    case GPIOI_BASE:
        return GPIOI;
#ifdef GPIOJ_BASE
    case GPIOJ_BASE:
        return GPIOJ;
#endif
#ifdef GPIOK_BASE
    case GPIOK_BASE:
        return GPIOK;
#endif
    default:
        return NULL;
    }
}

static void port_clock_enable(GPIO_TypeDef *port)
{
    if (port == GPIOA) {
        __HAL_RCC_GPIOA_CLK_ENABLE();
    } else if (port == GPIOB) {
        __HAL_RCC_GPIOB_CLK_ENABLE();
    } else if (port == GPIOC) {
        __HAL_RCC_GPIOC_CLK_ENABLE();
    } else if (port == GPIOD) {
        __HAL_RCC_GPIOD_CLK_ENABLE();
    } else if (port == GPIOE) {
        __HAL_RCC_GPIOE_CLK_ENABLE();
    } else if (port == GPIOF) {
        __HAL_RCC_GPIOF_CLK_ENABLE();
    } else if (port == GPIOG) {
        __HAL_RCC_GPIOG_CLK_ENABLE();
    } else if (port == GPIOH) {
        __HAL_RCC_GPIOH_CLK_ENABLE();
    } else if (port == GPIOI) {
        __HAL_RCC_GPIOI_CLK_ENABLE();
#ifdef GPIOJ_BASE
    } else if (port == GPIOJ) {
        __HAL_RCC_GPIOJ_CLK_ENABLE();
#endif
#ifdef GPIOK_BASE
    } else if (port == GPIOK) {
        __HAL_RCC_GPIOK_CLK_ENABLE();
#endif
    } else {
        /* port_from_base 已经保证只返回已知端口；这里不退化成静默空操作。 */
    }
}

/* 把 gpios = <&port pin flags> 解析成端口/引脚/极性。 */
static bsl_err_t parse_pin(bsl_fdt_node_t led, int parent_active_low, led_pin_t *out)
{
    uint32_t cells[3];
    uint32_t base = 0U;
    bsl_fdt_node_t port_node;
    GPIO_TypeDef *port;

    if (bsl_fdt_prop_cells(led, "gpios", cells, 3U) != 3U) {
        return BSL_ERR_LED_GPIO;
    }

    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL) {
        return BSL_ERR_LED_GPIO;
    }
    if (bsl_fdt_prop_u32(port_node, "reg", &base) == 0) {
        return BSL_ERR_LED_GPIO;
    }

    port = port_from_base(base);
    if (port == NULL || cells[1] > 15U) {
        return BSL_ERR_LED_GPIO;
    }

    out->port = port;
    out->pin = (uint16_t)(1U << cells[1]);
    out->pin_index = (uint8_t)cells[1];
    /* 父节点 active-low 与 gpios 第三格（bit0 = GPIO_ACTIVE_LOW）任一为真即反相。 */
    out->active_low = (uint8_t)((parent_active_low != 0) || ((cells[2] & 1U) != 0U));
    return BSL_OK;
}

/* FDT 节点名匹配：允许 `led-r` 或 `led-r@...`（unit address 不参与通道判断）。 */
static int led_name_matches(const char *name, const char *want)
{
    if (name == NULL || want == NULL) {
        return 0;
    }
    while (*want != '\0' && *name == *want) {
        name++;
        want++;
    }
    return (*want == '\0') && (*name == '\0' || *name == '@');
}

/* 返回 0/1/2 = R/G/B；未知名字返回 -1。顺序由节点名决定，不再信任子节点位置。 */
static int led_channel_from_name(const char *name)
{
    if (led_name_matches(name, "led-r")) {
        return 0;
    }
    if (led_name_matches(name, "led-g")) {
        return 1;
    }
    if (led_name_matches(name, "led-b")) {
        return 2;
    }
    return -1;
}

static uint32_t channel_to_hal(uint8_t channel)
{
    switch (channel) {
    case 1U:
        return TIM_CHANNEL_1;
    case 2U:
        return TIM_CHANNEL_2;
    default:
        return TIM_CHANNEL_3;
    }
}

/* 本板的 AF2 固定映射：PH10=CH1、PH11=CH2、PH12=CH3。
 * DTB 同时给出 gpios 与 pwm-channel，这里交叉校验，避免把 CH2 配到 PH10
 * 后颜色悄悄错位。换板时同步更新这张表和 DTS。 */
static int channel_matches_pin(const led_pin_t *pin)
{
    if (pin->port != GPIOH) {
        return 0;
    }
    switch (pin->channel) {
    case 1U:
        return pin->pin_index == 10U;
    case 2U:
        return pin->pin_index == 11U;
    case 3U:
        return pin->pin_index == 12U;
    default:
        return 0;
    }
}

/* TIM5 在 APB1 上；APB1 预分频不为 1 时，定时器时钟是 PCLK1 的两倍。 */
static uint32_t tim5_clock_hz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();

    if ((RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1) {
        pclk1 *= 2U;
    }
    return pclk1;
}

/* 亮度 0–100 换算成 CCR。active-low 时“亮”= 低电平占空比，所以 CCR 取反。 */
static uint32_t ccr_from_level(const led_pin_t *pin, uint8_t level)
{
    uint32_t span = s_arr + 1U;

    if (level >= LED_LEVEL_MAX) {
        return pin->active_low ? 0U : span;
    }
    if (level == 0U) {
        return pin->active_low ? span : 0U;
    }
    {
        uint32_t high = (span * level) / LED_LEVEL_MAX;
        return pin->active_low ? (span - high) : high;
    }
}

static void pwm_stop_all(void)
{
    if (s_tim.Instance == NULL) {
        return;
    }
    (void)HAL_TIM_PWM_Stop(&s_tim, TIM_CHANNEL_1);
    (void)HAL_TIM_PWM_Stop(&s_tim, TIM_CHANNEL_2);
    (void)HAL_TIM_PWM_Stop(&s_tim, TIM_CHANNEL_3);
    (void)HAL_TIM_PWM_DeInit(&s_tim);
    __HAL_RCC_TIM5_CLK_DISABLE();
    s_tim.Instance = NULL;
    s_arr = 0U;
}

static bsl_err_t pwm_init(uint32_t frequency)
{
    TIM_OC_InitTypeDef oc = {0};
    uint32_t tim_clk = tim5_clock_hz();
    uint32_t period;
    unsigned i;

    if (tim_clk == 0U || frequency == 0U) {
        return BSL_ERR_LED_PWM;
    }
    period = tim_clk / frequency;
    if (period == 0U) {
        return BSL_ERR_LED_PWM;
    }
    s_arr = period - 1U;

    __HAL_RCC_TIM5_CLK_ENABLE();
    s_tim.Instance = TIM5;
    s_tim.Init.Prescaler = 0U;
    s_tim.Init.CounterMode = TIM_COUNTERMODE_UP;
    s_tim.Init.Period = s_arr;
    s_tim.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    s_tim.Init.RepetitionCounter = 0U;
    s_tim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_PWM_Init(&s_tim) != HAL_OK) {
        return BSL_ERR_LED_PWM;
    }

    oc.OCMode = TIM_OCMODE_PWM1;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    oc.OCIdleState = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;

    for (i = 0U; i < LED_CHANNEL_COUNT; i++) {
        oc.Pulse = ccr_from_level(&s_pins[i], 0U);
        if (HAL_TIM_PWM_ConfigChannel(&s_tim, &oc, channel_to_hal(s_pins[i].channel)) != HAL_OK) {
            return BSL_ERR_LED_PWM;
        }
    }
    return BSL_OK;
}

static bsl_err_t gpio_to_af(void)
{
    GPIO_InitTypeDef init = {0};
    unsigned i;

    init.Mode = GPIO_MODE_AF_PP;
    init.Pull = GPIO_NOPULL;
    init.Speed = GPIO_SPEED_FREQ_LOW;
    init.Alternate = GPIO_AF2_TIM5;
    for (i = 0U; i < LED_CHANNEL_COUNT; i++) {
        port_clock_enable(s_pins[i].port);
        init.Pin = s_pins[i].pin;
        HAL_GPIO_Init(s_pins[i].port, &init);
    }
    return BSL_OK;
}

static bsl_err_t bsl_led_dev_init(void)
{
    bsl_fdt_node_t leds;
    bsl_fdt_node_t timer_node;
    uint32_t timer_ph;
    uint32_t timer_reg[2];
    uint32_t frequency = 0U;
    led_pin_t pins[LED_CHANNEL_COUNT];
    uint8_t used_channels = 0U;
    bsl_err_t err = BSL_OK;
    int active_low;
    unsigned found = 0U;
    unsigned i;

    if (s_ready != 0U && s_tim.Instance != NULL) {
        g_bsl_last_error = BSL_OK;
        return BSL_OK;
    }

    s_ready = 0U;
    s_tim.Instance = NULL;

    /* 允许独立调用：DTB 头部校验失败就不再往下解析。把 FDT 的细分错误原样
     * 上抛，现场才能区分 magic / 结构块 / 字符串块。 */
    {
        int rc = bsl_fdt_init();
        if (rc != 0) {
            err = (bsl_err_t)rc;
            goto fail;
        }
    }

    leds = bsl_fdt_find("brd,gpio-leds", 0U);
    if (leds == NULL) {
        err = BSL_ERR_LED_NODE;
        goto fail;
    }
    if (bsl_fdt_child_count(leds) != LED_CHANNEL_COUNT) {
        err = BSL_ERR_LED_NODE;
        goto fail;
    }

    /* timer = <&tim5>，并核对 reg 基址确实是 TIM5。 */
    if (bsl_fdt_prop_cells(leds, "timer", &timer_ph, 1U) != 1U) {
        err = BSL_ERR_LED_PWM;
        goto fail;
    }
    timer_node = bsl_fdt_by_phandle(timer_ph);
    if (timer_node == NULL ||
        bsl_fdt_prop_cells(timer_node, "reg", timer_reg, 2U) != 2U ||
        timer_reg[0] != TIM5_BASE) {
        err = BSL_ERR_LED_PWM;
        goto fail;
    }

    if (bsl_fdt_prop_u32(leds, "pwm-frequency", &frequency) == 0 ||
        frequency < LED_FREQ_MIN_HZ || frequency > LED_FREQ_MAX_HZ) {
        err = BSL_ERR_LED_PWM;
        goto fail;
    }

    active_low = bsl_fdt_prop_flag(leds, "active-low");
    for (i = 0U; i < LED_CHANNEL_COUNT; i++) {
        bsl_fdt_node_t led = bsl_fdt_child(leds, i);
        const char *name = bsl_fdt_node_name(led);
        int channel = led_channel_from_name(name);
        uint32_t pwm_channel = 0U;

        if (channel < 0) {
            err = BSL_ERR_LED_NODE;
            goto fail;
        }
        if ((found & (1U << (unsigned)channel)) != 0U) {
            err = BSL_ERR_LED_NODE; /* 同一通道出现两次，颜色必然错位 */
            goto fail;
        }
        err = parse_pin(led, active_low, &pins[(unsigned)channel]);
        if (err != BSL_OK) {
            goto fail;
        }
        if (bsl_fdt_prop_u32(led, "pwm-channel", &pwm_channel) == 0 ||
            pwm_channel < 1U || pwm_channel > 3U ||
            (used_channels & (uint8_t)(1U << pwm_channel)) != 0U) {
            err = BSL_ERR_LED_PWM;
            goto fail;
        }
        pins[(unsigned)channel].channel = (uint8_t)pwm_channel;
        if (!channel_matches_pin(&pins[(unsigned)channel])) {
            err = BSL_ERR_LED_PWM;
            goto fail;
        }
        used_channels |= (uint8_t)(1U << pwm_channel);
        found |= 1U << (unsigned)channel;
    }
    if (found != (1U << LED_CHANNEL_COUNT) - 1U) {
        err = BSL_ERR_LED_NODE;
        goto fail;
    }

    for (i = 0U; i < LED_CHANNEL_COUNT; i++) {
        s_pins[i] = pins[i];
    }

    err = pwm_init(frequency);
    if (err != BSL_OK) {
        goto fail;
    }
    err = gpio_to_af();
    if (err != BSL_OK) {
        goto fail;
    }
    for (i = 0U; i < LED_CHANNEL_COUNT; i++) {
        if (HAL_TIM_PWM_Start(&s_tim, channel_to_hal(s_pins[i].channel)) != HAL_OK) {
            err = BSL_ERR_LED_PWM;
            goto fail;
        }
    }
    /* 初始全灭：低电平点亮时灭 = 输出高（CCR=ARR+1）。 */
    for (i = 0U; i < LED_CHANNEL_COUNT; i++) {
        __HAL_TIM_SET_COMPARE(&s_tim, channel_to_hal(s_pins[i].channel),
                              ccr_from_level(&s_pins[i], 0U));
    }

    s_ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;

fail:
    s_ready = 0U;
    pwm_stop_all();
    g_bsl_last_error = err;
    return err;
}

static bsl_err_t bsl_led_dev_set_level(uint8_t red, uint8_t green, uint8_t blue)
{
    uint8_t levels[LED_CHANNEL_COUNT];
    unsigned i;

    if (s_ready == 0U) {
        g_bsl_last_error = BSL_ERR_LED_NOT_READY;
        return BSL_ERR_LED_NOT_READY;
    }
    if (red > LED_LEVEL_MAX || green > LED_LEVEL_MAX || blue > LED_LEVEL_MAX) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }

    levels[0] = red;
    levels[1] = green;
    levels[2] = blue;
    for (i = 0U; i < LED_CHANNEL_COUNT; i++) {
        __HAL_TIM_SET_COMPARE(&s_tim, channel_to_hal(s_pins[i].channel),
                              ccr_from_level(&s_pins[i], levels[i]));
    }

    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

static bsl_err_t bsl_led_dev_set(unsigned mask)
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;

    if (s_ready == 0U) {
        g_bsl_last_error = BSL_ERR_LED_NOT_READY;
        return BSL_ERR_LED_NOT_READY;
    }
    if ((mask & ~(unsigned)BSL_LED_MASK_ALL) != 0U) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }

    red = (mask & BSL_LED_RED) != 0U ? 100U : 0U;
    green = (mask & BSL_LED_GREEN) != 0U ? 100U : 0U;
    blue = (mask & BSL_LED_BLUE) != 0U ? 100U : 0U;
    return bsl_led_dev_set_level(red, green, blue);
}

static const bsl_led_ops_t s_bsl_led_ops = {
    bsl_led_dev_init,
    bsl_led_dev_set,
    bsl_led_dev_set_level,
};

struct bsl_led_dev {
    const bsl_led_ops_t *ops;
};

static struct bsl_led_dev s_bsl_led_dev = {
    &s_bsl_led_ops,
};

static bsl_node_t s_bsl_led_node = {
    "led",
    &s_bsl_led_ops,
    &s_bsl_led_dev,
    0,
};

static void __attribute__((constructor)) bsl_led_register_node_ctor(void)
{
    bsl_led_register_node();
}

bsl_led_handle_t bsl_led_open(void)
{
    const bsl_node_t *node;

    (void)bsl_led_register_node();
    node = bsl_core_find_node("led");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (bsl_led_handle_t)node->data;
}

bsl_err_t bsl_led_handle_init(bsl_led_handle_t self)
{
    if (self == 0 || self->ops == 0 || self->ops->init == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return self->ops->init();
}

bsl_err_t bsl_led_handle_set(bsl_led_handle_t self, unsigned mask)
{
    if (self == 0 || self->ops == 0 || self->ops->set == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return self->ops->set(mask);
}

bsl_err_t bsl_led_handle_set_level(bsl_led_handle_t self,
                                   uint8_t red, uint8_t green, uint8_t blue)
{
    if (self == 0 || self->ops == 0 || self->ops->set_level == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return self->ops->set_level(red, green, blue);
}

bsl_err_t bsl_led_init(void)
{
    return bsl_led_handle_init(bsl_led_open());
}

bsl_err_t bsl_led_set(unsigned mask)
{
    return bsl_led_handle_set(bsl_led_open(), mask);
}

bsl_err_t bsl_led_set_level(uint8_t red, uint8_t green, uint8_t blue)
{
    return bsl_led_handle_set_level(bsl_led_open(), red, green, blue);
}

void bsl_led_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_led_node);
}
