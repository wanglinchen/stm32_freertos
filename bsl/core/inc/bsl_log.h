#ifndef BSL_LOG_H
#define BSL_LOG_H

/*
 * 板级日志接口：BSL 只通过本层接口打印，输出行带 [BSL][模块] 标签。
 * 本层不能 include fml_log（bsl 的允许依赖只有 hal），所以这里直接走
 * bsl_serial 的字节出口；ring/格式化仍归 fml_log。
 * 模块名必须显式传入；为空时输出 `[?]`，保证每行都能看出模块归属。
 *
 * 等级阈值只有一份，在 hal_log；本层按等级过滤。
 * 查询走同层的 bsl_serial_log_level() 而不是直接 include hal_log.h：bsl_serial
 * 本来就是 bsl 的 UART 门口，等级读口挂在那里，省下一条 bsl_log.c → hal 的
 * 文件级层边（osl 没有对应门口，所以 osl_log 直查）。两种写法查的是同一份状态。
 * 0 CRITICAL < 1 ERROR < 2 WARN < 3 INFO < 4 DEBUG。
 */

#include <stdint.h>

#define BSL_LOG_LEVEL_CRITICAL 0U
#define BSL_LOG_LEVEL_ERROR 1U
#define BSL_LOG_LEVEL_WARN 2U
#define BSL_LOG_LEVEL_INFO 3U
#define BSL_LOG_LEVEL_DEBUG 4U

/* 兼容旧短名；新增代码优先用全名。 */
#define BSL_LOG_LEVEL_CRIT BSL_LOG_LEVEL_CRITICAL
#define BSL_LOG_LEVEL_ERR BSL_LOG_LEVEL_ERROR
#define BSL_LOG_LEVEL_INF BSL_LOG_LEVEL_INFO
#define BSL_LOG_LEVEL_DBG BSL_LOG_LEVEL_DEBUG

/*
 * 子模块标签：第二对方括号显示"这段代码在哪个二级目录"（bus / core / dev），
 * 不是功能小名。调用方只用宏、不写字面量——`check` 按"宏名后缀 == 文件所在
 * 二级目录"逐条比对。
 */
#define BSL_LOG_SUB_BUS "bus"
#define BSL_LOG_SUB_CORE "core"
#define BSL_LOG_SUB_DEV "dev"

void bsl_log_mod_puts(uint8_t level, const char *mod, const char *s);

#define BSL_LOG_CRITICAL(mod, msg) \
    bsl_log_mod_puts(BSL_LOG_LEVEL_CRITICAL, mod, msg)
#define BSL_LOG_ERROR(mod, msg) \
    bsl_log_mod_puts(BSL_LOG_LEVEL_ERROR, mod, msg)
#define BSL_LOG_WARN(mod, msg) \
    bsl_log_mod_puts(BSL_LOG_LEVEL_WARN, mod, msg)
#define BSL_LOG_INFO(mod, msg) \
    bsl_log_mod_puts(BSL_LOG_LEVEL_INFO, mod, msg)
#define BSL_LOG_DEBUG(mod, msg) \
    bsl_log_mod_puts(BSL_LOG_LEVEL_DEBUG, mod, msg)

/* 旧宏名保留，等价于上面的全名。 */
#define BSL_LOG_CRIT(mod, msg) BSL_LOG_CRITICAL(mod, msg)
#define BSL_LOG_ERR(mod, msg) BSL_LOG_ERROR(mod, msg)
#define BSL_LOG_INF(mod, msg) BSL_LOG_INFO(mod, msg)
#define BSL_LOG_DBG(mod, msg) BSL_LOG_DEBUG(mod, msg)

#endif
