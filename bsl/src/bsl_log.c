/* 板级日志接口：bsl_log.c
 * 只做 [BSL][模块] 标签拼接与等级过滤，字节出口走同层的 bsl_serial；
 * 不 include fml/osl，等级阈值经 bsl_serial 查 hal_log。
 */

#include "bsl_log.h"

#include "bsl_serial.h"

#include <stddef.h>

static void bsl_log_write(const char *s)
{
    bsl_serial_write(s);
}

void bsl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    if (level > bsl_serial_log_level()) {
        return;
    }
    bsl_log_write("[BSL][");
    bsl_log_write((mod != NULL && mod[0] != '\0') ? mod : "?");
    bsl_log_write("] ");
    if (s != NULL) {
        bsl_log_write(s);
    }
}
