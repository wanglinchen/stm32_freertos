/* 功能层按键事件：fml_key.c
 * 从 bsl_key 读两键原始电平，做 100 ms 消抖并输出短按/长按/双键组合事件。
 * 不包含 Home、息屏、消音、锁屏等业务含义；这些在 apl_key。
 */

#include "fml_key.h"
#include "fml_vfs.h"

#include "bsl_key.h"

#include "fml_vfs_util.h"

#include <stdint.h>

typedef struct {
    uint8_t raw;
    uint8_t stable;
    uint8_t long_sent;
    uint8_t suppressed; /* 双键组合期间压掉单键短按/长按 */
    uint32_t raw_change_ms;
    uint32_t pressed_ms;
} key_state_t;

typedef struct {
    uint8_t active;
    uint8_t emitted;
    uint32_t start_ms;
} combo_state_t;

struct fml_key_dev {
    bsl_key_handle_t bsl;
    key_state_t key[BSL_KEY_COUNT];
    combo_state_t combo;
    uint8_t initialized;
};

static int fml_key_dev_init(fml_key_handle_t self);
static int fml_key_dev_poll(fml_key_handle_t self,
                            uint32_t now_ms,
                            fml_key_event_t *events,
                            unsigned max);

static struct fml_key_dev s_fml_key_dev = {
    0,
    {{0U, 0U, 0U, 0U, 0U, 0U}, {0U, 0U, 0U, 0U, 0U, 0U}},
    {0U, 0U, 0U},
    0U,
};

static void key_state_reset(key_state_t *key, int pressed, uint32_t now_ms)
{
    key->raw = (uint8_t)(pressed != 0);
    key->stable = key->raw;
    key->long_sent = 0U;
    key->suppressed = 0U;
    key->raw_change_ms = now_ms;
    key->pressed_ms = now_ms;
}

static unsigned push_event(fml_key_event_t *events,
                           unsigned max,
                           unsigned count,
                           fml_key_event_t event)
{
    /*
     * 越界后不再加计数：返回值就是调用方要遍历的事件个数，若在 max 之外
     * 仍 +1，apl_key 的 events[FML_KEY_EVENT_MAX] 会被读越界。现在真实
     * 路径最多 2 个事件（双松 / 一松一长按），刚好等于上限；一旦新增事件
     * 类型，这里夹紧就能把「丢事件」变成可观测的返回值不足，而不是栈越界。
     */
    if (count < max) {
        events[count] = event;
        count++;
    }
    return count;
}

static void update_key(key_state_t *key, int raw, uint32_t now_ms)
{
    uint8_t level = (uint8_t)(raw != 0);

    if (key->raw != level) {
        key->raw = level;
        key->raw_change_ms = now_ms;
        if (level != 0U) {
            /*
             * 按下沿立刻起算。消抖管的是“认电平”，不是“认按压”：若等 stable
             * 才记时刻，短于消抖窗的轻触在松手时 stable 仍为 0，整次按压会被
             * 当成“从未按下”，60~90 ms 的正常轻触就这么丢了。
             */
            key->pressed_ms = now_ms;
            key->long_sent = 0U;
            key->suppressed = 0U;
        }
    }
    if (key->raw != key->stable &&
        (uint32_t)(now_ms - key->raw_change_ms) >= FML_KEY_DEBOUNCE_MS) {
        key->stable = key->raw;
    }
}

/*
 * 一次按压的结算点。
 *
 * 稳定按住过的（stable 曾经为 1）在消抖后的松开沿结算，保留原有的松开消抖
 * 抗噪；没等到消抖就松开的轻触在原始松开沿结算。held_ms 只用来跟
 * FML_KEY_TAP_MIN_MS 比大小，短按/长按/组合的判据都另有其门，所以这里不必
 * 精确到毫秒，也不会把“稳定按住”的 100 ms 消抖尾巴算成一次误判。
 */
static void settle_press(key_state_t *key,
                         fml_key_event_t short_event,
                         uint32_t now_ms,
                         fml_key_event_t *events,
                         unsigned max,
                         unsigned *count)
{
    uint32_t held_ms = (uint32_t)(now_ms - key->pressed_ms);

    if (key->long_sent == 0U && key->suppressed == 0U &&
        held_ms >= FML_KEY_TAP_MIN_MS) {
        *count = push_event(events, max, *count, short_event);
    }
    key->long_sent = 0U;
    key->suppressed = 0U;
}

/* 单键一拍：更新电平，并在“这一拍刚好松开”时结算一次按压。 */
static void poll_one_key(key_state_t *key,
                         int raw,
                         uint32_t now_ms,
                         fml_key_event_t short_event,
                         fml_key_event_t *events,
                         unsigned max,
                         unsigned *count)
{
    uint8_t raw_was = key->raw;
    uint8_t stable_was = key->stable;

    update_key(key, raw, now_ms);

    /*
     * 两个入口都收敛到“raw 与 stable 同时为 0”这一状态：
     *   - 稳定按住后松开：stable_was=1 → stable 落到 0；
     *   - 轻触：raw_was=1 → raw 落到 0，而 stable 从头到尾是 0。
     * 按下过程中的单点低电平毛刺不满足（stable 仍为 1），因此不会误结算。
     */
    if (key->raw == 0U && key->stable == 0U &&
        (raw_was != 0U || stable_was != 0U)) {
        settle_press(key, short_event, now_ms, events, max, count);
    }
}

static int fml_key_dev_init(fml_key_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_key_open();
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_key_handle_init(self->bsl);
    if (rc != (int)BSL_OK) {
        return rc;
    }

    self->key[0].raw = 0U;
    self->key[0].stable = 0U;
    self->key[1].raw = 0U;
    self->key[1].stable = 0U;
    self->key[0].long_sent = 0U;
    self->key[1].long_sent = 0U;
    self->key[0].suppressed = 0U;
    self->key[1].suppressed = 0U;
    self->key[0].raw_change_ms = 0U;
    self->key[1].raw_change_ms = 0U;
    self->key[0].pressed_ms = 0U;
    self->key[1].pressed_ms = 0U;
    self->combo.active = 0U;
    self->combo.emitted = 0U;
    self->combo.start_ms = 0U;
    self->initialized = 0U;
    return (int)BSL_OK;
}

static int fml_key_dev_poll(fml_key_handle_t self,
                            uint32_t now_ms,
                            fml_key_event_t *events,
                            unsigned max)
{
    unsigned mask = 0U;
    unsigned count = 0U;
    int raw1;
    int raw2;
    int rc;

    if (self == 0 || self->bsl == 0 || events == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (max == 0U) {
        return 0;
    }

    rc = (int)bsl_key_handle_read(self->bsl, &mask);
    if (rc != (int)BSL_OK) {
        return rc;
    }
    raw1 = (mask & BSL_KEY_MASK_KEY1) != 0U;
    raw2 = (mask & BSL_KEY_MASK_KEY2) != 0U;

    if (self->initialized == 0U) {
        key_state_reset(&self->key[0], raw1, now_ms);
        key_state_reset(&self->key[1], raw2, now_ms);
        self->initialized = 1U;
        return 0;
    }

    {
        key_state_t *k1 = &self->key[0];
        key_state_t *k2 = &self->key[1];

        poll_one_key(k1, raw1, now_ms, FML_KEY_EVENT_KEY1_SHORT,
                     events, max, &count);
        poll_one_key(k2, raw2, now_ms, FML_KEY_EVENT_KEY2_SHORT,
                     events, max, &count);

        /* 双键组合优先：两键都按住时先压掉单键长按，满 5 s 只发一次组合。
         * 任何一键松开就撤销组合候选；组合候选期间松开也不补发短按。 */
        if (k1->stable != 0U && k2->stable != 0U) {
            if (self->combo.active == 0U) {
                self->combo.active = 1U;
                self->combo.emitted = 0U;
                self->combo.start_ms = now_ms;
                k1->suppressed = 1U;
                k2->suppressed = 1U;
            }
            if (self->combo.emitted == 0U &&
                (uint32_t)(now_ms - self->combo.start_ms) >= FML_KEY_COMBO_MS) {
                count = push_event(events, max, count, FML_KEY_EVENT_COMBO);
                self->combo.emitted = 1U;
            }
        } else {
            self->combo.active = 0U;
            self->combo.emitted = 0U;
        }

        if (k1->stable != 0U && k1->suppressed == 0U && k1->long_sent == 0U &&
            (uint32_t)(now_ms - k1->pressed_ms) >= FML_KEY_LONG_MS) {
            count = push_event(events, max, count, FML_KEY_EVENT_KEY1_LONG);
            k1->long_sent = 1U;
        }
        if (k2->stable != 0U && k2->suppressed == 0U && k2->long_sent == 0U &&
            (uint32_t)(now_ms - k2->pressed_ms) >= FML_KEY_LONG_MS) {
            count = push_event(events, max, count, FML_KEY_EVENT_KEY2_LONG);
            k2->long_sent = 1U;
        }
    }

    return (int)count;
}

static fml_node_t s_fml_key_node = {
    "key",
    &s_fml_key_dev,
    0,   /* 同 led：由 apl_key 任务初始化，这里不自初始化 */
    0,
};

static void __attribute__((constructor)) fml_key_register_node_ctor(void)
{
    fml_key_register_node();
}

fml_key_handle_t fml_key_open(void)
{
    const fml_node_t *node;

    fml_key_register_node();
    node = fml_core_find_node("key");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_key_handle_t)node->data;
}

int fml_key_handle_init(fml_key_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_key_dev_init(self);
}

int fml_key_handle_poll(fml_key_handle_t self,
                        uint32_t now_ms,
                        fml_key_event_t *events,
                        unsigned max)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_key_dev_poll(self, now_ms, events, max);
}

void fml_key_register_node(void)
{
    (void)fml_core_register_node(&s_fml_key_node);
}

/* ---- /dev/key VFS 节点：由 key 模块自己创建并注册 ---- */

static int fml_key_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    static const unsigned s_masks[] = {
        BSL_KEY_MASK_KEY1,
        BSL_KEY_MASK_KEY2,
    };
    fml_key_handle_t self = (fml_key_handle_t)ctx;
    unsigned mask = 0U;
    int pressed;

    if (self == 0 || self->bsl == 0 || arg < 0 ||
        arg >= (int)(sizeof(s_masks) / sizeof(s_masks[0]))) {
        return -1;
    }
    if (bsl_key_handle_read(self->bsl, &mask) != BSL_OK) {
        return -1;
    }
    pressed = ((mask & s_masks[arg]) != 0U) ? 1 : 0;
    return fml_vfs_util_u32(buf, cap, (uint32_t)pressed);
}

static const fml_vfs_node_t s_fml_key_vfs_nodes[] = {
    {"/dev/key/key1/state", "r", "KEY1 0|1",
     fml_key_vfs_read, 0,
     &s_fml_key_dev, 0, 5},
    {"/dev/key/key2/state", "r", "KEY2 0|1",
     fml_key_vfs_read, 0,
     &s_fml_key_dev, 1, 6},
};

static void __attribute__((constructor)) fml_key_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_key_vfs_nodes) /
                               sizeof(s_fml_key_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_key_vfs_nodes[i]);
    }
}
