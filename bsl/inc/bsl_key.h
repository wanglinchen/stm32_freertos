#ifndef BSL_KEY_H
#define BSL_KEY_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板载两键的板级读取：只负责从 DTB 解析 gpios/极性、配置 GPIO 输入并回读电平。
 * 消抖、短按/长按/组合判断属于 fml_key；功能映射属于 apl_key。
 *
 * 当前板：KEY1=PA0、KEY2=PC13，均按下为高。换板只改 DTS，不在本层写第二份
 * 引脚常量。
 */

#define BSL_KEY_COUNT 2U

#define BSL_KEY_MASK_KEY1 (1U << 0)
#define BSL_KEY_MASK_KEY2 (1U << 1)

typedef struct bsl_key_dev *bsl_key_handle_t;

typedef struct {
    bsl_err_t (*init)(void);
    /* 返回位掩码：bit0=KEY1、bit1=KEY2，1=按下。 */
    bsl_err_t (*read)(unsigned *mask);
} bsl_key_ops_t;

bsl_err_t bsl_key_handle_init(bsl_key_handle_t self);
bsl_err_t bsl_key_handle_read(bsl_key_handle_t self, unsigned *mask);

bsl_key_handle_t bsl_key_open(void);
void bsl_key_register_node(void);

#endif /* BSL_KEY_H */
