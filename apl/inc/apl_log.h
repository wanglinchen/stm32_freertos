#ifndef APL_LOG_H
#define APL_LOG_H

/*
 * 应用层日志接口：APL 只调本层接口，不直接 include fml_log.h。
 * 输出行统一带 [APL] 层标签；模块前缀由 apl_log_mod_puts() 追加。
 * 实际格式化、ring 与 UART 出口仍由 fml_log 统一负责。
 */

#define APL_LOG_LEVEL_ERR 1U
#define APL_LOG_LEVEL_INF 2U
#define APL_LOG_LEVEL_DBG 3U

#ifndef APL_LOG_LEVEL
#define APL_LOG_LEVEL APL_LOG_LEVEL_INF
#endif

void apl_log_puts(const char *s);
void apl_log_mod_puts(const char *mod, const char *s);

/* APL 入口只通过本层接口触发启动 banner，底层仍由 fml_log 打印。 */
void apl_log_startup_banner(void);

#if APL_LOG_LEVEL >= APL_LOG_LEVEL_ERR
#define APL_LOG_ERR(msg) apl_log_puts(msg)
#define APL_LOG_MOD_ERR(mod, msg) apl_log_mod_puts(mod, msg)
#else
#define APL_LOG_ERR(msg) ((void)0)
#define APL_LOG_MOD_ERR(mod, msg) ((void)0)
#endif

#if APL_LOG_LEVEL >= APL_LOG_LEVEL_INF
#define APL_LOG_INF(msg) apl_log_puts(msg)
#define APL_LOG_MOD_INF(mod, msg) apl_log_mod_puts(mod, msg)
#else
#define APL_LOG_INF(msg) ((void)0)
#define APL_LOG_MOD_INF(mod, msg) ((void)0)
#endif

#if APL_LOG_LEVEL >= APL_LOG_LEVEL_DBG
#define APL_LOG_DBG(msg) apl_log_puts(msg)
#define APL_LOG_MOD_DBG(mod, msg) apl_log_mod_puts(mod, msg)
#else
#define APL_LOG_DBG(msg) ((void)0)
#define APL_LOG_MOD_DBG(mod, msg) ((void)0)
#endif

#endif
