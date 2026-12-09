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

/*
 * 子模块标签：日志行第二对方括号里写的是"这段代码在哪个二级目录"，不是某个
 * 功能的小名（fw / clock / tpad 这类叫法已废弃）。
 *   例：fml/core/src/fml_log.c 打 `[FML][core]`，apl/hmi/src/apl_key.c 打
 *   `[APL][hmi]`。
 * 标签只由目录决定，调用方一律用宏、不写字面量：`check` 会按"宏名后缀 ==
 * 文件所在二级目录"逐条比对，写错或写顺手的老标签都会在静态检查里报出来。
 */
#define FML_LOG_SUB_AUDIO "audio"
#define FML_LOG_SUB_BUS "bus"
#define FML_LOG_SUB_COMM "comm"
#define FML_LOG_SUB_CORE "core"
#define FML_LOG_SUB_HMI "hmi"
#define FML_LOG_SUB_SENSOR "sensor"
#define FML_LOG_SUB_STORAGE "storage"

/* 原始字节输出：只给 banner/十进制拼装用，不构成一行带标签的日志。 */
void fml_log_puts(const char *s);
void fml_log_put_dec(int value);

/* FML 自己的模块日志：`[FML][mod] msg`。 */
void fml_log_mod_puts(uint8_t level, const char *mod, const char *s);

/*
 * 层标签由各层前端自己拼，本层不再提供"替别人打标签"的接口：
 * `apl_log` / `bsl_log` / `osl_log` 各自写死 `[APL]` / `[BSL]` / `[OSL]`，
 * 本层的 `fml_log_mod_puts` 写死 `[FML]`。这样"日志里的层名"只由文件所在
 * 目录决定，不可能靠传参伪造（`check` 有一条按目录的标签归属断言）。
 * 共用的是 fml_log_puts（裸字节出口，同时进 panic 环与 logcat 缓冲）
 * 和 fml_log_get_level（唯一阈值）。
 */

/* 运行期日志等级；非法值钳到 0..4。 */
void fml_log_set_level(uint8_t level);
uint8_t fml_log_get_level(void);
const char *fml_log_level_name(uint8_t level);

/* 把 fml 环形里保留的最后 256 B 日志倒到 UART（只给 panic 路径用）。 */
void fml_log_dump_ring(void);

/*
 * logcat：日志缓冲（2 KB）的读取接口。它与上面 256 B 的 panic 环是两份独立的
 * 缓冲——panic 环只服务"现场倒一次"，日志缓冲服务"回看 + 跟随"，谁也不会
 * 把谁挤掉。
 *
 * 缓冲里记的是经 fml 日志门面输出的字节（banner、[FML]/[APL] 带标签的日志）；
 * BSL/OSL 那极少数直写 hal_log 的行不经这里，因为它们的字节出口在 bsl_serial。
 * 环满后最老的字节被覆盖，丢弃量记在 lost 里，clear() 时清零。
 *
 * 读按"绝对游标"推进：seq() 给出现在已写入的总字节数，游标落在
 * [seq-count, seq) 区间内就是还能读到的窗口。环满覆盖后游标不会重放旧内容，
 * pump() 会把落后的游标推到最老字节并通过 skipped 告知丢了多少——这是
 * `logcat` 能长时间跟随而不重复的前提。
 */
unsigned fml_log_buffer_count(void);
unsigned fml_log_buffer_lost(void);
/* 累计写入字节数（绝对坐标，4 GB 回绕；窗口远小于 2^31，故差值判先后仍成立）。 */
unsigned fml_log_buffer_seq(void);
/*
 * 从 *cursor 起最多取 cap 字节；取到的字节数由返回值给出，*cursor 随之推进。
 * 返回 0 表示"没有新内容了"——跟随模式据此空转。skipped 可为 NULL，
 * 非 NULL 时写入本次因环覆盖被迫跳过的字节数。
 */
unsigned fml_log_buffer_pump(unsigned *cursor, char *buf, unsigned cap,
                             unsigned *skipped);
void fml_log_buffer_clear(void);

/* 读这一刻的 tick（ms），给 logcat 头行做时间锚点。 */
unsigned fml_log_uptime_ms(void);

/*
 * 启动 banner（`[FML][core] <工程名>: <实例> <波特率> debug ready`），随后追加
 * `[FML][core] version <YYYYMMDD_VNN>`；两行都带层/子模块标签，黄金串长度
 * 随工程名固定（当前 52 B：2 B CRLF + 12 B 标签 + 36 B 正文 + 2 B CRLF）。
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

