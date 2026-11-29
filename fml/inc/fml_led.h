#ifndef FML_LED_H
#define FML_LED_H

#include "bsl_led.h"

#include <stdint.h>

/*
 * 功能层 LED 控制：把“颜色”映射成板级驱动的三路 PWM 亮度。
 *
 * 句柄模型与 Linux 缩微版一致：
 *   - fml_led_open() 从 fml_core 节点链表取 "led" 节点，返回不透明句柄；
 *   - fml_led_handle_init() 第一次调用时通过 bsl_led_open() 缓存 BSL 句柄，
 *     之后所有设色都走这个 BSL 句柄；
 *   - apl 只持有 fml_led_handle_t，不直接碰 bsl/fml 内部状态。
 *
 * 旧的无句柄接口保留为兼容包装，内部等价于 open + handle 调用。
 */

struct fml_led_dev;
typedef struct fml_led_dev *fml_led_handle_t;

typedef enum {
    FML_LED_OFF = 0,
    FML_LED_RED = 1,
    FML_LED_GREEN = 2,
    FML_LED_BLUE = 4,
    FML_LED_YELLOW = 3,  /* R + G */
    FML_LED_MAGENTA = 5, /* R + B */
    FML_LED_CYAN = 6,    /* G + B */
    FML_LED_WHITE = 7,   /* R + G + B */
} fml_led_color_t;

typedef struct {
    int (*init)(fml_led_handle_t self);
    int (*set)(fml_led_handle_t self, fml_led_color_t color);
    int (*set_level)(fml_led_handle_t self, uint8_t red, uint8_t green, uint8_t blue);
} fml_led_ops_t;

/* 从 fml_core 节点链表取 LED 句柄；未注册返回 NULL。 */
fml_led_handle_t fml_led_open(void);

/* 句柄接口；0 = 成功，负值 = DTB/引脚/PWM 或颜色越界。 */
int fml_led_handle_init(fml_led_handle_t self);
int fml_led_handle_set(fml_led_handle_t self, fml_led_color_t color);
int fml_led_handle_set_level(fml_led_handle_t self,
                             uint8_t red, uint8_t green, uint8_t blue);

/* 兼容旧调用点。 */
int fml_led_init(void);
int fml_led_set(fml_led_color_t color);
int fml_led_set_level(uint8_t red, uint8_t green, uint8_t blue);

/* 由 fml_led.c 的构造函数调用，向 fml_core 链表登记 "led" 节点。 */
void fml_led_register_node(void);

#endif
