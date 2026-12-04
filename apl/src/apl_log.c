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

void apl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    if (level > fml_log_get_level()) {
        return;
    }
    apl_log_write("[APL][");
    apl_log_write((mod != NULL && mod[0] != '\0') ? mod : "?");
    apl_log_write("] ");
    if (s != NULL) {
        apl_log_write(s);
    }
}

int apl_log_startup_banner(void)
{
    return fml_log_startup_banner();
}
