#ifndef OSL_LOG_H
#define OSL_LOG_H

/*
 * OS 抽象层日志接口：OSL 只通过本层接口打印，输出行带 [OSL][模块] 标签。
 * 出口复用 osl_boot 的调试 UART 钩子；banner 之前 writer 未注册时静默，
 * 不反向依赖 bsl/fml。模块名为空时输出 `[?]`。
 *
 * 等级阈值只有一份，在 hal_log；OSL 在 HAL 允许的边上直接查。
 * 0 CRITICAL < 1 ERROR < 2 WARN < 3 INFO < 4 DEBUG。
 */

#include <stdint.h>

#define OSL_LOG_LEVEL_CRITICAL 0U
#define OSL_LOG_LEVEL_ERROR 1U
#define OSL_LOG_LEVEL_WARN 2U
#define OSL_LOG_LEVEL_INFO 3U
#define OSL_LOG_LEVEL_DEBUG 4U

/* 兼容旧短名；新增代码优先用全名。 */
#define OSL_LOG_LEVEL_CRIT OSL_LOG_LEVEL_CRITICAL
#define OSL_LOG_LEVEL_ERR OSL_LOG_LEVEL_ERROR
#define OSL_LOG_LEVEL_INF OSL_LOG_LEVEL_INFO
#define OSL_LOG_LEVEL_DBG OSL_LOG_LEVEL_DEBUG

/*
 * 子模块标签：第二对方括号显示"这段代码在哪个二级目录"（core / panic /
 * vendor），不是功能小名。调用方只用宏、不写字面量——`check` 按"宏名后缀 ==
 * 文件所在二级目录"逐条比对。
 */
#define OSL_LOG_SUB_CORE "core"
#define OSL_LOG_SUB_PANIC "panic"
#define OSL_LOG_SUB_VENDOR "vendor"

void osl_log_mod_puts(uint8_t level, const char *mod, const char *s);

/*
 * 日志行装配：把 `[tag][模块] 正文` 拼进调用方给的行缓冲，返回写入长度
 * （不含 '\0'），超长按 cap 截断。osl 是所有层都可调的无层级支撑库，
 * 所以这一段"一行怎么拼"只在这里有一份实现：各层自己决定 tag（层名）
 * 与出口（有的进 panic 环、有的直写 UART），拼装与截断语义只有一处，
 * 不会出现某一层截断算错、把半行喂给驱动。
 *
 * 一次拼完整行再出口是行原子性的前提：分几次写，任务在中间被切走，
 * 线上就是本行的前缀挂着别人的正文。
 */
unsigned osl_log_line_build(char *dst, unsigned cap, const char *tag,
                            const char *mod, const char *s);

#define OSL_LOG_CRITICAL(mod, msg) \
    osl_log_mod_puts(OSL_LOG_LEVEL_CRITICAL, mod, msg)
#define OSL_LOG_ERROR(mod, msg) \
    osl_log_mod_puts(OSL_LOG_LEVEL_ERROR, mod, msg)
#define OSL_LOG_WARN(mod, msg) \
    osl_log_mod_puts(OSL_LOG_LEVEL_WARN, mod, msg)
#define OSL_LOG_INFO(mod, msg) \
    osl_log_mod_puts(OSL_LOG_LEVEL_INFO, mod, msg)
#define OSL_LOG_DEBUG(mod, msg) \
    osl_log_mod_puts(OSL_LOG_LEVEL_DEBUG, mod, msg)

/* 旧宏名保留，等价于上面的全名。 */
#define OSL_LOG_CRIT(mod, msg) OSL_LOG_CRITICAL(mod, msg)
#define OSL_LOG_ERR(mod, msg) OSL_LOG_ERROR(mod, msg)
#define OSL_LOG_INF(mod, msg) OSL_LOG_INFO(mod, msg)
#define OSL_LOG_DBG(mod, msg) OSL_LOG_DEBUG(mod, msg)

#endif
