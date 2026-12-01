/* 应用层日志接口：apl_log.c
 * 只负责把 APL 的层标签交给 fml_log；级别/ring/格式化/UART 出口都不在本层。
 * APL 源码不再直接 include fml_log.h。
 */

#include "apl_log.h"

#include "fml_log.h"

void apl_log_puts(const char *s)
{
    fml_log_layer_puts("APL", s);
}

void apl_log_mod_puts(const char *mod, const char *s)
{
    fml_log_layer_mod_puts("APL", mod, s);
}

void apl_log_startup_banner(void)
{
    fml_log_startup_banner();
}
