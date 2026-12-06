/* fml_at 宿主机单元测试：把串口与日志换成内存桩，驱动真实的 fml_at_poll()。
 *
 * 这样能在 PC 上直接验证协议行为（大小写、回显、溢出、退格撤销溢出），
 * 不必插板子、不必开串口助手。桩只提供 fml_at.c 实际引用的那些符号。
 */
#include "ut.h"

#include "bsl_serial.h"
#include "fml_at.h"
#include "fml_log.h"

#include <string.h>

static char s_rx[512];
static unsigned s_rx_len;
static unsigned s_rx_pos;

static char s_tx[1024];
static unsigned s_tx_len;

static int s_log_on = 1;
static uint8_t s_level = FML_LOG_LEVEL_INFO;

/* ---- 被测代码依赖的桩 ---- */
int bsl_serial_read_byte(char *out)
{
    if (s_rx_pos >= s_rx_len) {
        return 0;
    }
    *out = s_rx[s_rx_pos++];
    return 1;
}

void bsl_serial_write_raw(const char *s)
{
    while (*s != '\0' && s_tx_len + 1U < sizeof(s_tx)) {
        s_tx[s_tx_len++] = *s++;
        s_tx[s_tx_len] = '\0';
    }
}

void bsl_serial_set_log_enabled(int enabled) { s_log_on = enabled; }
int bsl_serial_log_enabled(void) { return s_log_on; }

uint32_t bsl_serial_rx_dropped(void) { return 0U; }
uint32_t bsl_serial_rx_errors(void) { return 7U; }
uint32_t bsl_serial_tx_dropped(void) { return 0U; }

void fml_log_set_level(uint8_t level) { s_level = level; }
uint8_t fml_log_get_level(void) { return s_level; }
void fml_log_put_dec(int value) { (void)value; }
void fml_log_dump_ring(void) { }

const char *fml_log_level_name(uint8_t level)
{
    static const char *const names[] = { "CRITICAL", "ERROR", "WARN", "INFO", "DEBUG" };

    return (level < 5U) ? names[level] : "?";
}

static void at_reset(void)
{
    s_rx_len = 0U;
    s_rx_pos = 0U;
    s_tx_len = 0U;
    s_tx[0] = '\0';
    s_log_on = 1;
    s_level = FML_LOG_LEVEL_INFO;
    fml_at_init();
}

static void at_feed(const char *s)
{
    while (*s != '\0') {
        s_rx[s_rx_len++] = *s++;
    }
    fml_at_poll();
}

static int at_has(const char *piece)
{
    return (strstr(s_tx, piece) != 0) ? 1 : 0;
}

void test_fml_at(void)
{
    char big[300];
    unsigned i;

    ut_begin("AT 回路：大小写都回 OK，一次 poll 只回一次");
    at_reset();
    at_feed("AT\r\n");
    UT_STR(s_tx, "OK\r\n");
    at_reset();
    at_feed("at\r\n");
    UT_STR(s_tx, "OK\r\n");

    ut_begin("空行与单独的 \\n 不产生应答");
    at_reset();
    at_feed("\r\n\n\r");
    UT_STR(s_tx, "");

    ut_begin("AT+LOG? 读运行期总开关");
    at_reset();
    at_feed("AT+LOG?\r\n");
    UT_EQ(at_has("+LOG:1"), 1);
    UT_EQ(at_has("OK\r\n"), 1);

    ut_begin("AT+LOG=0/1 写开关");
    at_reset();
    at_feed("AT+LOG=0\r\n");
    UT_EQ(s_log_on, 0);
    UT_EQ(at_has("OK\r\n"), 1);
    at_reset();
    at_feed("AT+LOG=1\r\n");
    UT_EQ(s_log_on, 1);

    ut_begin("AT+LOGLEVEL? 回等级名，随后 OK");
    at_reset();
    at_feed("AT+LOGLEVEL?\r\n");
    UT_EQ(at_has("+LOGLEVEL:INFO"), 1);
    UT_EQ(at_has("OK\r\n"), 1);

    ut_begin("AT+LOGLEVEL= 接受名字与数字，非法值不静默改");
    at_reset();
    at_feed("AT+LOGLEVEL=debug\r\n");
    UT_EQ(s_level, FML_LOG_LEVEL_DEBUG);
    at_reset();
    at_feed("AT+LOGLEVEL=1\r\n");
    UT_EQ(s_level, FML_LOG_LEVEL_ERROR);
    at_reset();
    fml_log_set_level(FML_LOG_LEVEL_WARN);
    at_feed("AT+LOGLEVEL=9\r\n");
    UT_EQ(s_level, FML_LOG_LEVEL_WARN);
    UT_EQ(at_has("ERROR"), 1);

    ut_begin("未知命令回 ERROR，不执行任何副作用");
    at_reset();
    at_feed("AT+NOPE\r\n");
    UT_STR(s_tx, "ERROR\r\n");
    UT_EQ(s_log_on, 1);

    ut_begin("超长行只回一次 ERROR，且不被截断成半条命令执行");
    at_reset();
    for (i = 0U; i < sizeof(big) - 2U; i++) {
        big[i] = 'A';
    }
    big[sizeof(big) - 2U] = '\r';
    big[sizeof(big) - 1U] = '\0';
    at_feed(big);
    UT_STR(s_tx, "ERROR\r\n");

    ut_begin("退格删回装得下，撤销溢出标记后正常执行");
    at_reset();
    for (i = 0U; i < sizeof(big) - 2U; i++) {
        big[i] = 'A';
    }
    big[sizeof(big) - 2U] = '\0';
    at_feed(big);
    for (i = 0U; i < 200U; i++) {
        at_feed("\b");
    }
    at_feed("AT\r\n");
    UT_STR(s_tx, "OK\r\n");

    ut_begin("逐字节喂入与整串喂入等价（跨 poll 的行拼装）");
    at_reset();
    at_feed("AT");
    UT_STR(s_tx, "");
    at_feed("+LOG?");
    UT_STR(s_tx, "");
    at_feed("\r\n");
    UT_EQ(at_has("+LOG:1"), 1);
}