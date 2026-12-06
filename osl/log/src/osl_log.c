/* OS 抽象层日志接口：osl_log.c
 * 只做 [OSL][模块] 标签拼接与等级过滤，字节出口复用 osl_boot 的调试 UART 钩子。
 * 等级阈值在 hal_log；osl -> hal 是允许的既有层边。
 */

#include "osl_log.h"

#include "hal_log.h"
#include "osl_boot.h"

#include <stddef.h>

/* 一行日志的组装上限。 */
#define OSL_LOG_LINE_MAX 160U

/* 把 src 追加到 dst[pos]，返回新的位置，始终以 '\0' 收尾。 */
static unsigned osl_log_copy(char *dst, unsigned pos, unsigned cap, const char *src)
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

void osl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    char line[OSL_LOG_LINE_MAX];
    unsigned n = 0U;

    if (hal_log_level_allows(level) == 0) {
        return;
    }
    /* 一次出口：分四次写会被别的任务插在中间，前缀和正文分家。 */
    n = osl_log_copy(line, n, sizeof(line), "[OSL][");
    n = osl_log_copy(line, n, sizeof(line),
                     (mod != NULL && mod[0] != '\0') ? mod : "?");
    n = osl_log_copy(line, n, sizeof(line), "] ");
    n = osl_log_copy(line, n, sizeof(line), s);
    (void)osl_debug_uart_write(line, (int)n);
}
