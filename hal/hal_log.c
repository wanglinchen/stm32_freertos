/* HAL 层日志接口：hal_log.c
 * 只做 [HAL] 层标签拼接；HAL 是叶子层，写口由 bsl 注册，未注册时静默。
 */

#include "hal_log.h"

#include <stddef.h>

static int (*s_hal_log_writer)(const char *buf, int len);

static void hal_log_write(const char *s)
{
    int len = 0;

    if (s == NULL || s_hal_log_writer == NULL) {
        return;
    }
    while (s[len] != '\0') {
        len++;
    }
    (void)s_hal_log_writer(s, len);
}

void hal_log_set_writer(int (*writer)(const char *buf, int len))
{
    s_hal_log_writer = writer;
}

void hal_log_puts(const char *s)
{
    hal_log_write("[HAL] ");
    hal_log_write(s);
}

void hal_log_mod_puts(const char *mod, const char *s)
{
    hal_log_write("[HAL]");
    if (mod != NULL && mod[0] != '\0') {
        hal_log_write("[");
        hal_log_write(mod);
        hal_log_write("]");
    }
    hal_log_write(" ");
    hal_log_write(s);
}
