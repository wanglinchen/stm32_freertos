#ifndef APL_LED_H
#define APL_LED_H

#include "fml_led.h"

#define APL_LED_OK 0
#define APL_LED_ERR_INIT 4
#define APL_LED_ERR_ARG (-1)

/*
 * 应用层 LED：任务入口只拿 fml_led_handle_t，不直接调 fml_led_* 旧接口。
 *
 * 句柄链：
 *   apl_led_open() -> fml_led_open() -> fml_core 节点链表
 *   apl_led_handle_init() -> fml_led_handle_init() -> bsl_led_handle_t
 *
 * 旧的无句柄接口保留为兼容包装；任务注册由 apl_led.c 的构造函数完成，
 * 挂进 apl_core 任务链表，与功能句柄表分离。
 */

struct apl_led_dev;
typedef struct apl_led_dev *apl_led_handle_t;

typedef struct {
    int (*init)(apl_led_handle_t self);
    int (*set)(apl_led_handle_t self, fml_led_color_t color);
    int (*set_level)(apl_led_handle_t self, uint8_t red, uint8_t green, uint8_t blue);
} apl_led_ops_t;

/* 从 fml_core 链表拿 LED 功能句柄；未注册返回 NULL。 */
apl_led_handle_t apl_led_open(void);

/* 句柄接口；init 返回 0/4，set/set_level 返回 0 或负值。 */
int apl_led_handle_init(apl_led_handle_t self);
int apl_led_handle_set(apl_led_handle_t self, fml_led_color_t color);
int apl_led_handle_set_level(apl_led_handle_t self,
                             uint8_t red, uint8_t green, uint8_t blue);

/* 兼容旧调用点。 */
int apl_led_init(void);
int apl_led_set(fml_led_color_t color);
int apl_led_set_level(uint8_t red, uint8_t green, uint8_t blue);

#endif
