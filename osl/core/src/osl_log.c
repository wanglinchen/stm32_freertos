/* OS 抽象层日志接口：osl_log.c
 * 只做 [OSL][模块] 标签拼接与等级过滤，字节出口复用 osl_boot 的调试 UART 钩子。
 * 等级阈值在 hal_log；osl -> hal 是允许的既有层边。
 *
 * 行装配本身 (osl_log_line_build) 是四层共用的一份实现，本文件只是它的一
 * 个调用点：tag 写 "OSL"，出口走调试 UART 钩子。
 */

#include "osl_log.h"

#include "hal_log.h"
#include "osl_syscalls.h"

#include <stddef.h>

/* 一行日志的组装上限。 */
#define OSL_LOG_LINE_MAX 160U

/* 把 src 追加到 dst[pos]，返回新的位置，始终以 '\0' 收尾。 */
static unsigned osl_log_append(char *dst, unsigned pos, unsigned cap, const char *src)
{
    if (src == NULL) {
        return pos;
    }
    while (*src != '\0' && pos + 1U < cap) {
        dst[pos++] = *src++;
    }
    dst[pos] = '\0';
    return pos;
}

/* 判断 s 是否已经以 "\r\n" 收尾；空串与单字符都算没有。 */
static int osl_log_ends_crlf(const char *s)
{
    const char *p = s;

    if (p == NULL || *p == '\0') {
        return 0;
    }
    while (p[1] != '\0') {
        p++;
    }
    if (p == s) {
        return 0;
    }
    return (*p == '\n' && p[-1] == '\r') ? 1 : 0;
}

unsigned osl_log_line_build(char *dst, unsigned cap, const char *tag,
                            const char *mod, const char *s)
{
    unsigned n = 0U;
    unsigned limit;
    int need_term;

    if (dst == NULL || cap == 0U) {
        return 0U;
    }
    /* 行终止符由这里统一补，不让调用点各自记得带 "\r\n"：tpad 的
     * "baseline ticks:" 与 eeprom 的错误文本都漏过，logcat 里两条日志会
     * 粘成一行（2026-12-06 上板实测）。正文自带 "\r\n" 的照样不重复补。 */
    need_term = (osl_log_ends_crlf(s) == 0) ? 1 : 0;
    /* 预留 2 字节给终止符：顶到 cap 时宁可截断正文，也要保住换行。 */
    limit = (need_term != 0 && cap > 2U) ? (cap - 2U) : cap;
    dst[0] = '\0';
    n = osl_log_append(dst, n, limit, "[");
    n = osl_log_append(dst, n, limit, tag);
    n = osl_log_append(dst, n, limit, "][");
    n = osl_log_append(dst, n, limit,
                       (mod != NULL && mod[0] != '\0') ? mod : "?");
    n = osl_log_append(dst, n, limit, "] ");
    n = osl_log_append(dst, n, limit, s);
    if (need_term != 0 && cap > 2U) {
        dst[n++] = '\r';
        dst[n++] = '\n';
        dst[n] = '\0';
    }
    return n;
}

void osl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    char line[OSL_LOG_LINE_MAX];
    unsigned n;

    if (hal_log_level_allows(level) == 0) {
        return;
    }
    n = osl_log_line_build(line, sizeof(line), "OSL", mod, s);
    (void)osl_debug_uart_write(line, (int)n);
}