/* OS 抽象层日志接口：osl_log.c
 * 只做 [OSL][模块] 标签拼接与等级过滤，字节出口复用 osl_boot 的调试 UART 钩子。
 * 等级阈值在 hal_log；osl -> hal 是允许的既有层边。
 */

#include "osl_log.h"

#include "hal_log.h"
#include "osl_boot.h"

#include <stddef.h>

static void osl_log_write(const char *s)
{
    int len = 0;

    if (s == NULL) {
        return;
    }
    while (s[len] != '\0') {
        len++;
    }
    (void)osl_debug_uart_write(s, len);
}

void osl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    if (hal_log_level_allows(level) == 0) {
        return;
    }
    osl_log_write("[OSL][");
    osl_log_write((mod != NULL && mod[0] != '\0') ? mod : "?");
    osl_log_write("] ");
    osl_log_write(s);
}
