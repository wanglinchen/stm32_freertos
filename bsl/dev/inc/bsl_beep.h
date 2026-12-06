#ifndef BSL_BEEP_H
#define BSL_BEEP_H

#include "bsl_err.h"

/*
 * 板载蜂鸣器的板级配置与接口。
 *
 * 只负责：从 DTB `brd,gpio-beep` 解析 gpios/极性、配置 GPIO 输出、写电平。
 * 蜂鸣时长、间歇节奏与业务语义属于 fml_beep；组合入口属于 apl。
 *
 * 当前板：BEEP=PI11，高电平响；换板只改 DTS，不在本层写第二份引脚常量。
 */

struct bsl_beep_dev;
typedef struct bsl_beep_dev *bsl_beep_handle_t;

bsl_beep_handle_t bsl_beep_open(void);
bsl_err_t bsl_beep_handle_init(bsl_beep_handle_t self);
bsl_err_t bsl_beep_handle_set(bsl_beep_handle_t self, int on);
void bsl_beep_register_node(void);

#endif /* BSL_BEEP_H */
