#ifndef FML_BEEP_H
#define FML_BEEP_H

#include <stdint.h>

/*
 * 功能层蜂鸣器：开关状态与读取。
 *
 * bsl 只给 GPIO 电平接口；本层负责“响多久、停多久”的功能语义，
 * 定时由调用方决定（当前没有调用点，短鸣能力随零调用 API 一并收掉，
 * 要恢复时在 apl 里按 `set(1) → osl_thread_delay_ms(n) → set(0)` 组合）。
 * 与 fml_led 一样，fml 不依赖 osl。
 */

struct fml_beep_dev;
typedef struct fml_beep_dev *fml_beep_handle_t;

fml_beep_handle_t fml_beep_open(void);

/* 0 = 成功，负值 = bsl 错误码。 */
int fml_beep_handle_init(fml_beep_handle_t self);
int fml_beep_handle_set(fml_beep_handle_t self, int on);
/* 返回最近一次写入的开关状态：0=关，1=开。 */
int fml_beep_handle_get(fml_beep_handle_t self, int *on);

/* 上电初始化（由 apl/fml 启动链调用），失败返回负错误码。 */
int fml_beep_init(void);

/* 由 fml_beep.c 的构造函数调用，向 fml_core 链表登记 "beep" 节点。 */
void fml_beep_register_node(void);

#endif /* FML_BEEP_H */
