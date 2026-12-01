#ifndef FML_BEEP_H
#define FML_BEEP_H

#include <stdint.h>

/*
 * 功能层蜂鸣器：开关、单次短鸣与节奏。
 *
 * bsl 只给 GPIO 电平接口；本层负责“响多久、停多久”的功能语义。
 * 与 fml_led 一样，fml 不依赖 osl：短鸣的等待由调用方传入 delay 回调，
 * apl 组合入口把 osl_thread_delay_ms 注入进来。
 */

struct fml_beep_dev;
typedef struct fml_beep_dev *fml_beep_handle_t;

typedef void (*fml_beep_delay_fn)(uint32_t ms);

fml_beep_handle_t fml_beep_open(void);

/* 0 = 成功，负值 = bsl 错误码。 */
int fml_beep_handle_init(fml_beep_handle_t self);
int fml_beep_handle_set(fml_beep_handle_t self, int on);
int fml_beep_handle_on(fml_beep_handle_t self);
int fml_beep_handle_off(fml_beep_handle_t self);
/* 返回最近一次写入的开关状态：0=关，1=开。 */
int fml_beep_handle_get(fml_beep_handle_t self, int *on);

/* 响 on_ms 后自动关闭；delay 由调用方提供。 */
int fml_beep_handle_beep(fml_beep_handle_t self, uint32_t on_ms,
                         fml_beep_delay_fn delay);

/* 兼容无句柄调用点。 */
int fml_beep_init(void);
int fml_beep_set(int on);
int fml_beep_on(void);
int fml_beep_off(void);
int fml_beep_beep(uint32_t on_ms, fml_beep_delay_fn delay);

/* 由 fml_beep.c 的构造函数调用，向 fml_core 链表登记 "beep" 节点。 */
void fml_beep_register_node(void);

#endif /* FML_BEEP_H */
