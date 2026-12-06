/* HAL 层日志接口：hal_log.c
 * 只做 [HAL][模块] 标签拼接；HAL 是叶子层，写口由 bsl 注册，未注册时静默。
 * 运行期日志等级也在这里：全工程只有这一份阈值，BSL/OSL 直接查，FML/APL 间接查。
 */

#include "hal_log.h"

#include <stddef.h>

static int (*s_hal_log_writer)(const char *buf, int len);
static volatile uint8_t s_hal_log_level = (uint8_t)HAL_LOG_LEVEL_DEFAULT;

static void hal_log_write(const char *s)
{
    int len = 0;

    if (s == NULL || s_hal_log_writer == NULL) {
        return;
    }
    while (s[len] != '\0') {
        len++;
    }
    (void)s_hal_log_writer(s, len);
}

void hal_log_set_writer(int (*writer)(const char *buf, int len))
{
    s_hal_log_writer = writer;
}

void hal_log_set_level(uint8_t level)
{
    if (level > HAL_LOG_LEVEL_DEBUG) {
        level = HAL_LOG_LEVEL_DEBUG;
    }
    s_hal_log_level = level;
}

uint8_t hal_log_level(void)
{
    return s_hal_log_level;
}

int hal_log_level_allows(uint8_t level)
{
    return (level <= s_hal_log_level) ? 1 : 0;
}

void hal_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    if (hal_log_level_allows(level) == 0) {
        return;
    }
    hal_log_write("[HAL][");
    hal_log_write((mod != NULL && mod[0] != '\0') ? mod : "?");
    hal_log_write("] ");
    hal_log_write(s);
}
