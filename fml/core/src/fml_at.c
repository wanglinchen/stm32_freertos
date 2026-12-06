/* USART1 AT 控制通道：fml_at.c
 *
 * 字节接收在 bsl_serial 的 RX 中断环形缓冲；本文件只做行重组和命令解释。
 * 日志总开关在 bsl_serial 的写出口，因此 AT+LOG=0 能一键关掉 APL/FML/BSL/OSL/HAL
 * 五层日志，而 AT 应答仍能通过 raw 出口回话。
 */

#include "fml_at.h"

#include "bsl_serial.h"
#include "fml_log.h"

#include <stdint.h>

#define FML_AT_LINE_MAX 64U
#define FML_AT_LOGLEVEL_PREFIX "AT+LOGLEVEL="

static char s_line[FML_AT_LINE_MAX];
static unsigned s_line_len;
static uint8_t s_overflow;

static char at_upper(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static int at_equal(const char *a, const char *b)
{
    if (a == 0 || b == 0) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (at_upper(*a) != at_upper(*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0') && (*b == '\0');
}

static int at_prefix(const char *line, const char *prefix)
{
    if (line == 0 || prefix == 0) {
        return 0;
    }
    while (*prefix != '\0') {
        if (*line == '\0' || at_upper(*line) != at_upper(*prefix)) {
            return 0;
        }
        line++;
        prefix++;
    }
    return 1;
}

static int at_level_parse(const char *s, uint8_t *out)
{
    if (s == 0 || out == 0 || s[0] == '\0') {
        return 0;
    }
    if (s[0] >= '0' && s[0] <= '4' && s[1] == '\0') {
        *out = (uint8_t)(s[0] - '0');
        return 1;
    }
    if (at_equal(s, "CRITICAL") || at_equal(s, "CRIT")) {
        *out = FML_LOG_LEVEL_CRITICAL;
        return 1;
    }
    if (at_equal(s, "ERROR") || at_equal(s, "ERR")) {
        *out = FML_LOG_LEVEL_ERROR;
        return 1;
    }
    if (at_equal(s, "WARN") || at_equal(s, "WARNING")) {
        *out = FML_LOG_LEVEL_WARN;
        return 1;
    }
    if (at_equal(s, "INFO") || at_equal(s, "INF")) {
        *out = FML_LOG_LEVEL_INFO;
        return 1;
    }
    if (at_equal(s, "DEBUG") || at_equal(s, "DBG")) {
        *out = FML_LOG_LEVEL_DEBUG;
        return 1;
    }
    return 0;
}

static void at_reply(const char *s)
{
    /* 控制通道应答不能受日志开关影响。 */
    bsl_serial_write_raw(s);
}

/* 无状态十进制：把 value 写到 buf 尾部并返回起点，供 raw 应答使用。
 * 不用 fml_log_put_dec —— 后者受日志总开关与 ring 影响，AT 应答不能受其左右。 */
static const char *at_u32_text(char *buf, unsigned cap, uint32_t value)
{
    unsigned pos;

    if (buf == 0 || cap < 2U) {
        return "";
    }
    pos = cap - 1U;
    buf[pos] = '\0';
    do {
        if (pos == 0U) {
            return "";
        }
        pos--;
        buf[pos] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U);
    return &buf[pos];
}

static char *at_trim(char *s)
{
    char *end;

    while (*s == ' ' || *s == '\t') {
        s++;
    }
    end = s;
    while (*end != '\0') {
        end++;
    }
    while (end > s && (end[-1] == ' ' || end[-1] == '\t')) {
        end--;
    }
    *end = '\0';
    return s;
}

static void at_handle_line(char *line)
{
    line = at_trim(line);
    if (line[0] == '\0') {
        return;
    }

    if (at_equal(line, "AT")) {
        at_reply("OK\r\n");
        return;
    }

    if (at_equal(line, "AT+LOG?")) {
        at_reply(bsl_serial_log_enabled() ? "+LOG:1\r\n" : "+LOG:0\r\n");
        at_reply("OK\r\n");
        return;
    }

    if (at_equal(line, "AT+LOG=1")) {
        int was_enabled = bsl_serial_log_enabled();

        bsl_serial_set_log_enabled(1);
        at_reply("OK\r\n");
        if (!was_enabled) {
            /* 补发的是 ring 里此刻留下的**最近 256 B**，不是整段启动日志：
             * ring 是滚动缓冲，上电 banner/version 早就可能被后续日志挤掉了，
             * 从中间开始的那一截也可能是半行。要完整的启动记录请开日志后复位，
             * 让 banner 直接走串口，而不是靠这里补。 */
            fml_log_dump_ring();
        }
        return;
    }

    if (at_equal(line, "AT+LOG=0")) {
        at_reply("OK\r\n");
        bsl_serial_set_log_enabled(0);
        return;
    }

    if (at_equal(line, "AT+LOGLEVEL?")) {
        at_reply("+LOGLEVEL:");
        at_reply(fml_log_level_name(fml_log_get_level()));
        at_reply("\r\n");
        at_reply("OK\r\n");
        return;
    }

    if (at_prefix(line, FML_AT_LOGLEVEL_PREFIX)) {
        char *value = at_trim(line + sizeof(FML_AT_LOGLEVEL_PREFIX) - 1U);
        uint8_t level;

        if (at_level_parse(value, &level) != 0) {
            fml_log_set_level(level);
            at_reply("OK\r\n");
        } else {
            at_reply("ERROR\r\n");
        }
        return;
    }

    if (at_equal(line, "AT+RX?")) {
        char digits[12];

        at_reply("+RX:");
        at_reply(at_u32_text(digits, sizeof(digits), bsl_serial_rx_dropped()));
        at_reply(",");
        at_reply(at_u32_text(digits, sizeof(digits), bsl_serial_rx_errors()));
        at_reply("\r\nOK\r\n");
        return;
    }

    if (at_equal(line, "AT+TX?")) {
        char digits[12];

        /* 日志口发送环的累计丢弃量：非 0 就说明日志被丢过字节，
         * 串口上只会表现为"少了几行"，没有这条命令就查不出来。 */
        at_reply("+TX:");
        at_reply(at_u32_text(digits, sizeof(digits), bsl_serial_tx_dropped()));
        at_reply("\r\nOK\r\n");
        return;
    }

    if (at_equal(line, "AT+HELP")) {
        at_reply("+HELP:AT,AT+LOG?,AT+LOG=0,AT+LOG=1,"
                 "AT+LOGLEVEL?,AT+LOGLEVEL=CRITICAL|ERROR|WARN|INFO|DEBUG,"
                 "AT+RX?,AT+TX?\r\n");
        at_reply("OK\r\n");
        return;
    }

    at_reply("ERROR\r\n");
}

static void at_reset_line(void)
{
    s_line_len = 0U;
    s_overflow = 0U;
}

void fml_at_init(void)
{
    at_reset_line();
}

void fml_at_poll(void)
{
    char c;

    while (bsl_serial_read_byte(&c) != 0) {
        if (c == '\r' || c == '\n') {
            if (s_overflow != 0U) {
                at_reply("ERROR\r\n");
            } else if (s_line_len > 0U) {
                s_line[s_line_len] = '\0';
                at_handle_line(s_line);
            }
            at_reset_line();
        } else if (c == '\b' || c == (char)0x7F) {
            if (s_line_len > 0U) {
                s_line_len--;
                /* 删回到装得下就撤销溢出标记，与 fml_shell 同一口径：
                 * 否则超长行退格改短后，回车仍判 ERROR，整行白打。 */
                if (s_line_len + 1U < FML_AT_LINE_MAX) {
                    s_overflow = 0U;
                }
            }
        } else if (s_line_len + 1U < FML_AT_LINE_MAX) {
            s_line[s_line_len] = c;
            s_line_len++;
        } else {
            s_overflow = 1U;
        }
    }
}
