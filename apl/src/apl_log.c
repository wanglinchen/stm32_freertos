/* 应用层日志接口：apl_log.c
 * 只负责把 APL 的层标签、模块名与等级交给 fml_log；
 * ring/格式化/等级阈值/UART 出口都不在本层。APL 源码不直接 include fml_log.h。
 */

#include "apl_log.h"

#include "fml_log.h"

void apl_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    fml_log_layer_mod_puts(level, "APL", mod, s);
}

int apl_log_startup_banner(void)
{
    return fml_log_startup_banner();
}
