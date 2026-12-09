/* 电容键功能层：fml_tpad.c
 * 在 bsl_tpad 的原始充电 tick 上做三件事：
 *   1) 上电取 5 次中值定基线，并判基线是否落在合理窗口（J78 未盖 / 焊盘开路 / 短路）；
 *   2) 每次采样按相对基线的增量判"按下"，档位只有按/不按，不做悬停或接近；
 *   3) 未按下时按 1/32 慢跟踪基线吸收温漂，基线偏高则一次采样直接拉下来。
 * 业务动作（亮屏、提示音）不在这里。
 */

#include "fml_tpad.h"
#include "fml_vfs.h"

#include "bsl_tpad.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs_util.h"

#include <stdint.h>

/* 基线合理窗口（10 MHz 时基的 tick 数）：
 *   下限 50 ≈ 5 µs，再短说明感应焊盘被短路或时基没在跑；
 *   上限 400000 ≈ 40 ms，再长说明焊盘开路或 J78 跳帽没盖。
 * 正常值通常在 100–2000 之间（约 10–200 µs）。 */
#define FML_TPAD_VALID_MIN 50U
#define FML_TPAD_VALID_MAX 400000U
/* 慢跟踪：未按下时按 1/32 一步跟；偏到半个基线才一次拉正，避免锚死。 */
#define FML_TPAD_TRACK_SHIFT 5
#define FML_TPAD_INIT_SAMPLES 5U

struct fml_tpad_dev {
    bsl_tpad_handle_t bsl;
    uint32_t baseline;
    uint32_t last_raw;
    uint8_t pressed;
    uint8_t ready;
    uint8_t busy;
};

static struct fml_tpad_dev s_fml_tpad_dev = {
    0, 0U, 0U, 0U, 0U, 0U,
};

static void tpad_log_u32(uint8_t level, const char *msg, uint32_t value)
{
    char line[96];
    char num[12];
    unsigned n = 0U;
    unsigned i = 0U;

    if (fml_vfs_util_u32(num, sizeof(num), value) != 0) {
        return;
    }
    while (msg[i] != '\0' && n + 1U < sizeof(line)) {
        line[n++] = msg[i++];
    }
    i = 0U;
    while (num[i] != '\0' && n + 1U < sizeof(line)) {
        line[n++] = num[i++];
    }
    line[n] = '\0';
    fml_log_mod_puts(level, FML_LOG_SUB_HMI, line);
}

static const char *tpad_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_TPAD_NODE:
        return "node/channel/discharge missing or invalid";
    case (int)BSL_ERR_TPAD_GPIO:
        return "gpios or timer phandle not TIM2_CH1/PA5";
    case (int)BSL_ERR_TPAD_TIMEOUT:
        return "capture timeout: pad open or shorted";
    case (int)BSL_ERR_TPAD_RANGE:
        return "baseline out of window: J78 jumper open?";
    case (int)BSL_ERR_TPAD_NOT_READY:
        return "not initialized";
    default:
        return "init failed";
    }
}

static int fml_tpad_dev_init(fml_tpad_handle_t self)
{
    uint32_t samples[FML_TPAD_INIT_SAMPLES];
    uint32_t tmp;
    unsigned i;
    unsigned j;
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_tpad_open();
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_tpad_handle_init(self->bsl);
    if (rc != (int)BSL_OK) {
        return rc;
    }

    for (i = 0U; i < FML_TPAD_INIT_SAMPLES; i++) {
        rc = (int)bsl_tpad_handle_sample(self->bsl, &samples[i]);
        if (rc != (int)BSL_OK) {
            return rc;
        }
    }
    /* 取中值而不是均值：单次读数会被调度切走和上一次残留电荷带偏，
     * 一旦偏到高侧，均值会把基线整体抬高，之后所有"接近"都判不出来。 */
    for (i = 1U; i < FML_TPAD_INIT_SAMPLES; i++) {
        tmp = samples[i];
        j = i;
        while (j > 0U && samples[j - 1U] > tmp) {
            samples[j] = samples[j - 1U];
            j--;
        }
        samples[j] = tmp;
    }
    tmp = samples[FML_TPAD_INIT_SAMPLES / 2U];
    if (tmp < FML_TPAD_VALID_MIN || tmp > FML_TPAD_VALID_MAX) {
        return (int)BSL_ERR_TPAD_RANGE;
    }

    self->baseline = tmp;
    self->last_raw = tmp;
    self->pressed = 0U;
    self->busy = 0U;
    self->ready = 1U;
    return (int)BSL_OK;
}

/* 一次采样 + 基线跟踪；返回 bsl 码。 */
static int fml_tpad_dev_update(fml_tpad_handle_t self, uint32_t *raw_out)
{
    uint32_t raw = 0U;
    uint32_t baseline;
    uint32_t delta;
    int rc;

    if (self == 0 || self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->ready == 0U) {
        return (int)BSL_ERR_TPAD_NOT_READY;
    }
    /* 采样要 1–20 ms 放电，不放临界区；用忙标志挡住并发读，
     * 否则两个调用方会把同一次充电的 CCR1 读成两个不同的值。 */
    if (self->busy != 0U) {
        return (int)BSL_ERR_IO;
    }

    self->busy = 1U;
    rc = (int)bsl_tpad_handle_sample(self->bsl, &raw);
    if (rc != (int)BSL_OK) {
        self->busy = 0U;
        return rc;
    }

    baseline = self->baseline;
    delta = (raw > baseline) ? (raw - baseline) : 0U;

    /* 按下判定：增量到 65 tick 置位、回落到 32 tick 以内才释放（中间留滞回，
     * 免得手指松一半就抖成两次短按）。两个门限都是绝对 tick 数，见头文件实测值。 */
    if (self->pressed != 0U) {
        if (delta <= FML_TPAD_RELEASE_DELTA) {
            self->pressed = 0U;
        }
    } else if (delta >= FML_TPAD_PRESS_DELTA) {
        self->pressed = 1U;
    }

    /* 基线只在未按下时跟：按下时 raw 整体抬高，此时学基线等于把按压抹掉。 */
    if (self->pressed == 0U) {
        int32_t diff = (int32_t)raw - (int32_t)baseline;
        int32_t step;

        if (diff < 0 && -diff > (int32_t)(baseline / 2U)) {
            /* 基线整体错位（上电那 5 次读数被残留电荷带偏，差值到不了门限，
             * 键就成了死键——现场出现过 baseline 536 / 静止 49 的那一版）。
             * 只有差到"半个基线"这种量级才一次拉正；小幅低侧偏差交给慢跟，
             * 否则一次低噪声采样（曾出现 542 → 485）会把基线锚死在低处，
             * 静止增量被抬到 57 tick，离按下门限只剩 8 tick。 */
            self->baseline = raw;
        } else {
            /* 其余样本一律 1/32 慢跟，上下都跟；至少走 1 tick 保证收敛，
             * 单点毛刺在一步里只挪 1–2 tick，不会把基线带走。 */
            step = diff / (int32_t)(1U << FML_TPAD_TRACK_SHIFT);
            if (step == 0 && diff != 0) {
                step = (diff > 0) ? 1 : -1;
            }
            self->baseline = (uint32_t)((int32_t)baseline + step);
        }
    }
    self->busy = 0U;
    self->last_raw = raw;

    if (raw_out != NULL) {
        *raw_out = raw;
    }
    return (int)BSL_OK;
}

/* ---- VFS 节点：/dev/tpad/state（按下判定）、/dev/tpad/raw、/dev/tpad/baseline ---- */

/* 只读缓存，不在这里引发新采样：采样归 key 任务的 60 ms 节拍，shell 读节点
 * 若也去抢一次充电，会和它撞上 busy 标志（实测约 12% 的读回率变成 EIO），
 * 现场反而看不到真实状态。缓存刷新延迟最多 60 ms，对诊断足够。 */
static int fml_tpad_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_tpad_handle_t self = (fml_tpad_handle_t)ctx;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }
    switch (arg) {
    case 0:
        return fml_vfs_util_u32(buf, cap, self->last_raw);
    case 1:
        return fml_vfs_util_u32(buf, cap, self->baseline);
    case 2:
        return fml_vfs_util_u32(buf, cap, (uint32_t)self->pressed);
    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_tpad_vfs_nodes[] = {
    {"/dev/tpad/state", "r", "pressed 0|1",
     fml_tpad_vfs_read, 0,
     &s_fml_tpad_dev, 2, 13},
    {"/dev/tpad/raw", "r", "raw charge ticks",
     fml_tpad_vfs_read, 0,
     &s_fml_tpad_dev, 0, 14},
    {"/dev/tpad/baseline", "r", "baseline ticks",
     fml_tpad_vfs_read, 0,
     &s_fml_tpad_dev, 1, 15},
};

static void __attribute__((constructor)) fml_tpad_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_tpad_vfs_nodes) /
                               sizeof(s_fml_tpad_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_tpad_vfs_nodes[i]);
    }
}

/* 自初始化钩子：早先 main() 直接调 fml_tpad_selftest()，于是 tpad 想被裁掉
 * 就得改 main。自检失败只打日志（单颗非接触键异常不该把整机判成启动失败），
 * 所以这里返回 0，失败计数靠日志看。 */
static int fml_tpad_node_init(void *data)
{
    (void)data;
    (void)fml_tpad_selftest();
    return 0;
}

static fml_node_t s_fml_tpad_node = {
    "tpad",
    &s_fml_tpad_dev,
    fml_tpad_node_init,
    0,
};

static void __attribute__((constructor)) fml_tpad_register_node_ctor(void)
{
    fml_tpad_register_node();
}

fml_tpad_handle_t fml_tpad_open(void)
{
    const fml_node_t *node;

    fml_tpad_register_node();
    node = fml_core_find_node("tpad");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_tpad_handle_t)node->data;
}

int fml_tpad_handle_init(fml_tpad_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_tpad_dev_init(self);
}

int fml_tpad_handle_read(fml_tpad_handle_t self, uint32_t *raw, int *pressed)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = fml_tpad_dev_update(self, raw);
    if (rc == (int)BSL_OK && pressed != NULL) {
        *pressed = (int)self->pressed;
    }
    return rc;
}

void fml_tpad_register_node(void)
{
    (void)fml_core_register_node(&s_fml_tpad_node);
}

int fml_tpad_selftest(void)
{
    fml_tpad_handle_t self = fml_tpad_open();
    int rc = fml_tpad_handle_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_HMI, tpad_err_text(rc));
        return rc;
    }
    tpad_log_u32(FML_LOG_LEVEL_INFO, "baseline ticks:", s_fml_tpad_dev.baseline);
    return 0;
}
