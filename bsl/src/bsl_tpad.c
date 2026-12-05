/* 板级电容按键（RC 充电时间法）：bsl_tpad.c
 * 目标板：野火 F429 挑战者 V2，电容键在 PA5，盖 J78 跳帽后接入，
 * PA5 的 AF1 就是 TIM2_CH1。
 *
 * 原理：感应铜箔与地之间是个等效电容 Cx，经上拉电阻 R 充电。
 * 手指靠近时多出一个串联电容 Cs，总容值变大，充电变慢。
 * 把 PA5 当普通 GPIO 拉低一段时间放净电荷，再切回复用功能让 RC 重新充电，
 * 用 TIM2 数"充到高电平门限（约 1.8 V）"用了多少 tick —— 触摸时数值变大。
 *
 * 本层只给原始 tick：基线、阈值、接近判定都在 fml_tpad，换板只需改 DTS。
 * 本层不 include fml / osl。
 */

#include "bsl_tpad.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "bsl_gpio.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define TPAD_NODE_COMPATIBLE "brd,capacitive-key"
/* 10 MHz 计数时基：0.1 µs 分辨率。触摸带来的变化通常在几十 µs 量级，
 * 分辨率再低就只剩几个计数，判接近会全靠运气。 */
#define TPAD_TICK_HZ 10000000U
/* 捕获超时 = 时基 / 20 = 50 ms。开路时充电会一直等不到上升沿，
 * 不设上限会把 shell 的一次 cat 变成永久卡死。 */
#define TPAD_TIMEOUT_DIV 20U
#define TPAD_DISCHARGE_MIN_MS 1U
#define TPAD_DISCHARGE_MAX_MS 20U
#define TPAD_CHANNEL 1U
#define TPAD_PIN_INDEX 5U /* 本板 PA5 才对应 TIM2_CH1，换脚要同步这张表 */

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t pin_index;
    uint8_t channel;
    uint8_t discharge_ms;
} tpad_cfg_t;

static tpad_cfg_t s_cfg;
static uint32_t s_tick_hz;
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

/* TIM2 在 APB1 上；APB1 预分频不为 1 时，定时器时钟是 PCLK1 的两倍。 */
static uint32_t tim2_clock_hz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();

    if ((RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1) {
        pclk1 *= 2U;
    }
    return pclk1;
}

/* 节点 → 端口/引脚/通道/放电时间；通道与引脚必须成对，否则宁可拒绝启动。 */
static bsl_err_t tpad_parse(tpad_cfg_t *out)
{
    bsl_fdt_node_t node;
    bsl_fdt_node_t port_node;
    bsl_fdt_node_t timer_node;
    uint32_t cells[3];
    uint32_t timer_reg[2];
    uint32_t timer_ph;
    uint32_t channel = 0U;
    uint32_t discharge = 0U;
    uint32_t base = 0U;
    GPIO_TypeDef *port;

    node = bsl_fdt_find(TPAD_NODE_COMPATIBLE, 0U);
    if (node == NULL) {
        return BSL_ERR_TPAD_NODE;
    }
    if (bsl_fdt_prop_cells(node, "gpios", cells, 3U) != 3U) {
        return BSL_ERR_TPAD_GPIO;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL || bsl_fdt_prop_u32(port_node, "reg", &base) == 0) {
        return BSL_ERR_TPAD_GPIO;
    }
    port = port_from_base(base);
    if (port == NULL || cells[1] > 15U) {
        return BSL_ERR_TPAD_GPIO;
    }

    if (bsl_fdt_prop_cells(node, "timer", &timer_ph, 1U) != 1U) {
        return BSL_ERR_TPAD_GPIO;
    }
    timer_node = bsl_fdt_by_phandle(timer_ph);
    if (timer_node == NULL ||
        bsl_fdt_prop_cells(timer_node, "reg", timer_reg, 2U) != 2U ||
        timer_reg[0] != TIM2_BASE) {
        return BSL_ERR_TPAD_GPIO;
    }

    if (bsl_fdt_prop_u32(node, "capture-channel", &channel) == 0 ||
        channel != TPAD_CHANNEL) {
        return BSL_ERR_TPAD_NODE;
    }
    if (bsl_fdt_prop_u32(node, "discharge-ms", &discharge) == 0 ||
        discharge < TPAD_DISCHARGE_MIN_MS ||
        discharge > TPAD_DISCHARGE_MAX_MS) {
        return BSL_ERR_TPAD_NODE;
    }
    if (cells[1] != TPAD_PIN_INDEX) {
        return BSL_ERR_TPAD_GPIO;
    }

    out->port = port;
    out->pin = (uint16_t)(1U << cells[1]);
    out->pin_index = (uint8_t)cells[1];
    out->channel = (uint8_t)channel;
    out->discharge_ms = (uint8_t)discharge;
    return BSL_OK;
}

/* 定时器只干一件事：自由跑，给"充了多少 tick"做标尺。 */
static bsl_err_t tim_init(void)
{
    uint32_t clk = tim2_clock_hz();
    uint32_t psc;

    if (clk == 0U) {
        return BSL_ERR_TPAD_NODE;
    }
    __HAL_RCC_TIM2_CLK_ENABLE();

    psc = clk / TPAD_TICK_HZ;
    if (psc == 0U) {
        psc = 1U;
    }
    s_tick_hz = clk / psc;
    if (s_tick_hz == 0U) {
        return BSL_ERR_TPAD_NODE;
    }

    TIM2->CR1 = 0U;
    TIM2->PSC = psc - 1U;
    /* TIM2 是 32 位计数器：ARR 拉满后放电与超时都不需要处理回绕。 */
    TIM2->ARR = 0xFFFFFFFFU;
    TIM2->CCMR1 = 0x01U;        /* CC1S=01：IC1 映射到 TI1 */
    TIM2->CCER = TIM_CCER_CC1E; /* 上升沿、使能捕获 */
    TIM2->EGR = TIM_EGR_UG;     /* 立刻装载 PSC/ARR */
    TIM2->SR = 0U;
    TIM2->CNT = 0U;
    TIM2->CR1 = TIM_CR1_CEN;
    return BSL_OK;
}

static void pin_to_capture(void)
{
    bsl_gpio_clock_enable(s_cfg.port);
    bsl_gpio_alternate(s_cfg.port, s_cfg.pin, GPIO_AF1_TIM2,
                       GPIO_NOPULL, GPIO_SPEED_FREQ_HIGH);
}

static bsl_err_t bsl_tpad_dev_init(void)
{
    tpad_cfg_t cfg;
    bsl_err_t err;
    int rc;

    if (s_ready != 0U) {
        return BSL_OK;
    }

    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }
    err = tpad_parse(&cfg);
    if (err != BSL_OK) {
        g_bsl_last_error = err;
        return err;
    }
    s_cfg = cfg;

    err = tim_init();
    if (err != BSL_OK) {
        __HAL_RCC_TIM2_CLK_DISABLE();
        g_bsl_last_error = err;
        return err;
    }
    pin_to_capture();
    s_ready = 1U;
    return BSL_OK;
}

static bsl_err_t bsl_tpad_dev_sample(uint32_t *counts)
{
    uint32_t discharge_ticks;
    uint32_t timeout_ticks;
    uint32_t t0;

    if (counts == NULL) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    if (s_ready == 0U) {
        g_bsl_last_error = BSL_ERR_TPAD_NOT_READY;
        return BSL_ERR_TPAD_NOT_READY;
    }

    discharge_ticks = (s_tick_hz / 1000U) * s_cfg.discharge_ms;
    if (discharge_ticks == 0U) {
        discharge_ticks = 1U;
    }
    timeout_ticks = s_tick_hz / TPAD_TIMEOUT_DIV;

    /* 放电：切成推挽下拉输出并拉低。定时器不停，只用它的差值换算时间。 */
    bsl_gpio_output(s_cfg.port, s_cfg.pin, GPIO_MODE_OUTPUT_PP, GPIO_PULLDOWN);
    HAL_GPIO_WritePin(s_cfg.port, s_cfg.pin, GPIO_PIN_RESET);
    t0 = TIM2->CNT;
    while ((uint32_t)(TIM2->CNT - t0) < discharge_ticks) {
        /* 忙等放电，窗口 1–20 ms；这里不关中断，调度器仍能切走 */
    }

    /* 先清捕获标志再计数清零，最后才放开引脚：顺序反过来会把上一次的 CCR1
     * 当成本次读数，表现为"触摸值随机跳一下"。 */
    TIM2->SR = ~TIM_SR_CC1IF;
    TIM2->CNT = 0U;
    pin_to_capture();

    while ((TIM2->SR & TIM_SR_CC1IF) == 0U) {
        if (TIM2->CNT > timeout_ticks) {
            TIM2->SR = ~TIM_SR_CC1IF;
            g_bsl_last_error = BSL_ERR_TPAD_TIMEOUT;
            return BSL_ERR_TPAD_TIMEOUT;
        }
    }
    *counts = TIM2->CCR1;
    TIM2->SR = ~TIM_SR_CC1IF;
    return BSL_OK;
}

struct bsl_tpad_dev {
    uint8_t present; /* 不透明句柄的占位字段；状态仍在文件级单实例里。 */
};

static struct bsl_tpad_dev s_bsl_tpad_dev = {
    0U,
};

static bsl_node_t s_bsl_tpad_node = {
    "tpad",
    &s_bsl_tpad_dev,
    0,
};

static void __attribute__((constructor)) bsl_tpad_register_node_ctor(void)
{
    bsl_tpad_register_node();
}

void bsl_tpad_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_tpad_node);
}

bsl_tpad_handle_t bsl_tpad_open(void)
{
    const bsl_node_t *node;

    (void)bsl_tpad_register_node();
    node = bsl_core_find_node("tpad");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (bsl_tpad_handle_t)node->data;
}

bsl_err_t bsl_tpad_handle_init(bsl_tpad_handle_t self)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_tpad_dev_init();
}

bsl_err_t bsl_tpad_handle_sample(bsl_tpad_handle_t self, uint32_t *counts)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_tpad_dev_sample(counts);
}
