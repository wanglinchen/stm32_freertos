/* 板级日志接口：bsl_log.c
 * 只决定 tag 是 "BSL"、等级从 bsl_serial 查、字节出口走同层的 bsl_serial；
 * 行怎么拼、超长怎么截断在 osl_log_line_build，四层共用一份。
 * 不 include fml：bsl 的允许依赖里没有 fml。
 */

#include "bsl_log.h"

#include "bsl_serial.h"
#include "osl_log.h"

#include <stdint.h>

static void bsl_log_write(const char *s)
{
    bsl_serial_write(s);
}

/* 一行日志的组装上限。 */
#define BSL_LOG_LINE_MAX 160U

void bsl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    char line[BSL_LOG_LINE_MAX];

    if (level > bsl_serial_log_level()) {
        return;
    }
    /* 一次出口：分四次写会被别的任务插在中间，前缀和正文分家。 */
    (void)osl_log_line_build(line, sizeof(line), "BSL", mod, s);
    bsl_log_write(line);
}