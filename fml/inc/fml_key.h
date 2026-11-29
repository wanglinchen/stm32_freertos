#ifndef FML_KEY_H
#define FML_KEY_H

#include "fml_core.h"

#include <stdint.h>

/*
 * 功能层按键事件：消抖、短按、长按、双键组合。
 *
 * 本层只输出事件，不关心“Home/息屏/消音/锁屏”这些业务语义；映射在 apl_key。
 * 20 ms 轮询一次，输入端 100 ms 消抖，长按 2 s，双键组合 5 s。
 */

#define FML_KEY_DEBOUNCE_MS 100U
#define FML_KEY_LONG_MS 2000U
#define FML_KEY_COMBO_MS 5000U
#define FML_KEY_EVENT_MAX 2U

typedef enum {
    FML_KEY_EVENT_NONE = 0,
    FML_KEY_EVENT_KEY1_SHORT,
    FML_KEY_EVENT_KEY1_LONG,
    FML_KEY_EVENT_KEY2_SHORT,
    FML_KEY_EVENT_KEY2_LONG,
    FML_KEY_EVENT_COMBO,
} fml_key_event_t;

typedef struct fml_key_dev *fml_key_handle_t;

typedef struct {
    int (*init)(fml_key_handle_t self);
    /* 返回事件数（0..max）；读失败返回负的 bsl_err_t。 */
    int (*poll)(fml_key_handle_t self,
                uint32_t now_ms,
                fml_key_event_t *events,
                unsigned max);
} fml_key_ops_t;

fml_key_handle_t fml_key_open(void);
int fml_key_handle_init(fml_key_handle_t self);
int fml_key_handle_poll(fml_key_handle_t self,
                        uint32_t now_ms,
                        fml_key_event_t *events,
                        unsigned max);
void fml_key_register_node(void);

#endif /* FML_KEY_H */
