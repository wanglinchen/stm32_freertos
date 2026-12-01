#ifndef BSL_LOG_H
#define BSL_LOG_H

/*
 * 板级日志接口：BSL 只通过本层接口打印，输出行带 [BSL] 层标签。
 * 本层不能 include fml_log（bsl 的允许依赖只有 hal），所以这里直接走
 * bsl_serial 的字节出口；ring/级别过滤/格式化仍归 fml_log。
 */

#define BSL_LOG_LEVEL_ERR 1U
#define BSL_LOG_LEVEL_INF 2U
#define BSL_LOG_LEVEL_DBG 3U

#ifndef BSL_LOG_LEVEL
#define BSL_LOG_LEVEL BSL_LOG_LEVEL_INF
#endif

void bsl_log_puts(const char *s);
void bsl_log_mod_puts(const char *mod, const char *s);

#if BSL_LOG_LEVEL >= BSL_LOG_LEVEL_ERR
#define BSL_LOG_ERR(msg) bsl_log_puts(msg)
#define BSL_LOG_MOD_ERR(mod, msg) bsl_log_mod_puts(mod, msg)
#else
#define BSL_LOG_ERR(msg) ((void)0)
#define BSL_LOG_MOD_ERR(mod, msg) ((void)0)
#endif

#if BSL_LOG_LEVEL >= BSL_LOG_LEVEL_INF
#define BSL_LOG_INF(msg) bsl_log_puts(msg)
#define BSL_LOG_MOD_INF(mod, msg) bsl_log_mod_puts(mod, msg)
#else
#define BSL_LOG_INF(msg) ((void)0)
#define BSL_LOG_MOD_INF(mod, msg) ((void)0)
#endif

#if BSL_LOG_LEVEL >= BSL_LOG_LEVEL_DBG
#define BSL_LOG_DBG(msg) bsl_log_puts(msg)
#define BSL_LOG_MOD_DBG(mod, msg) bsl_log_mod_puts(mod, msg)
#else
#define BSL_LOG_DBG(msg) ((void)0)
#define BSL_LOG_MOD_DBG(mod, msg) ((void)0)
#endif

#endif
