/* OS 抽象层日志接口：osl_log.c
 * 只做 [OSL] 层标签拼接，字节出口复用 osl_boot 的调试 UART 钩子。
 */

#include "osl_log.h"

#include "osl_boot.h"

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

void osl_log_puts(const char *s)
{
    osl_log_write("[OSL] ");
    osl_log_write(s);
}

void osl_log_mod_puts(const char *mod, const char *s)
{
    osl_log_write("[OSL]");
    if (mod != NULL && mod[0] != '\0') {
        osl_log_write("[");
        osl_log_write(mod);
        osl_log_write("]");
    }
    osl_log_write(" ");
    osl_log_write(s);
}
