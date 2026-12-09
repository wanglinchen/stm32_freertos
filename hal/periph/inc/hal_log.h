#ifndef HAL_LOG_H
#define HAL_LOG_H

/*
 * HAL 层日志接口：HAL 只通过本层接口打印，输出行带 [HAL][模块] 标签。
 * HAL 是叶子层，不能 include 上层；因此这里只保存一个写口函数指针，
 * 由 bsl 在串口初始化完成后通过 hal_log_set_writer() 注册。
 * 未注册前静默，不反向依赖 bsl/fml。模块名为空时输出 `[?]`。
 *
 * 日志等级是全工程统一的一份运行期状态，存放在本层：
 *   0 CRITICAL < 1 ERROR < 2 WARN < 3 INFO < 4 DEBUG
 * 阈值越大打印越多；每条日志的等级 <= 当前阈值才输出。
 * BSL/OSL 直接查本层，FML/APL 经 bsl_serial / fml_log 间接查同一份状态。
 */

#include <stdint.h>

#define HAL_LOG_LEVEL_CRITICAL 0U
#define HAL_LOG_LEVEL_ERROR 1U
#define HAL_LOG_LEVEL_WARN 2U
#define HAL_LOG_LEVEL_INFO 3U
#define HAL_LOG_LEVEL_DEBUG 4U

/* 兼容旧短名；新增代码优先用全名。 */
#define HAL_LOG_LEVEL_CRIT HAL_LOG_LEVEL_CRITICAL
#define HAL_LOG_LEVEL_ERR HAL_LOG_LEVEL_ERROR
#define HAL_LOG_LEVEL_INF HAL_LOG_LEVEL_INFO
#define HAL_LOG_LEVEL_DBG HAL_LOG_LEVEL_DEBUG

#ifndef HAL_LOG_LEVEL_DEFAULT
#define HAL_LOG_LEVEL_DEFAULT HAL_LOG_LEVEL_INFO
#endif

/*
 * 子模块标签：第二对方括号显示"这段代码在哪个二级目录"（arch / chip /
 * periph），不是功能小名。调用方只用宏、不写字面量——`check` 按"宏名后缀 ==
 * 文件所在二级目录"逐条比对。
 */
#define HAL_LOG_SUB_ARCH "arch"
#define HAL_LOG_SUB_CHIP "chip"
#define HAL_LOG_SUB_PERIPH "periph"

void hal_log_set_writer(int (*writer)(const char *buf, int len));
void hal_log_set_level(uint8_t level);
uint8_t hal_log_level(void);
int hal_log_level_allows(uint8_t level);
void hal_log_mod_puts(uint8_t level, const char *mod, const char *s);

#define HAL_LOG_CRITICAL(mod, msg) \
    hal_log_mod_puts(HAL_LOG_LEVEL_CRITICAL, mod, msg)
#define HAL_LOG_ERROR(mod, msg) \
    hal_log_mod_puts(HAL_LOG_LEVEL_ERROR, mod, msg)
#define HAL_LOG_WARN(mod, msg) \
    hal_log_mod_puts(HAL_LOG_LEVEL_WARN, mod, msg)
#define HAL_LOG_INFO(mod, msg) \
    hal_log_mod_puts(HAL_LOG_LEVEL_INFO, mod, msg)
#define HAL_LOG_DEBUG(mod, msg) \
    hal_log_mod_puts(HAL_LOG_LEVEL_DEBUG, mod, msg)

/* 旧宏名保留，等价于上面的全名。 */
#define HAL_LOG_CRIT(mod, msg) HAL_LOG_CRITICAL(mod, msg)
#define HAL_LOG_ERR(mod, msg) HAL_LOG_ERROR(mod, msg)
#define HAL_LOG_INF(mod, msg) HAL_LOG_INFO(mod, msg)
#define HAL_LOG_DBG(mod, msg) HAL_LOG_DEBUG(mod, msg)

#endif
