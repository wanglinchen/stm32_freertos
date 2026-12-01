#ifndef HAL_LOG_H
#define HAL_LOG_H

/*
 * HAL 层日志接口：HAL 只通过本层接口打印，输出行带 [HAL] 层标签。
 * HAL 是叶子层，不能 include 上层；因此这里只保存一个写口函数指针，
 * 由 bsl 在串口初始化完成后通过 hal_log_set_writer() 注册。
 * 未注册前静默，不反向依赖 bsl/fml。
 */

#define HAL_LOG_LEVEL_ERR 1U
#define HAL_LOG_LEVEL_INF 2U
#define HAL_LOG_LEVEL_DBG 3U

#ifndef HAL_LOG_LEVEL
#define HAL_LOG_LEVEL HAL_LOG_LEVEL_INF
#endif

void hal_log_set_writer(int (*writer)(const char *buf, int len));
void hal_log_puts(const char *s);
void hal_log_mod_puts(const char *mod, const char *s);

#if HAL_LOG_LEVEL >= HAL_LOG_LEVEL_ERR
#define HAL_LOG_ERR(msg) hal_log_puts(msg)
#define HAL_LOG_MOD_ERR(mod, msg) hal_log_mod_puts(mod, msg)
#else
#define HAL_LOG_ERR(msg) ((void)0)
#define HAL_LOG_MOD_ERR(mod, msg) ((void)0)
#endif

#if HAL_LOG_LEVEL >= HAL_LOG_LEVEL_INF
#define HAL_LOG_INF(msg) hal_log_puts(msg)
#define HAL_LOG_MOD_INF(mod, msg) hal_log_mod_puts(mod, msg)
#else
#define HAL_LOG_INF(msg) ((void)0)
#define HAL_LOG_MOD_INF(mod, msg) ((void)0)
#endif

#if HAL_LOG_LEVEL >= HAL_LOG_LEVEL_DBG
#define HAL_LOG_DBG(msg) hal_log_puts(msg)
#define HAL_LOG_MOD_DBG(mod, msg) hal_log_mod_puts(mod, msg)
#else
#define HAL_LOG_DBG(msg) ((void)0)
#define HAL_LOG_MOD_DBG(mod, msg) ((void)0)
#endif

#endif
