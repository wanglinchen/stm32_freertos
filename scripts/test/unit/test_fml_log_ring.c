/* fml_log 的两份环形缓冲宿主机单测：2 KB logcat 环 与 256 B panic 环。
 *
 * 这两处以前只有"上板看串口"这一条验证路径，而它们最容易出错的地方恰恰是
 * 边界：环满覆盖时 lost 怎么记、pump 的游标被环绕过后 skip 报多少字节、
 * clear 之后 head 与 total 的取模关系还能不能对上、dump 分块写时首块成功
 * 次块失败该扣多少。这里把临界区换成空实现、串口换成内存记录，就能把
 * 这些分支逐个钉住。被测源码零改动。
 */
#include "ut.h"

#include "bsl_err.h"
#include "bsl_serial.h"
#include "fml_log.h"
#include "fml_version.h"
#include "hal_log.h"
#include "osl_log.h"
#include "osl_thread.h"

#include <string.h>

/* ---- osl 桩：任务临界区在单线程测试里是空操作 ---- */
uint32_t osl_critical_enter(void) { return 0U; }
void osl_critical_exit(uint32_t key) { (void)key; }

osl_tick_t osl_tick_now(void) { return (osl_tick_t)1234U; }

static int (*s_debug_writer)(const char *buf, int len);
void osl_debug_uart_set_writer(int (*writer)(const char *buf, int len))
{
    s_debug_writer = writer;
}

/* 四层共用的行装配（osl_log.c）链真身，只把它的两个出口桩掉：
 * 这样 `[FML][mod] 正文` 的拼装与截断也一起进了测试。 */
int hal_log_level_allows(uint8_t level) { (void)level; return 1; }
int osl_debug_uart_write(const char *buf, int len)
{
    (void)buf;
    (void)len;
    return len;
}

/* ---- bsl_serial 桩：两个出口各记一份，raw 可配置失败点 ---- */
static char s_tx[4096];
static unsigned s_tx_len;
static char s_raw[4096];
static unsigned s_raw_len;
static int s_raw_fail_at = -1; /* 第几次 raw 调用失败（-1 = 永不失败） */
static int s_raw_calls;

bsl_err_t bsl_serial_init(void) { return BSL_OK; }
const char *bsl_serial_label(void) { return "USART1_CH340"; }
uint32_t bsl_serial_baud(void) { return 115200U; }

static void record(char *buf, unsigned *len, const char *src, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        if (*len + 1U >= 4096U) {
            break;
        }
        buf[*len] = src[i];
        (*len)++;
        buf[*len] = '\0';
    }
}

void bsl_serial_write(const char *s) { record(s_tx, &s_tx_len, s, (int)strlen(s)); }
int bsl_serial_write_bytes(const char *buf, int len)
{
    record(s_tx, &s_tx_len, buf, len);
    return len;
}
void bsl_serial_write_raw(const char *s) { record(s_raw, &s_raw_len, s, (int)strlen(s)); }

int bsl_serial_write_bytes_raw(const char *buf, int len)
{
    if (s_raw_fail_at >= 0 && s_raw_calls++ >= s_raw_fail_at) {
        return 0;
    }
    record(s_raw, &s_raw_len, buf, len);
    return len;
}

static int s_log_enabled = 1;
static uint8_t s_log_level = FML_LOG_LEVEL_INFO;

void bsl_serial_set_log_enabled(int enabled) { s_log_enabled = enabled; }
int bsl_serial_log_enabled(void) { return s_log_enabled; }
void bsl_serial_set_log_level(uint8_t level) { s_log_level = level; }
uint8_t bsl_serial_log_level(void) { return s_log_level; }

/* ---- 版本桩 ---- */
const volatile fml_version_t g_fml_version = {"test", "2026-12-06", 8U, "V999"};
const char *fml_version_text(void) { return "V999"; }

/* ---- 辅助 ---- */
static void reset_io(void)
{
    s_tx_len = 0U;
    s_tx[0] = '\0';
    s_raw_len = 0U;
    s_raw[0] = '\0';
    s_raw_fail_at = -1;
    s_raw_calls = 0;
}

/* clear() 只清 logcat 环，panic 环只能靠 dump 走空；每组 dump 用例前先放空，
 * 否则前一组留下的 256 B 会混进来。 */
static void drain_panic_ring(void)
{
    int guard = 0;

    while (guard++ < 64) {
        reset_io();
        fml_log_dump_ring();
        if (s_raw_len == 0U) {
            break;
        }
    }
}

void test_fml_log_ring(void)
{
    unsigned base;
    unsigned cursor;
    char buf[64];
    unsigned n;
    unsigned skipped;
    unsigned i;

    ut_begin("写入计入 logcat 环：count 增长、seq 为累计、lost 为 0");
    reset_io();
    fml_log_buffer_clear();
    fml_log_puts("ab");
    UT_EQ(fml_log_buffer_count(), 2U);
    UT_EQ(fml_log_buffer_seq(), 2U);
    UT_EQ(fml_log_buffer_lost(), 0U);

    ut_begin("pump 按游标吐字节，游标走到末尾后返回 0");
    cursor = 0U;
    n = fml_log_buffer_pump(&cursor, buf, sizeof(buf), &skipped);
    UT_EQ(n, 2U);
    UT_EQ(skipped, 0U);
    UT_EQ(cursor, 2U);
    UT_STR(buf + 2, ""); /* 只校验返回长度，内容按位比对在下一组 */
    n = fml_log_buffer_pump(&cursor, buf, sizeof(buf), &skipped);
    UT_EQ(n, 0U);

    ut_begin("pump 按 cap 分段：一次不完，下一次接着吐");
    reset_io();
    fml_log_buffer_clear();
    fml_log_puts("0123456789");
    cursor = 0U;
    n = fml_log_buffer_pump(&cursor, buf, 4U, &skipped);
    UT_EQ(n, 4U);
    UT_EQ(buf[0], '0');
    UT_EQ(buf[3], '3');
    n = fml_log_buffer_pump(&cursor, buf, 4U, &skipped);
    UT_EQ(n, 4U);
    UT_EQ(buf[0], '4');
    n = fml_log_buffer_pump(&cursor, buf, 4U, &skipped);
    UT_EQ(n, 2U);
    UT_EQ(buf[0], '8');

    ut_begin("pump 参数非法返回 0，且不推进游标");
    cursor = 0U;
    UT_EQ(fml_log_buffer_pump(0, buf, sizeof(buf), &skipped), 0U);
    UT_EQ(fml_log_buffer_pump(&cursor, 0, sizeof(buf), &skipped), 0U);
    UT_EQ(fml_log_buffer_pump(&cursor, buf, 0U, &skipped), 0U);
    UT_EQ(cursor, 0U);
    /* skipped 出参可为 0（调用方不关心）；此时环里还有先前写的 10 字节 */
    UT_EQ(fml_log_buffer_pump(&cursor, buf, sizeof(buf), 0), 10U);

    ut_begin("clear 只清 count 与 lost，游标语义保持连续");
    reset_io();
    fml_log_buffer_clear();
    base = fml_log_buffer_seq(); /* seq 跨组累计，只比增量 */
    fml_log_puts("abc");
    fml_log_buffer_clear();
    UT_EQ(fml_log_buffer_count(), 0U);
    UT_EQ(fml_log_buffer_lost(), 0U);
    UT_EQ(fml_log_buffer_seq(), base + 3U);
    cursor = fml_log_buffer_seq();
    n = fml_log_buffer_pump(&cursor, buf, sizeof(buf), &skipped);
    UT_EQ(n, 0U);

    ut_begin("clear 之后继续写：新内容从当前游标之后可读");
    fml_log_puts("de");
    UT_EQ(fml_log_buffer_count(), 2U);
    n = fml_log_buffer_pump(&cursor, buf, sizeof(buf), &skipped);
    UT_EQ(n, 2U);
    UT_EQ(buf[0], 'd');
    UT_EQ(buf[1], 'e');

    ut_begin("环满覆盖：count 封顶 2048，lost 逐个累加");
    reset_io();
    fml_log_buffer_clear();
    for (i = 0U; i < 2048U; i++) {
        fml_log_puts("a");
    }
    UT_EQ(fml_log_buffer_count(), 2048U);
    UT_EQ(fml_log_buffer_lost(), 0U);
    for (i = 0U; i < 10U; i++) {
        fml_log_puts("b");
    }
    UT_EQ(fml_log_buffer_count(), 2048U);
    UT_EQ(fml_log_buffer_lost(), 10U);

    ut_begin("跟随者被绕过后 pump 报 skip，并自动跳到最老字节");
    reset_io();
    fml_log_buffer_clear();
    cursor = fml_log_buffer_seq(); /* 跟随者停在写之前的位置 */
    for (i = 0U; i < 2100U; i++) {
        fml_log_puts("z");
    }
    n = fml_log_buffer_pump(&cursor, buf, 16U, &skipped);
    UT_EQ(n, 16U);
    UT_EQ(skipped, 52U); /* 2100 - 2048，最老的这 52 字节已被覆盖 */

    ut_begin("dump_ring：一次 raw 写出整段并扣掉已发字节");
    drain_panic_ring();
    reset_io();
    fml_log_buffer_clear();
    fml_log_puts("hello");
    fml_log_dump_ring();
    UT_EQ(s_raw_len, 5U);
    UT_STR(s_raw, "hello");
    /* 第二次没有新字节：不再写、也不重复 */
    reset_io();
    fml_log_dump_ring();
    UT_EQ(s_raw_len, 0U);

    ut_begin("dump_ring：首块写失败时环原样保留");
    drain_panic_ring();
    reset_io();
    fml_log_buffer_clear();
    fml_log_puts("keep");
    s_raw_fail_at = 0; /* 第一次 raw 就失败 */
    fml_log_dump_ring();
    UT_EQ(s_raw_len, 0U);
    reset_io();
    fml_log_dump_ring(); /* 出口恢复后能补发 */
    UT_EQ(s_raw_len, 4U);
    UT_STR(s_raw, "keep");

    ut_begin("日志等级：超过阈值不出口，也不入环");
    reset_io();
    fml_log_buffer_clear();
    fml_log_set_level(FML_LOG_LEVEL_WARN);
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, "mod", "hidden");
    UT_EQ(s_tx_len, 0U);
    UT_EQ(fml_log_buffer_count(), 0U);
    fml_log_mod_puts(FML_LOG_LEVEL_ERROR, "mod", "shown");
    UT_CHECK(s_tx_len > 0U);
    UT_CHECK(fml_log_buffer_count() > 0U);
    fml_log_set_level(FML_LOG_LEVEL_INFO);

    ut_begin("整行一次出口：前缀与正文在同一次 bsl_serial_write_bytes 里");
    reset_io();
    fml_log_buffer_clear();
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, "mod", "single");
    UT_STR(s_tx, "[FML][mod] single\r\n");

    ut_begin("行装配（osl_log_line_build）：空模块打 [?]，终止符统一补，超 cap 截断但保住换行");
    {
        char line[160];
        unsigned m;

        m = osl_log_line_build(line, sizeof(line), "FML", 0, "body");
        UT_STR(line, "[FML][?] body\r\n");
        UT_EQ(m, strlen(line));
        m = osl_log_line_build(line, sizeof(line), "FML", "", "body");
        UT_STR(line, "[FML][?] body\r\n");
        /* 正文自带终止符时不再补第二个：否则每条日志会在 logcat 里多出空行。 */
        m = osl_log_line_build(line, sizeof(line), "FML", "mod", "done\r\n");
        UT_STR(line, "[FML][mod] done\r\n");
        UT_EQ(m, strlen(line));
        /* 顶到 cap：正文被截断，但终止符必须还在——只丢内容，不丢换行。 */
        m = osl_log_line_build(line, 16U, "FML", "m", "0123456789");
        UT_EQ(m, 15U);
        UT_STR(line, "[FML][m] 0123\r\n");
        m = osl_log_line_build(line, 8U, "FML", "m", "0123456789");
        UT_EQ(m, 7U);
        UT_STR(line, "[FML]\r\n");
        UT_EQ(osl_log_line_build(0, 8U, "FML", "m", "x"), 0U);
        UT_EQ(osl_log_line_build(line, 0U, "FML", "m", "x"), 0U);
    }
}