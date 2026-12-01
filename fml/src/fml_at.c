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

static void at_reply(const char *s)
{
    /* 控制通道应答不能受日志开关影响。 */
    bsl_serial_write_raw(s);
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
            /* 上电 banner/version 已写进 ring；打开后补发一次。 */
            fml_log_dump_ring();
        }
        return;
    }

    if (at_equal(line, "AT+LOG=0")) {
        at_reply("OK\r\n");
        bsl_serial_set_log_enabled(0);
        return;
    }

    if (at_equal(line, "AT+HELP")) {
        at_reply("+HELP:AT,AT+LOG?,AT+LOG=0,AT+LOG=1\r\n");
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
            }
        } else if (s_line_len + 1U < FML_AT_LINE_MAX) {
            s_line[s_line_len] = c;
            s_line_len++;
        } else {
            s_overflow = 1U;
        }
    }
}
