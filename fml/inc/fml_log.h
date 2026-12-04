#ifndef FML_LOG_H
#define FML_LOG_H

/*
 * 功能层日志门面：日志级别、模块前缀、十进制格式化、启动 banner 与
 * panic 环形缓冲都在这里。底层字节出口是 bsl_serial_write / _bytes；
 * newlib 的 weak 出口由 fml 在 banner 时注册给 osl，bsl 不实现 osl 符号。
 * 对外日志入口都要求模块名，统一输出 `[层][模块] 文案`。
 *
 * 运行期等级只有一份：FML 经 bsl_serial 读写 hal_log 里的阈值。
 *   0 CRITICAL < 1 ERROR < 2 WARN < 3 INFO < 4 DEBUG
 * 每条日志的等级 <= 当前阈值才输出；AT+LOGLEVEL 走 set/get。
 */

#include <stdint.h>

#define FML_LOG_LEVEL_CRITICAL 0U
#define FML_LOG_LEVEL_ERROR 1U
#define FML_LOG_LEVEL_WARN 2U
#define FML_LOG_LEVEL_INFO 3U
#define FML_LOG_LEVEL_DEBUG 4U

/* 兼容旧短名；新增代码优先用全名。 */
#define FML_LOG_LEVEL_CRIT FML_LOG_LEVEL_CRITICAL
#define FML_LOG_LEVEL_ERR FML_LOG_LEVEL_ERROR
#define FML_LOG_LEVEL_INF FML_LOG_LEVEL_INFO
#define FML_LOG_LEVEL_DBG FML_LOG_LEVEL_DEBUG

/* 原始字节输出：只给 banner/十进制拼装用，不构成一行带标签的日志。 */
void fml_log_puts(const char *s);
void fml_log_put_dec(int value);

/* FML 自己的模块日志：`[FML][mod] msg`。 */
void fml_log_mod_puts(uint8_t level, const char *mod, const char *s);

/*
 * 带层标签和模块标签的输出：`[LAYER][mod] msg`。
 * APL/BSL/OSL/HAL 的日志前端各自传入自己的层名；FML 自己的宏固定传 "FML"。
 * mod 为空时输出 `[?]`，保证每行都能看出模块归属。
 */
void fml_log_layer_mod_puts(uint8_t level, const char *layer,
                            const char *mod, const char *s);

/* 运行期日志等级；非法值钳到 0..4。 */
void fml_log_set_level(uint8_t level);
uint8_t fml_log_get_level(void);
const char *fml_log_level_name(uint8_t level);

/* 把 fml 环形里保留的最后 256 B 日志倒到 UART（只给 panic 路径用）。 */
void fml_log_dump_ring(void);

/*
 * 启动 banner（"<工程名>: <实例> <波特率> debug ready"），随后追加
 * `[FML][fw] version <YYYYMMDD_VNN>`；banner 本体长度保持不变。
 *
 * 实例名与波特率是板级事实，由 bsl 的 serial 提供；文案与调用时机
 * 属于 fml。返回 0 = 串口已就绪、banner 已尝试输出；-1 = bsl_serial_init()
 * 失败（USART1 起不来，AT 通道与日志同时没有）。调用方据此落 g_boot_stage=8。
 */
int fml_log_startup_banner(void);

#define FML_LOG_CRITICAL(mod, msg) \
    fml_log_mod_puts(FML_LOG_LEVEL_CRITICAL, mod, msg)
#define FML_LOG_ERROR(mod, msg) \
    fml_log_mod_puts(FML_LOG_LEVEL_ERROR, mod, msg)
#define FML_LOG_WARN(mod, msg) \
    fml_log_mod_puts(FML_LOG_LEVEL_WARN, mod, msg)
#define FML_LOG_INFO(mod, msg) \
    fml_log_mod_puts(FML_LOG_LEVEL_INFO, mod, msg)
#define FML_LOG_DEBUG(mod, msg) \
    fml_log_mod_puts(FML_LOG_LEVEL_DEBUG, mod, msg)

/* 旧宏名保留，等价于上面的全名。 */
#define FML_LOG_CRIT(mod, msg) FML_LOG_CRITICAL(mod, msg)
#define FML_LOG_ERR(mod, msg) FML_LOG_ERROR(mod, msg)
#define FML_LOG_INF(mod, msg) FML_LOG_INFO(mod, msg)
#define FML_LOG_DBG(mod, msg) FML_LOG_DEBUG(mod, msg)

#endif
