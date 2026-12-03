/* 板载蜂鸣器板级驱动：bsl_beep.c
 * 目标板：野火 F429 挑战者 V2，BEEP=PI11，高电平响。
 * 只解析 DTB、配置 GPIO 并写电平；蜂鸣节奏在 fml_beep，组合入口在 apl。
 */

#include "bsl_beep.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#define BEEP_NODE_COMPATIBLE "brd,gpio-beep"

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t active_low;
} beep_pin_t;

static beep_pin_t s_beep;
static uint8_t s_ready;

struct bsl_beep_dev {
    uint8_t present; /* 不透明句柄的占位字段；状态仍在文件级单实例里。 */
};

static struct bsl_beep_dev s_bsl_beep_dev = {
    0U,
};

static bsl_node_t s_bsl_beep_node = {
    "beep",
    &s_bsl_beep_dev,
    0,
};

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
    }
}

/* 把 gpios = <&port pin flags> 与 active-low 解析成端口/引脚/极性。 */
static bsl_err_t parse_beep(bsl_fdt_node_t node, beep_pin_t *out)
{
    uint32_t cells[3];
    uint32_t base = 0U;
    bsl_fdt_node_t port_node;
    GPIO_TypeDef *port;
    int dt_low;

    if (bsl_fdt_prop_cells(node, "gpios", cells, 3U) != 3U) {
        return BSL_ERR_BEEP_GPIO;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL) {
        return BSL_ERR_BEEP_GPIO;
    }
    if (bsl_fdt_prop_u32(port_node, "reg", &base) == 0) {
        return BSL_ERR_BEEP_GPIO;
    }
    port = port_from_base(base);
    if (port == NULL || cells[1] > 15U) {
        return BSL_ERR_BEEP_GPIO;
    }

    /*
     * 与 bsl_key 同一套极性规则：flags 的 bit0（GPIO_ACTIVE_LOW）是事实，
     * active-low 属性只是重复声明。两者矛盾时拒绝启动，而不是让属性静默
     * 压过 flags —— 否则同一块 DTS 在 key 与 beep 上会有两种含义。
     */
    dt_low = ((cells[2] & 1U) != 0U);
    if (bsl_fdt_prop_flag(node, "active-low") != 0 && dt_low == 0) {
        return BSL_ERR_BEEP_GPIO;
    }

    out->port = port;
    out->pin = (uint16_t)(1U << cells[1]);
    out->active_low = (uint8_t)dt_low;
    return BSL_OK;
}

static void beep_write_logical(int on)
{
    GPIO_PinState level;

    if (s_beep.active_low != 0U) {
        level = (on != 0) ? GPIO_PIN_RESET : GPIO_PIN_SET;
    } else {
        level = (on != 0) ? GPIO_PIN_SET : GPIO_PIN_RESET;
    }
    HAL_GPIO_WritePin(s_beep.port, s_beep.pin, level);
}

static bsl_err_t bsl_beep_dev_init(void)
{
    bsl_fdt_node_t node;
    GPIO_InitTypeDef gpio = {0};
    bsl_err_t rc;

    if (s_ready != 0U) {
        g_bsl_last_error = BSL_OK;
        return BSL_OK;
    }

    rc = (bsl_err_t)bsl_fdt_init();
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }

    node = bsl_fdt_find(BEEP_NODE_COMPATIBLE, 0U);
    if (node == NULL) {
        g_bsl_last_error = BSL_ERR_BEEP_NODE;
        return BSL_ERR_BEEP_NODE;
    }
    rc = parse_beep(node, &s_beep);
    if (rc != BSL_OK) {
        g_bsl_last_error = rc;
        return rc;
    }

    port_clock_enable(s_beep.port);
    beep_write_logical(0);
    gpio.Pin = s_beep.pin;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(s_beep.port, &gpio);

    s_ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

static bsl_err_t bsl_beep_dev_set(int on)
{
    if (s_ready == 0U) {
        g_bsl_last_error = BSL_ERR_BEEP_NOT_READY;
        return BSL_ERR_BEEP_NOT_READY;
    }
    beep_write_logical(on);
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

static void __attribute__((constructor)) bsl_beep_register_node_ctor(void)
{
    bsl_beep_register_node();
}

void bsl_beep_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_beep_node);
}

bsl_beep_handle_t bsl_beep_open(void)
{
    const bsl_node_t *node;

    (void)bsl_beep_register_node();
    node = bsl_core_find_node("beep");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (bsl_beep_handle_t)node->data;
}

bsl_err_t bsl_beep_handle_init(bsl_beep_handle_t self)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_beep_dev_init();
}

bsl_err_t bsl_beep_handle_set(bsl_beep_handle_t self, int on)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_beep_dev_set(on);
}
