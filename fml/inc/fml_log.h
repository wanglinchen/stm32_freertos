#ifndef FML_LOG_H
#define FML_LOG_H

/*
 * 功能层日志门面：日志级别、模块前缀、十进制格式化、启动 banner 与
 * panic 环形缓冲都在这里。底层字节出口是 bsl_serial_write / _bytes；
 * newlib 的 weak 出口由 fml 在 banner 时注册给 osl，bsl 不实现 osl 符号。
 */

#define FML_LOG_LEVEL_ERR 1U
#define FML_LOG_LEVEL_INF 2U
#define FML_LOG_LEVEL_DBG 3U

#ifndef FML_LOG_LEVEL
#define FML_LOG_LEVEL FML_LOG_LEVEL_INF
#endif

void fml_log_puts(const char *s);
void fml_log_put_dec(int value);
void fml_log_mod_puts(const char *mod, const char *s);

/*
 * 带层标签的输出：`[LAYER] msg` 或 `[LAYER][mod] msg`。
 * APL/BSL/OSL/HAL 的日志前端各自传入自己的层名；FML 自己的宏固定传 "FML"。
 */
void fml_log_layer_puts(const char *layer, const char *s);
void fml_log_layer_mod_puts(const char *layer, const char *mod, const char *s);

/* 把 fml 环形里保留的最后 256 B 日志倒到 UART（只给 panic 路径用）。 */
void fml_log_dump_ring(void);

/*
 * 启动 banner（"<工程名>: <实例> <波特率> debug ready"），随后追加
 * `[fw] version <YYYYMMDD_VNN>`；banner 本体长度保持不变。
 *
 * 实例名与波特率是板级事实，由 bsl 的 serial 提供；文案与调用时机
 * 属于 fml。未就绪时不消耗这次机会：UART 没起来就什么都不打，也不记账。
 */
void fml_log_startup_banner(void);

#if FML_LOG_LEVEL >= FML_LOG_LEVEL_ERR
#define FML_LOG_ERR(msg) fml_log_layer_puts("FML", msg)
#define FML_LOG_MOD_ERR(mod, msg) fml_log_mod_puts(mod, msg)
#else
#define FML_LOG_ERR(msg) ((void)0)
#define FML_LOG_MOD_ERR(mod, msg) ((void)0)
#endif

#if FML_LOG_LEVEL >= FML_LOG_LEVEL_INF
#define FML_LOG_INF(msg) fml_log_layer_puts("FML", msg)
#define FML_LOG_MOD_INF(mod, msg) fml_log_mod_puts(mod, msg)
#else
#define FML_LOG_INF(msg) ((void)0)
#define FML_LOG_MOD_INF(mod, msg) ((void)0)
#endif

#if FML_LOG_LEVEL >= FML_LOG_LEVEL_DBG
#define FML_LOG_DBG(msg) fml_log_layer_puts("FML", msg)
#define FML_LOG_MOD_DBG(mod, msg) fml_log_mod_puts(mod, msg)
#else
#define FML_LOG_DBG(msg) ((void)0)
#define FML_LOG_MOD_DBG(mod, msg) ((void)0)
#endif

#endif
