/* 板级日志接口：bsl_log.c
 * 只做 [BSL] 层标签拼接，字节出口走同层的 bsl_serial；不 include fml/ osl。
 */

#include "bsl_log.h"

#include "bsl_serial.h"

static void bsl_log_write(const char *s)
{
    bsl_serial_write(s);
}

void bsl_log_puts(const char *s)
{
    bsl_log_write("[BSL] ");
    if (s != NULL) {
        bsl_log_write(s);
    }
}

void bsl_log_mod_puts(const char *mod, const char *s)
{
    bsl_log_write("[BSL]");
    if (mod != NULL && mod[0] != '\0') {
        bsl_log_write("[");
        bsl_log_write(mod);
        bsl_log_write("]");
    }
    bsl_log_write(" ");
    if (s != NULL) {
        bsl_log_write(s);
    }
}
