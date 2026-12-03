/* 板载两键读取：bsl_key.c
 * 目标板：野火 F429 挑战者 V2，KEY1=PA0、KEY2=PC13，均按下为高。
 * 只做板级事实：从 DTB 的 keys 节点解析 gpios/极性，配置 GPIO 输入并回读。
 * 消抖与短按/长按/组合属于 fml_key；功能映射属于 apl_key。
 */

#include "bsl_key.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>
#include <string.h>

#define KEY_NODE_COMPATIBLE "brd,gpio-keys"

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t pressed_high;
    uint8_t bias_disable;
    const char *id;
} key_pin_t;

static key_pin_t s_keys[BSL_KEY_COUNT];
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
    }
}

/* 节点名/ key-id -> 槽位：认 KEY1/KEY2，也认 DTS 的 key-key1/key-key2。 */
static int key_slot_from_name(const char *name)
{
    if (name == NULL) {
        return -1;
    }
    if (strncmp(name, "key-key", 7U) == 0) {
        name += 7;
    }
    if (strncmp(name, "KEY", 3U) == 0) {
        name += 3;
    }
    if (name[0] == '1' && name[1] == '\0') {
        return 0;
    }
    if (name[0] == '2' && name[1] == '\0') {
        return 1;
    }
    return -1;
}

/* gpios = <&port pin flags>；pressed-high / pressed-low 只是 flag 的重复声明。 */
static bsl_err_t parse_key(bsl_fdt_node_t node, key_pin_t *out)
{
    uint32_t cells[3];
    uint32_t base = 0U;
    bsl_fdt_node_t port_node;
    GPIO_TypeDef *port;
    int dt_high;
    int has_pressed_high;
    int has_pressed_low;
    int bias_disable;

    if (bsl_fdt_prop_cells(node, "gpios", cells, 3U) != 3U) {
        return BSL_ERR_KEY_GPIO;
    }
    port_node = bsl_fdt_by_phandle(cells[0]);
    if (port_node == NULL) {
        return BSL_ERR_KEY_GPIO;
    }
    if (bsl_fdt_prop_u32(port_node, "reg", &base) == 0) {
        return BSL_ERR_KEY_GPIO;
    }
    port = port_from_base(base);
    if (port == NULL || cells[1] > 15U) {
        return BSL_ERR_KEY_GPIO;
    }

    /*
     * gpios 第三格的 bit0 是标准 GPIO_ACTIVE_LOW，极性的事实来源是它；
     * pressed-high 只是同一事实的显式重复。只认属性会漏掉「flags=0（高有效）
     * 但没写 pressed-high」的配置：按键会被静默配成低有效 + 上拉，按下恒为 1、
     * 永不释放（两键同时「按住」还会在上电 5 s 后触发组合键）。所以两边都看，
     * 冲突时拒绝启动，不猜哪一个为准。
     */
    dt_high = ((cells[2] & 1U) == 0U);
    has_pressed_high = bsl_fdt_prop_flag(node, "pressed-high");
    has_pressed_low = bsl_fdt_prop_flag(node, "pressed-low");
    if (has_pressed_high != 0 && has_pressed_low != 0) {
        return BSL_ERR_KEY_GPIO; /* 同一节点两种相反声明，必然有一处是错的 */
    }
    if ((has_pressed_high != 0 && dt_high == 0) ||
        (has_pressed_low != 0 && dt_high != 0)) {
        return BSL_ERR_KEY_GPIO;
    }

    out->port = port;
    out->pin = (uint16_t)(1U << cells[1]);
    out->pressed_high = (uint8_t)dt_high;
    bias_disable = bsl_fdt_prop_flag(node, "bias-disable");
    out->bias_disable = (uint8_t)(bias_disable != 0);
    return BSL_OK;
}

static bsl_err_t bsl_key_dev_init(void)
{
    bsl_fdt_node_t keys;
    key_pin_t pins[BSL_KEY_COUNT];
    unsigned found = 0U;
    unsigned i;
    int rc;

    if (s_ready != 0U) {
        g_bsl_last_error = BSL_OK;
        return BSL_OK;
    }

    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }

    keys = bsl_fdt_find(KEY_NODE_COMPATIBLE, 0U);
    if (keys == NULL || bsl_fdt_child_count(keys) != BSL_KEY_COUNT) {
        g_bsl_last_error = BSL_ERR_KEY_NODE;
        return BSL_ERR_KEY_NODE;
    }

    for (i = 0U; i < BSL_KEY_COUNT; i++) {
        bsl_fdt_node_t key = bsl_fdt_child(keys, i);
        const char *name = bsl_fdt_node_name(key);
        const char *id = bsl_fdt_prop_string(key, "key-id");
        int by_id = key_slot_from_name(id);
        int by_name = key_slot_from_name(name);
        int slot = (by_id >= 0) ? by_id : by_name;

        if (slot < 0 || (by_id >= 0 && by_name >= 0 && by_id != by_name)) {
            g_bsl_last_error = BSL_ERR_KEY_NODE;
            return BSL_ERR_KEY_NODE;
        }
        if ((found & (1U << (unsigned)slot)) != 0U) {
            g_bsl_last_error = BSL_ERR_KEY_NODE;
            return BSL_ERR_KEY_NODE;
        }
        if (parse_key(key, &pins[(unsigned)slot]) != BSL_OK) {
            g_bsl_last_error = BSL_ERR_KEY_GPIO;
            return BSL_ERR_KEY_GPIO;
        }
        pins[(unsigned)slot].id = (slot == 0) ? "KEY1" : "KEY2";
        found |= 1U << (unsigned)slot;
    }
    if (found != (1U << BSL_KEY_COUNT) - 1U) {
        g_bsl_last_error = BSL_ERR_KEY_NODE;
        return BSL_ERR_KEY_NODE;
    }

    for (i = 0U; i < BSL_KEY_COUNT; i++) {
        GPIO_InitTypeDef init = {0};

        s_keys[i] = pins[i];
        port_clock_enable(s_keys[i].port);
        init.Pin = s_keys[i].pin;
        init.Mode = GPIO_MODE_INPUT;
        if (s_keys[i].bias_disable != 0U) {
            init.Pull = GPIO_NOPULL;
        } else {
            init.Pull = s_keys[i].pressed_high != 0U ? GPIO_PULLDOWN : GPIO_PULLUP;
        }
        init.Speed = GPIO_SPEED_FREQ_LOW;
        HAL_GPIO_Init(s_keys[i].port, &init);
    }

    s_ready = 1U;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

static bsl_err_t bsl_key_dev_read(unsigned *mask)
{
    unsigned value = 0U;
    unsigned i;

    if (mask == NULL) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    if (s_ready == 0U) {
        g_bsl_last_error = BSL_ERR_KEY_NOT_READY;
        return BSL_ERR_KEY_NOT_READY;
    }

    for (i = 0U; i < BSL_KEY_COUNT; i++) {
        GPIO_PinState level = HAL_GPIO_ReadPin(s_keys[i].port, s_keys[i].pin);

        if ((level == GPIO_PIN_SET) == (s_keys[i].pressed_high != 0U)) {
            value |= 1U << i;
        }
    }
    *mask = value;
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

struct bsl_key_dev {
    uint8_t present; /* 不透明句柄的占位字段；状态仍在文件级单实例里。 */
};

static struct bsl_key_dev s_bsl_key_dev = {
    0U,
};

static bsl_node_t s_bsl_key_node = {
    "key",
    &s_bsl_key_dev,
    0,
};

static void __attribute__((constructor)) bsl_key_register_node_ctor(void)
{
    bsl_key_register_node();
}

void bsl_key_register_node(void)
{
    (void)bsl_core_register_node(&s_bsl_key_node);
}

bsl_key_handle_t bsl_key_open(void)
{
    const bsl_node_t *node;

    (void)bsl_key_register_node();
    node = bsl_core_find_node("key");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (bsl_key_handle_t)node->data;
}

bsl_err_t bsl_key_handle_init(bsl_key_handle_t self)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_key_dev_init();
}

bsl_err_t bsl_key_handle_read(bsl_key_handle_t self, unsigned *mask)
{
    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    return bsl_key_dev_read(mask);
}
