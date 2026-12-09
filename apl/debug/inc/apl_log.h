#ifndef APL_LOG_H
#define APL_LOG_H

/*
 * 应用层日志接口：APL 只调本层接口，不直接 include fml_log.h。
 * 输出行统一带 [APL][模块] 标签；模块名由调用方显式传入。
 * 实际格式化、ring、等级过滤与 UART 出口仍由 fml_log 统一负责。
 *
 * 0 CRITICAL < 1 ERROR < 2 WARN < 3 INFO < 4 DEBUG。
 */

#include <stdint.h>

#define APL_LOG_LEVEL_CRITICAL 0U
#define APL_LOG_LEVEL_ERROR 1U
#define APL_LOG_LEVEL_WARN 2U
#define APL_LOG_LEVEL_INFO 3U
#define APL_LOG_LEVEL_DEBUG 4U

/* 兼容旧短名；新增代码优先用全名。 */
#define APL_LOG_LEVEL_CRIT APL_LOG_LEVEL_CRITICAL
#define APL_LOG_LEVEL_ERR APL_LOG_LEVEL_ERROR
#define APL_LOG_LEVEL_INF APL_LOG_LEVEL_INFO
#define APL_LOG_LEVEL_DBG APL_LOG_LEVEL_DEBUG

/*
 * 子模块标签：第二对方括号显示"这段代码在哪个二级目录"（core / debug / hmi /
 * main），不是功能小名。调用方只用宏、不写字面量——`check` 按"宏名后缀 ==
 * 文件所在二级目录"逐条比对，例如 apl/hmi/src/apl_key.c 打 `[APL][hmi]`。
 */
#define APL_LOG_SUB_CORE "core"
#define APL_LOG_SUB_DEBUG "debug"
#define APL_LOG_SUB_HMI "hmi"
#define APL_LOG_SUB_MAIN "main"

void apl_log_mod_puts(uint8_t level, const char *mod, const char *s);

/* 启动 banner 由 fml_log_startup_banner() 提供，main 直接调；本层不再包一层
 * 只做转发的同名函数（少一个符号、少一层没有语义的中转）。 */

#define APL_LOG_CRITICAL(mod, msg) \
    apl_log_mod_puts(APL_LOG_LEVEL_CRITICAL, mod, msg)
#define APL_LOG_ERROR(mod, msg) \
    apl_log_mod_puts(APL_LOG_LEVEL_ERROR, mod, msg)
#define APL_LOG_WARN(mod, msg) \
    apl_log_mod_puts(APL_LOG_LEVEL_WARN, mod, msg)
#define APL_LOG_INFO(mod, msg) \
    apl_log_mod_puts(APL_LOG_LEVEL_INFO, mod, msg)
#define APL_LOG_DEBUG(mod, msg) \
    apl_log_mod_puts(APL_LOG_LEVEL_DEBUG, mod, msg)

/* 旧宏名保留，等价于上面的全名。 */
#define APL_LOG_CRIT(mod, msg) APL_LOG_CRITICAL(mod, msg)
#define APL_LOG_ERR(mod, msg) APL_LOG_ERROR(mod, msg)
#define APL_LOG_INF(mod, msg) APL_LOG_INFO(mod, msg)
#define APL_LOG_DBG(mod, msg) APL_LOG_DEBUG(mod, msg)

#endif
