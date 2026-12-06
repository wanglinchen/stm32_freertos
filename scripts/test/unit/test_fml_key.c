/* fml_key 宿主机单元测试：把 bsl_key 换成"由用例直接写 mask"的桩，
 * 时间由 now_ms 参数注入，于是消抖 / 短按 / 长按 / 组合这套状态机
 * 可以完全在 PC 上按毫秒推演，不必插板子按物理按键。
 *
 * 桩只提供 fml_key.c 实际引用的符号（bsl_key_* / fml_core_* / fml_vfs_register），
 * 被测源码零改动。
 *
 * 注意：状态机内部存的是上一次的 now_ms 与各时间戳，时钟只能单调增。
 * 每个用例用 key_reset_state() 抬高了一个独立的时间基（s_base），
 * 用例内的时间点都写成 AT(x) = s_base + x。
 */
#include "ut.h"

#include "bsl_key.h"
#include "fml_core.h"
#include "fml_key.h"
#include "fml_vfs.h"

/* ---- 被测代码依赖的桩 ---- */

/* 只有一个 bsl_key 句柄，内容无所谓：真实实现里的字段本用例用不到。 */
struct bsl_key_dev {
    int reserved;
};

static struct bsl_key_dev s_bsl_key_dev;
static unsigned s_mask;      /* 用例写入的原始电平 */
static int s_read_rc;        /* 让用例模拟读失败 */

bsl_key_handle_t bsl_key_open(void)
{
    return &s_bsl_key_dev;
}

bsl_err_t bsl_key_handle_init(bsl_key_handle_t self)
{
    return (self == &s_bsl_key_dev) ? BSL_OK : BSL_ERR_INVAL;
}

bsl_err_t bsl_key_handle_read(bsl_key_handle_t self, unsigned *mask)
{
    (void)self;
    if (mask == 0) {
        return BSL_ERR_INVAL;
    }
    if (s_read_rc != 0) {
        return BSL_ERR_INVAL;
    }
    *mask = s_mask;
    return BSL_OK;
}

void bsl_key_register_node(void) { }

/* fml_core 的节点表：fml_key_open() 靠它拿句柄。 */
#define UT_NODE_MAX 2U
static fml_node_t *s_nodes[UT_NODE_MAX];
static unsigned s_node_count;

int fml_core_register_node(fml_node_t *node)
{
    unsigned i;

    if (node == 0) {
        return 1;
    }
    for (i = 0U; i < s_node_count; i++) {
        if (s_nodes[i] == node) {
            return 1;
        }
    }
    if (s_node_count >= UT_NODE_MAX) {
        return 1;
    }
    s_nodes[s_node_count++] = node;
    return 0;
}

const fml_node_t *fml_core_find_node(const char *name)
{
    unsigned i;

    for (i = 0U; i < s_node_count; i++) {
        if (s_nodes[i]->name != 0 && ut_str_eq(s_nodes[i]->name, name) != 0) {
            return s_nodes[i];
        }
    }
    return 0;
}

int fml_vfs_register(const fml_vfs_node_t *node)
{
    (void)node;
    return 0;
}

/* ---- 用例 ---- */

static fml_key_handle_t s_key;
static fml_key_event_t s_ev[4];
static uint32_t s_base;

#define AT(x) (s_base + (uint32_t)(x))

/* 一次 poll 的简写：写电平 → 推进时钟 → 返回事件个数。 */
static int poll_at(uint32_t now_ms, unsigned mask)
{
    s_mask = mask;
    return fml_key_handle_poll(s_key, now_ms, s_ev, 4U);
}

/* 每个用例的起点：时间基前推 1e6 ms（远大于任何用例跨度），
 * 再把两键松开后推进两拍消抖，把上一用例的状态彻底结算干净。 */
static void key_reset_state(void)
{
    s_base += 1000000U;
    (void)poll_at(AT(0), 0U);
    (void)poll_at(AT(110), 0U);
    (void)poll_at(AT(220), 0U);
    s_base += 1000U;
}

static void test_open_and_init(void)
{
    ut_begin("参数与初始化");
    key_reset_state();

    UT_EQ(fml_key_handle_init(0), (long)BSL_ERR_INVAL);
    UT_EQ(fml_key_handle_poll(0, AT(0), s_ev, 4U), (long)BSL_ERR_INVAL);
    UT_EQ(fml_key_handle_poll(s_key, AT(0), 0, 4U), (long)BSL_ERR_INVAL);
    UT_EQ(poll_at(AT(0), 0U), 0L);

    /* max=0 时直接返回 0，不读硬件、不报错。 */
    s_mask = BSL_KEY_MASK_KEY1;
    UT_EQ(fml_key_handle_poll(s_key, AT(0), s_ev, 0U), 0L);

    /* 硬件读失败要原样上抛，不能吞成"没有事件"。 */
    s_read_rc = 1;
    UT_EQ(poll_at(AT(10), 0U) < 0, 1L);
    s_read_rc = 0;
}

/* 短于 FML_KEY_TAP_MIN_MS(40) 的按压不算一次短按。 */
static void test_tap_too_short(void)
{
    ut_begin("短按下限：不足 40 ms 不算");
    key_reset_state();

    UT_EQ(poll_at(AT(10), BSL_KEY_MASK_KEY1), 0L);
    UT_EQ(poll_at(AT(30), 0U), 0L);
}

/* 40 ms 以上的轻触：没等满消抖窗就松手，也要结算成短按（原始松开沿）。 */
static void test_tap_short_ok(void)
{
    ut_begin("轻触：未到消抖就松开也结算成短按");
    key_reset_state();

    UT_EQ(poll_at(AT(10), BSL_KEY_MASK_KEY1), 0L);
    UT_EQ(poll_at(AT(60), 0U), 1L);
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY1_SHORT);

    /* KEY2 走同一条路，事件码不能串。 */
    UT_EQ(poll_at(AT(1010), BSL_KEY_MASK_KEY2), 0L);
    UT_EQ(poll_at(AT(1060), 0U), 1L);
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY2_SHORT);
}

/* 稳定按住（越过 100 ms 消抖）后松开：在消抖后的松开沿结算，且只结算一次。 */
static void test_hold_then_release(void)
{
    ut_begin("稳定按住后松开：在消抖后的松开沿结算一次");
    key_reset_state();

    UT_EQ(poll_at(AT(10), BSL_KEY_MASK_KEY1), 0L);
    UT_EQ(poll_at(AT(110), BSL_KEY_MASK_KEY1), 0L);  /* stable 落到 1 */
    UT_EQ(poll_at(AT(200), 0U), 0L);                 /* raw 松开，stable 还在消抖 */
    UT_EQ(poll_at(AT(300), 0U), 1L);                 /* stable 落 0 → 结算 */
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY1_SHORT);
    UT_EQ(poll_at(AT(310), 0U), 0L);                 /* 不重复结算 */
}

/* 长按：满 2000 ms 发一次，之后按住不再发；松开也不再补短按。 */
static void test_long_press(void)
{
    ut_begin("长按：2000 ms 发一次，按住不重复，松开不补短按");
    key_reset_state();

    UT_EQ(poll_at(AT(10), BSL_KEY_MASK_KEY1), 0L);
    UT_EQ(poll_at(AT(110), BSL_KEY_MASK_KEY1), 0L);
    UT_EQ(poll_at(AT(2009), BSL_KEY_MASK_KEY1), 0L); /* 差 1 ms 不算 */
    UT_EQ(poll_at(AT(2010), BSL_KEY_MASK_KEY1), 1L);
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY1_LONG);
    UT_EQ(poll_at(AT(3000), BSL_KEY_MASK_KEY1), 0L);  /* 不重复发 */
    UT_EQ(poll_at(AT(3100), 0U), 0L);                 /* 松开：long_sent 已结算，不补短按 */
    UT_EQ(poll_at(AT(3200), 0U), 0L);
}

/* 双键组合：满 5000 ms 只发一次，期间两键的长按都被压掉，松开不补短按。 */
static void test_combo(void)
{
    ut_begin("双键组合：5000 ms 发一次并压掉单键长按");
    const unsigned both = BSL_KEY_MASK_KEY1 | BSL_KEY_MASK_KEY2;

    key_reset_state();

    UT_EQ(poll_at(AT(10), both), 0L);
    UT_EQ(poll_at(AT(110), both), 0L);          /* 两键都 stable → 组合候选起算 */
    UT_EQ(poll_at(AT(2110), both), 0L);         /* 早已过 2 s：单键长按必须被压掉 */
    UT_EQ(poll_at(AT(5109), both), 0L);         /* 差 1 ms 不算 */
    UT_EQ(poll_at(AT(5110), both), 1L);
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_COMBO);
    UT_EQ(poll_at(AT(5200), both), 0L);         /* 只发一次 */
    UT_EQ(poll_at(AT(5210), 0U), 0L);           /* 松开，stable 还在消抖 */
    UT_EQ(poll_at(AT(5310), 0U), 0L);           /* 结算点：被 suppressed 压掉，不补短按 */
    UT_EQ(poll_at(AT(5410), 0U), 0L);
}

/* 组合中途松开一键：候选撤销，且整段按压按"组合候选"处理 ——
 * 剩下的那一键也不会记成一次长按/短按（suppressed 要到下一次按下沿才清），
 * 松手后重新按才恢复正常语义。 */
static void test_combo_aborted(void)
{
    ut_begin("组合中途松开：候选撤销，整段不补发单键事件");
    const unsigned both = BSL_KEY_MASK_KEY1 | BSL_KEY_MASK_KEY2;

    key_reset_state();

    UT_EQ(poll_at(AT(10), both), 0L);
    UT_EQ(poll_at(AT(110), both), 0L);               /* 组合候选成立 */
    UT_EQ(poll_at(AT(200), BSL_KEY_MASK_KEY1), 0L);  /* 松开 KEY2 */
    UT_EQ(poll_at(AT(300), BSL_KEY_MASK_KEY1), 0L);  /* KEY2 的 stable 落 0，候选撤销 */
    UT_EQ(poll_at(AT(5200), BSL_KEY_MASK_KEY1), 0L); /* 已过 5 s：不补发组合，也不发长按 */
    UT_EQ(poll_at(AT(5300), 0U), 0L);                /* 松开：suppressed 压掉，不补短按 */
    UT_EQ(poll_at(AT(5400), 0U), 0L);

    /* 重新按一次：一切照常。 */
    UT_EQ(poll_at(AT(5500), BSL_KEY_MASK_KEY1), 0L);
    UT_EQ(poll_at(AT(7600), BSL_KEY_MASK_KEY1), 1L);
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY1_LONG);
}

/* 双松（都还没到消抖就一起松）：一拍里结算出两个短按；
 * 事件数组不够大时不越界，返回值夹在 max 上。 */
static void test_event_clamp(void)
{
    ut_begin("双松一拍两个短按；max 不足时夹紧不越界");
    const unsigned both = BSL_KEY_MASK_KEY1 | BSL_KEY_MASK_KEY2;

    key_reset_state();

    UT_EQ(poll_at(AT(10), both), 0L);
    UT_EQ(poll_at(AT(60), 0U), 2L);
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY1_SHORT);
    UT_EQ(s_ev[1], (long)FML_KEY_EVENT_KEY2_SHORT);

    key_reset_state();
    UT_EQ(poll_at(AT(10), both), 0L);
    s_mask = 0U;
    UT_EQ(fml_key_handle_poll(s_key, AT(60), s_ev, 1U), 1L); /* max=1 → 只给一个 */
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY1_SHORT);
}

/* 按住时的一次电平毛刺不该结算成短按，也不该把长按计时算错。 */
static void test_glitch_ignored(void)
{
    ut_begin("按住期间的毛刺不结算成短按");
    key_reset_state();

    UT_EQ(poll_at(AT(10), BSL_KEY_MASK_KEY1), 0L);
    UT_EQ(poll_at(AT(110), BSL_KEY_MASK_KEY1), 0L);  /* stable=1 */
    UT_EQ(poll_at(AT(120), 0U), 0L);                 /* 单点毛刺：raw 落 0，stable 仍 1 */
    UT_EQ(poll_at(AT(130), BSL_KEY_MASK_KEY1), 0L);  /* 立刻恢复：按下沿重起算 */
    UT_EQ(poll_at(AT(2129), BSL_KEY_MASK_KEY1), 0L); /* 差 1 ms 不算长按 */
    UT_EQ(poll_at(AT(2130), BSL_KEY_MASK_KEY1), 1L);
    UT_EQ(s_ev[0], (long)FML_KEY_EVENT_KEY1_LONG);
}

void test_fml_key(void)
{
    s_key = fml_key_open();
    UT_CHECK(s_key != 0);
    UT_EQ(fml_key_handle_init(s_key), 0L);

    test_open_and_init();
    test_tap_too_short();
    test_tap_short_ok();
    test_hold_then_release();
    test_long_press();
    test_combo();
    test_combo_aborted();
    test_event_clamp();
    test_glitch_ignored();
}