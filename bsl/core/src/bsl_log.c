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

/* 一行日志的组装上限。 */
#define BSL_LOG_LINE_MAX 160U

/* 把 src 追加到 dst[pos]，返回新的位置，始终以 '\0' 收尾。 */
static unsigned bsl_log_copy(char *dst, unsigned pos, unsigned cap, const char *src)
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

void bsl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    char line[BSL_LOG_LINE_MAX];
    unsigned n = 0U;

    if (level > bsl_serial_log_level()) {
        return;
    }
    /* 一次出口：分四次写会被别的任务插在中间，前缀和正文分家。 */
    n = bsl_log_copy(line, n, sizeof(line), "[BSL][");
    n = bsl_log_copy(line, n, sizeof(line),
                     (mod != NULL && mod[0] != '\0') ? mod : "?");
    n = bsl_log_copy(line, n, sizeof(line), "] ");
    n = bsl_log_copy(line, n, sizeof(line), s);
    (void)n;
    bsl_log_write(line);
}
