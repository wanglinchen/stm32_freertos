#ifndef OSL_LOG_H
#define OSL_LOG_H

/*
 * OS 抽象层日志接口：OSL 只通过本层接口打印，输出行带 [OSL] 层标签。
 * 出口复用 osl_boot 的调试 UART 钩子；banner 之前 writer 未注册时静默，
 * 不反向依赖 bsl/fml。
 */

#define OSL_LOG_LEVEL_ERR 1U
#define OSL_LOG_LEVEL_INF 2U
#define OSL_LOG_LEVEL_DBG 3U

#ifndef OSL_LOG_LEVEL
#define OSL_LOG_LEVEL OSL_LOG_LEVEL_INF
#endif

void osl_log_puts(const char *s);
void osl_log_mod_puts(const char *mod, const char *s);

#if OSL_LOG_LEVEL >= OSL_LOG_LEVEL_ERR
#define OSL_LOG_ERR(msg) osl_log_puts(msg)
#define OSL_LOG_MOD_ERR(mod, msg) osl_log_mod_puts(mod, msg)
#else
#define OSL_LOG_ERR(msg) ((void)0)
#define OSL_LOG_MOD_ERR(mod, msg) ((void)0)
#endif

#if OSL_LOG_LEVEL >= OSL_LOG_LEVEL_INF
#define OSL_LOG_INF(msg) osl_log_puts(msg)
#define OSL_LOG_MOD_INF(mod, msg) osl_log_mod_puts(mod, msg)
#else
#define OSL_LOG_INF(msg) ((void)0)
#define OSL_LOG_MOD_INF(mod, msg) ((void)0)
#endif

#if OSL_LOG_LEVEL >= OSL_LOG_LEVEL_DBG
#define OSL_LOG_DBG(msg) osl_log_puts(msg)
#define OSL_LOG_MOD_DBG(mod, msg) osl_log_mod_puts(mod, msg)
#else
#define OSL_LOG_DBG(msg) ((void)0)
#define OSL_LOG_MOD_DBG(mod, msg) ((void)0)
#endif

#endif
