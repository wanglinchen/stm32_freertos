/* 宿主机单测：fml_led 的取值序列 + fml_sn 的 UID→文本拼装。
 *
 * 为什么值得测：这两块的核心是"算出来的数"（呼吸 0→100→0、渐变锚点插值、
 * 16 位大写十六进制），上板只能看出"灯在动""SN 有 16 个字符"，算错一格
 * （比如渐变段末少一个 100，或 hex 少补一个 0）肉眼分辨不出来。
 *
 * 桩只有四个入口：bsl_led_open/init/set_level、bsl_uid_read，外加 fml_core
 * 与 fml_vfs 的注册/查找。全部在同一个文件里，不与其他组共享符号 —— 其他
 * 组要 fml_vfs 真身，这里要的是"登记了几条"。
 */

#include "ut.h"

#include "bsl_beep.h"
#include "bsl_err.h"
#include "bsl_led.h"
#include "bsl_uid.h"
#include "fml_beep.h"
#include "fml_core.h"
#include "fml_led.h"
#include "fml_sn.h"
#include "fml_vfs.h"

#include <string.h>

/* ---- 桩：bsl_led ---- */

struct bsl_led_dev {
    int unused;
};

static struct bsl_led_dev s_bsl_led;
static int s_bsl_open_calls;
static int s_bsl_init_calls;
static int s_bsl_init_rc;
static int s_bsl_level_calls;
static int s_bsl_level_rc;
static uint8_t s_bsl_r;
static uint8_t s_bsl_g;
static uint8_t s_bsl_b;
/* 逐次记录写入，用来钉住整条动画序列 */
#define LEVEL_LOG_MAX 512
static uint8_t s_log_r[LEVEL_LOG_MAX];
static uint8_t s_log_g[LEVEL_LOG_MAX];
static uint8_t s_log_b[LEVEL_LOG_MAX];

static void level_log_reset(void)
{
    s_bsl_level_calls = 0;
    s_bsl_level_rc = 0;
    memset(s_log_r, 0xFF, sizeof(s_log_r));
    memset(s_log_g, 0xFF, sizeof(s_log_g));
    memset(s_log_b, 0xFF, sizeof(s_log_b));
}

bsl_led_handle_t bsl_led_open(void)
{
    s_bsl_open_calls++;
    return &s_bsl_led;
}

bsl_err_t bsl_led_handle_init(bsl_led_handle_t self)
{
    s_bsl_init_calls++;
    if (self == &s_bsl_led) {
        return (bsl_err_t)s_bsl_init_rc;
    }
    return BSL_ERR_INVAL;
}

bsl_err_t bsl_led_handle_set_level(bsl_led_handle_t self,
                                   uint8_t red, uint8_t green, uint8_t blue)
{
    if (self != &s_bsl_led) {
        return BSL_ERR_INVAL;
    }
    if (s_bsl_level_rc != 0) {
        return (bsl_err_t)s_bsl_level_rc;
    }
    if (s_bsl_level_calls < LEVEL_LOG_MAX) {
        s_log_r[s_bsl_level_calls] = red;
        s_log_g[s_bsl_level_calls] = green;
        s_log_b[s_bsl_level_calls] = blue;
    }
    s_bsl_level_calls++;
    s_bsl_r = red;
    s_bsl_g = green;
    s_bsl_b = blue;
    return BSL_OK;
}

/* ---- 桩：bsl_uid ---- */

static int s_uid_calls;

void bsl_uid_read(uint32_t words[3])
{
    s_uid_calls++;
    words[0] = 0x0048003CU;
    words[1] = 0x31335101U;
    words[2] = 0xDEADBEEFU;
}

/* ---- 桩：bsl_beep ---- */

struct bsl_beep_dev {
    int unused;
};

static struct bsl_beep_dev s_bsl_beep;
static int s_beep_open_calls;
static int s_beep_init_calls;
static int s_beep_init_rc;
static int s_beep_set_calls;
static int s_beep_set_rc;
static int s_beep_last_on;

bsl_beep_handle_t bsl_beep_open(void)
{
    s_beep_open_calls++;
    return &s_bsl_beep;
}

bsl_err_t bsl_beep_handle_init(bsl_beep_handle_t self)
{
    s_beep_init_calls++;
    if (self == &s_bsl_beep) {
        return (bsl_err_t)s_beep_init_rc;
    }
    return BSL_ERR_INVAL;
}

bsl_err_t bsl_beep_handle_set(bsl_beep_handle_t self, int on)
{
    if (self != &s_bsl_beep) {
        return BSL_ERR_INVAL;
    }
    if (s_beep_set_rc != 0) {
        return (bsl_err_t)s_beep_set_rc;
    }
    s_beep_set_calls++;
    s_beep_last_on = (on != 0) ? 1 : 0;
    return BSL_OK;
}

/* ---- 桩：fml_core / fml_vfs ---- */

/* led/beep/sn 都会登记节点，find 得能挨个找，不能只记最后一个 */
static fml_node_t *s_nodes[8];
static unsigned s_nodes_count;
static int s_node_register_calls;

int fml_core_register_node(fml_node_t *node)
{
    unsigned i;

    s_node_register_calls++;
    for (i = 0U; i < s_nodes_count; i++) {
        if (s_nodes[i] == node) {
            return 0;
        }
    }
    if (s_nodes_count < (sizeof(s_nodes) / sizeof(s_nodes[0]))) {
        s_nodes[s_nodes_count] = node;
        s_nodes_count++;
    }
    return 0;
}

const fml_node_t *fml_core_find_node(const char *name)
{
    unsigned i;

    for (i = 0U; i < s_nodes_count; i++) {
        if (strcmp(s_nodes[i]->name, name) == 0) {
            return s_nodes[i];
        }
    }
    return 0;
}

static const fml_vfs_node_t *s_vfs_nodes[16];
static unsigned s_vfs_node_count;

int fml_vfs_register(const fml_vfs_node_t *node)
{
    if (s_vfs_node_count < (sizeof(s_vfs_nodes) / sizeof(s_vfs_nodes[0]))) {
        s_vfs_nodes[s_vfs_node_count] = node;
    }
    s_vfs_node_count++;
    return 0;
}

static const fml_vfs_node_t *find_vfs(const char *path)
{
    unsigned i;

    for (i = 0U; i < s_vfs_node_count &&
                 i < (sizeof(s_vfs_nodes) / sizeof(s_vfs_nodes[0])); i++) {
        if (strcmp(s_vfs_nodes[i]->path, path) == 0) {
            return s_vfs_nodes[i];
        }
    }
    return 0;
}

/* ---- 延时桩：只数次数、不留时间 ---- */

static unsigned s_delay_calls;
static uint32_t s_delay_last_ms;

static void delay_count(uint32_t ms)
{
    s_delay_calls++;
    s_delay_last_ms = ms;
}

/* ---- fml_sn ---- */

static void test_sn(void)
{
    char buf[32];
    const fml_vfs_node_t *node;
    const char *text;
    int calls_before;

    ut_begin("fml_sn: UID 前两个字 → 16 位大写十六进制");

    /* 构造函数已经跑过一次 sn_build，这里读的是缓存 */
    UT_EQ(s_uid_calls, 1);
    text = fml_sn_text();
    UT_STR(text, "0048003C31335101");
    UT_EQ((long)strlen(text), 16);

    /* 缓存：再读两次不再摸 UID，返回同一块缓冲 */
    calls_before = s_uid_calls;
    UT_CHECK(fml_sn_text() == text);
    (void)fml_sn_text();
    UT_EQ(s_uid_calls, calls_before);

    /* 高半字节为 0 也要补足 8 位：words[0]=0x0048003C 若漏补 0 会变成 14 字符 */
    UT_EQ((long)strlen(text), 16);

    node = find_vfs("/dev/sn/state");
    UT_CHECK(node != 0);
    if (node != 0) {
        UT_STR(node->mode, "r");
        UT_CHECK(node->write == 0);
        UT_EQ(node->read(0, 0, buf, sizeof(buf)), 0);
        UT_STR(buf, "0048003C31335101");
        /* cap 不足以放下 16 字符 + NUL：明确报错，不静默截断 */
        UT_EQ(node->read(0, 0, buf, 16), -1);
    }
}

/* ---- fml_led ---- */

static void test_led(void)
{
    fml_led_handle_t led;
    uint8_t r = 0U;
    uint8_t g = 0U;
    uint8_t b = 0U;
    unsigned i;
    int before_open;

    ut_begin("fml_led: 打开/初始化/亮度缓存");

    /* 构造期已经登记过一次；open 是幂等的，再登记一次不应改变结果 */
    before_open = s_node_register_calls;
    led = fml_led_open();
    UT_CHECK(led != 0);
    if (led == 0) {
        return;
    }
    UT_EQ(s_node_register_calls, before_open + 1);
    UT_CHECK(fml_led_open() == led);

    UT_EQ(fml_led_handle_init(led), 0);
    UT_EQ(s_bsl_open_calls, 1);
    UT_EQ(s_bsl_init_calls, 1);

    level_log_reset();
    UT_EQ(fml_led_handle_set_level(led, 10U, 20U, 30U), 0);
    UT_EQ(s_bsl_level_calls, 1);
    UT_EQ(s_bsl_r, 10);
    UT_EQ(s_bsl_g, 20);
    UT_EQ(s_bsl_b, 30);
    UT_EQ(fml_led_handle_get_level(led, &r, &g, &b), 0);
    UT_EQ(r, 10);
    UT_EQ(g, 20);
    UT_EQ(b, 30);

    /* bsl 拒绝时缓存必须保持上一次成功的值，不能"以为写进去了" */
    level_log_reset();
    s_bsl_level_rc = (int)BSL_ERR_INVAL;
    UT_EQ(fml_led_handle_set_level(led, 90U, 90U, 90U), (int)BSL_ERR_INVAL);
    s_bsl_level_rc = 0;
    UT_EQ(fml_led_handle_get_level(led, &r, &g, &b), 0);
    UT_EQ(r, 10);
    UT_EQ(g, 20);
    UT_EQ(b, 30);

    ut_begin("fml_led: 单色呼吸 0→100→0");

    for (i = 0U; i < 3U; i++) {
        unsigned k;
        unsigned step;
        int ok = 1;

        level_log_reset();
        s_delay_calls = 0U;
        fml_led_handle_breathe(led, i, delay_count);

        /* 上行 0,5,...,100 共 21 帧，下行 95,...,0 共 20 帧 */
        UT_EQ(s_bsl_level_calls, 41);
        UT_EQ(s_delay_calls, 41);
        UT_EQ(s_delay_last_ms, 20);
        for (k = 0U; k < 21U && ok != 0; k++) {
            uint8_t want = (uint8_t)(k * 5U);
            uint8_t got = (i == 0U) ? s_log_r[k] : ((i == 1U) ? s_log_g[k] : s_log_b[k]);
            uint8_t other1 = (i == 0U) ? s_log_g[k] : s_log_r[k];
            uint8_t other2 = (i == 2U) ? s_log_g[k] : s_log_b[k];

            if (got != want || other1 != 0U || other2 != 0U) {
                ok = 0;
            }
        }
        for (step = 20U; step > 0U && ok != 0; step--) {
            k = 41U - step;                    /* 第 21..40 帧 */
            if (((i == 0U) ? s_log_r[k] : ((i == 1U) ? s_log_g[k] : s_log_b[k]))
                != (uint8_t)((step - 1U) * 5U)) {
                ok = 0;
            }
        }
        UT_CHECK(ok);
    }

    /* 通道越界 / 空回调：一律不动 bsl */
    level_log_reset();
    fml_led_handle_breathe(led, 3U, delay_count);
    fml_led_handle_breathe(led, 0U, 0);
    fml_led_handle_breathe(0, 0U, delay_count);
    UT_EQ(s_bsl_level_calls, 0);

    ut_begin("fml_led: 彩灯渐变锚点与段末闭合");

    level_log_reset();
    s_delay_calls = 0U;
    fml_led_handle_gradient(led, delay_count);

    /* 6 段 × 21 帧（含每段末的锚点） */
    UT_EQ(s_bsl_level_calls, 126);
    UT_EQ(s_delay_calls, 126);
    UT_EQ(s_delay_last_ms, 30);

    {
        /* 段边界必须正好落在锚点上：20 号 = (100,100,0)，41 号 = (0,100,0) ... */
        static const uint8_t want[7][3] = {
            {100U, 0U, 0U}, {100U, 100U, 0U}, {0U, 100U, 0U}, {0U, 100U, 100U},
            {0U, 0U, 100U}, {100U, 0U, 100U}, {100U, 0U, 0U},
        };
        int ok = 1;

        for (i = 0U; i < 6U; i++) {
            unsigned idx = i * 21U;
            if (s_log_r[idx] != want[i][0] || s_log_g[idx] != want[i][1] ||
                s_log_b[idx] != want[i][2]) {
                ok = 0;
            }
        }
        /* 最后一帧收在起点色上，循环接缝不跳变 */
        if (s_log_r[125] != want[6][0] || s_log_g[125] != want[6][1] ||
            s_log_b[125] != want[6][2]) {
            ok = 0;
        }
        UT_CHECK(ok);
        /* 中点插值：红→黄第一段第 10 帧应是 (100,50,0) */
        UT_EQ(s_log_r[10], 100);
        UT_EQ(s_log_g[10], 50);
        UT_EQ(s_log_b[10], 0);
    }

    ut_begin("fml_led: 手动接管期间动画不覆盖亮度");

    level_log_reset();
    UT_EQ(fml_led_handle_set_manual_level(led, 7U, 8U, 9U), 0);
    UT_EQ(fml_led_handle_manual_active(led), 1);
    UT_EQ(s_bsl_level_calls, 1);

    level_log_reset();
    fml_led_handle_breathe(led, 0U, delay_count);
    fml_led_handle_gradient(led, delay_count);
    UT_EQ(s_bsl_level_calls, 0);
    UT_EQ(fml_led_handle_get_level(led, &r, &g, &b), 0);
    UT_EQ(r, 7);
    UT_EQ(g, 8);
    UT_EQ(b, 9);

    /* 普通 set_level 也会解除手动接管，动画随即恢复写入 */
    UT_EQ(fml_led_handle_set_level(led, 1U, 2U, 3U), 0);
    UT_EQ(fml_led_handle_manual_active(led), 0);
    level_log_reset();
    fml_led_handle_breathe(led, 0U, delay_count);
    UT_EQ(s_bsl_level_calls, 41);

    /* release 幂等；空句柄不崩 */
    UT_EQ(fml_led_handle_release_manual(led), 0);
    UT_EQ(fml_led_handle_release_manual(led), 0);
    UT_EQ(fml_led_handle_manual_active(0), 0);
    UT_EQ(fml_led_handle_release_manual(0), (int)BSL_ERR_INVAL);
    UT_EQ(fml_led_handle_set_level(0, 1U, 1U, 1U), (int)BSL_ERR_INVAL);
    UT_EQ(fml_led_handle_get_level(0, &r, &g, &b), (int)BSL_ERR_INVAL);

    ut_begin("fml_led: /dev/led 四个节点的读写");

    {
        const fml_vfs_node_t *state = find_vfs("/dev/led/state");
        const fml_vfs_node_t *red = find_vfs("/dev/led/r");
        char buf[16];

        UT_CHECK(state != 0);
        UT_CHECK(red != 0);
        if (state != 0 && red != 0) {
            UT_EQ(state->read(state->ctx, 0, buf, sizeof(buf)), 0);
            UT_STR(buf, "auto");
            UT_EQ(state->write(state->ctx, 0, "manual"), 0);
            UT_EQ(fml_led_handle_manual_active(led), 1);
            UT_EQ(state->write(state->ctx, 0, "auto"), 0);
            UT_EQ(fml_led_handle_manual_active(led), 0);
            UT_EQ(state->write(state->ctx, 0, "bogus"), -1);

            /* 通道写入：解析、夹紧 0..100，越过 100 直接拒绝 */
            UT_EQ(red->write(red->ctx, red->arg, "42"), 0);
            UT_EQ(fml_led_handle_manual_active(led), 1);
            UT_EQ(red->read(red->ctx, red->arg, buf, sizeof(buf)), 0);
            UT_STR(buf, "42");
            UT_EQ(red->write(red->ctx, red->arg, "101"), -1);
            UT_EQ(red->write(red->ctx, red->arg, "-1"), -1);
            UT_EQ(red->write(red->ctx, red->arg, ""), -1);
            /* 越界通道号：读回调自己拒绝 */
            UT_EQ(red->read(red->ctx, 3, buf, sizeof(buf)), -1);
        }
    }
}

/* ---- fml_beep ---- */

static void test_beep(void)
{
    fml_beep_handle_t beep;
    const fml_node_t *node;
    const fml_vfs_node_t *state;
    char buf[8];
    int on = -1;

    ut_begin("fml_beep: 节点自初始化钩子");

    node = fml_core_find_node("beep");
    UT_CHECK(node != 0);
    if (node == 0) {
        return;
    }
    /* fml_core_init 就是靠这个钩子把 beep 带起来的：钩子必须非空且返回 0 */
    UT_CHECK(node->init != 0);
    if (node->init != 0) {
        UT_EQ(node->init(node->data), 0);
    }
    UT_EQ(s_beep_open_calls, 1);
    UT_EQ(s_beep_init_calls, 1);

    ut_begin("fml_beep: 开关与状态缓存");

    beep = fml_beep_open();
    UT_CHECK(beep != 0);
    if (beep == 0) {
        return;
    }
    /* 句柄复用的是 init 时缓存的 bsl，不会第二次取设备 */
    UT_EQ(s_beep_open_calls, 1);

    UT_EQ(fml_beep_handle_get(beep, &on), 0);
    UT_EQ(on, 0);
    UT_EQ(fml_beep_handle_set(beep, 1), 0);
    UT_EQ(s_beep_set_calls, 1);
    UT_EQ(s_beep_last_on, 1);
    UT_EQ(fml_beep_handle_get(beep, &on), 0);
    UT_EQ(on, 1);

    /* bsl 失败时缓存保持旧值 */
    s_beep_set_rc = (int)BSL_ERR_BEEP_NOT_READY;
    UT_EQ(fml_beep_handle_set(beep, 0), (int)BSL_ERR_BEEP_NOT_READY);
    s_beep_set_rc = 0;
    UT_EQ(fml_beep_handle_get(beep, &on), 0);
    UT_EQ(on, 1);

    /* 非 0 非 1 的入参按"开"归一 */
    UT_EQ(fml_beep_handle_set(beep, 7), 0);
    UT_EQ(s_beep_last_on, 1);
    UT_EQ(fml_beep_handle_set(beep, -2), 0);
    UT_EQ(s_beep_last_on, 1);

    UT_EQ(fml_beep_handle_set(0, 1), (int)BSL_ERR_INVAL);
    UT_EQ(fml_beep_handle_get(0, &on), (int)BSL_ERR_INVAL);
    UT_EQ(fml_beep_handle_get(beep, 0), (int)BSL_ERR_INVAL);

    ut_begin("fml_beep: /dev/beep/state 只认 0/1");

    state = find_vfs("/dev/beep/state");
    UT_CHECK(state != 0);
    if (state != 0) {
        UT_EQ(state->read(state->ctx, 0, buf, sizeof(buf)), 0);
        UT_STR(buf, "1");
        UT_EQ(state->write(state->ctx, 0, "0"), 0);
        UT_EQ(s_beep_last_on, 0);
        UT_EQ(state->read(state->ctx, 0, buf, sizeof(buf)), 0);
        UT_STR(buf, "0");
        UT_EQ(state->write(state->ctx, 0, "1"), 0);
        UT_EQ(s_beep_last_on, 1);
        /* 2 / -1 / 空 都算越界，不静默夹紧 */
        UT_EQ(state->write(state->ctx, 0, "2"), -1);
        UT_EQ(state->write(state->ctx, 0, "-1"), -1);
        UT_EQ(state->write(state->ctx, 0, ""), -1);
        UT_EQ(s_beep_last_on, 1);
    }
}

void test_fml_hmi(void)
{
    test_sn();
    test_led();
    test_beep();
}