#ifndef FML_LED_H
#define FML_LED_H

#include <stdint.h>

/*
 * 功能层 LED 控制：颜色、亮度与呼吸/渐变效果都在本层实现。
 *
 * 句柄模型与 Linux 缩微版一致：
 *   - fml_led_open() 从 fml_core 节点链表取 "led" 节点，返回不透明句柄；
 *   - fml_led_handle_init/set/set_level() 直接调用本文件 fml_led_dev_*，不经 ops 表；
 *   - 首次 init 通过 bsl_led_open() 缓存 BSL 句柄，之后所有设色都走这个 BSL 句柄；
 *   - 呼吸/渐变只算亮度序列，实际等待由调用方传入 delay 回调，fml 不依赖 osl；
 *   - apl 只持有 fml_led_handle_t，用 delay 回调把效果接到自己的任务节拍上。
 *
 * 旧的无句柄接口保留为兼容包装，内部等价于 open + handle 调用。
 */

struct fml_led_dev;
typedef struct fml_led_dev *fml_led_handle_t;

/* 效果节拍由调用方提供：fml 只负责“什么时候该写什么亮度”，不拥有延时实现。 */
typedef void (*fml_led_delay_fn)(uint32_t ms);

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

/* 从 fml_core 节点链表取 LED 句柄；未注册返回 NULL。 */
fml_led_handle_t fml_led_open(void);

/* 句柄接口；0 = 成功，负值 = DTB/引脚/PWM 或颜色越界。 */
int fml_led_handle_init(fml_led_handle_t self);
int fml_led_handle_set(fml_led_handle_t self, fml_led_color_t color);
int fml_led_handle_set_level(fml_led_handle_t self,
                             uint8_t red, uint8_t green, uint8_t blue);

/*
 * shell 手动接管：set_manual_level 会置 manual 标志并直接写亮度，上电动画
 * 检测到 manual 后停止写，直到 release_manual 把控制权还给动画。
 * get_level 返回最近一次写入的三通道值；manual_active 返回当前是否被手动接管。
 */
int fml_led_handle_set_manual_level(fml_led_handle_t self,
                                    uint8_t red, uint8_t green, uint8_t blue);
int fml_led_handle_get_level(fml_led_handle_t self,
                             uint8_t *red, uint8_t *green, uint8_t *blue);
int fml_led_handle_manual_active(fml_led_handle_t self);
int fml_led_handle_release_manual(fml_led_handle_t self);

/* 功能效果：单色呼吸 / 彩灯渐变 / 上电循环。
 * delay 由调用方提供；channel 只接受 0/1/2（R/G/B）。 */
void fml_led_handle_breathe(fml_led_handle_t self, unsigned channel,
                            fml_led_delay_fn delay);
void fml_led_handle_gradient(fml_led_handle_t self, fml_led_delay_fn delay);
void fml_led_handle_play(fml_led_handle_t self,
                         fml_led_delay_fn delay) __attribute__((noreturn));

/* 兼容旧调用点。 */
int fml_led_init(void);
int fml_led_set(fml_led_color_t color);
int fml_led_set_level(uint8_t red, uint8_t green, uint8_t blue);

/* 由 fml_led.c 的构造函数调用，向 fml_core 链表登记 "led" 节点。 */
void fml_led_register_node(void);

#endif
