/* 应用层日志接口：apl_log.c
 * 与 bsl_log / osl_log 同构：本层拼 [APL][模块]，等级查同一份阈值，
 * 字节出口借 fml_log_puts（裸输出，不带标签；它同时写 panic 环与 logcat
 * 缓冲，所以 APL 的日志也能被 shell 的 logcat 回看）。
 * 标签在本文件写死，fml 不再提供"替别人打标签"的接口——日志里的层名
 * 只由文件所在目录决定。
 */

#include "apl_log.h"

#include "fml_log.h"

#include <stddef.h>

static void apl_log_write(const char *s)
{
    fml_log_puts(s);
}

/* 一行日志的组装上限。 */
#define APL_LOG_LINE_MAX 160U

/* 把 src 追加到 dst[pos]，返回新的位置，始终以 '\0' 收尾。 */
static unsigned apl_log_copy(char *dst, unsigned pos, unsigned cap, const char *src)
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

void apl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    char line[APL_LOG_LINE_MAX];
    unsigned n = 0U;

    if (level > fml_log_get_level()) {
        return;
    }
    /* 前缀与正文必须在一次出口里出去：分四次写，任务在中间被切走，
     * 线上就是本行的前缀挂着别人的正文（并发实测已复现）。 */
    n = apl_log_copy(line, n, sizeof(line), "[APL][");
    n = apl_log_copy(line, n, sizeof(line),
                     (mod != NULL && mod[0] != '\0') ? mod : "?");
    n = apl_log_copy(line, n, sizeof(line), "] ");
    n = apl_log_copy(line, n, sizeof(line), s);
    (void)n;
    apl_log_write(line);
}

int apl_log_startup_banner(void)
{
    return fml_log_startup_banner();
}
