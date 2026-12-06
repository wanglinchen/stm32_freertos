#ifndef FML_KEY_H
#define FML_KEY_H

#include "fml_core.h"

#include <stdint.h>

/*
 * 功能层按键事件：消抖、短按、长按、双键组合。
 *
 * 本层只输出事件，不关心“Home/息屏/消音/锁屏”这些业务语义；映射在 apl_key。
 * 20 ms 轮询一次，输入端 100 ms 消抖，长按 2 s，双键组合 5 s。
 *
 * 消抖只用来“认电平”（stable 供长按/组合判据用），不决定一次按压算不算数：
 * 按下时刻记在原始电平的下降沿上，短于消抖窗的轻触也能结算成短按。判据是
 * 物理按住时长 ≥ FML_KEY_TAP_MIN_MS —— 20 ms 轮询下单个采样点的毛刺只有
 * 20 ms，不可能凑够 40 ms。
 */

#define FML_KEY_DEBOUNCE_MS 100U
/* 一次按压的最小可信时长：低于它按毛刺处理，不产生短按事件。 */
#define FML_KEY_TAP_MIN_MS 40U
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
    /* 哨兵：始终排在所有真实事件之后，本身不是事件。
     * 上报方新增一个事件就要放在它前面，dispather 侧靠它做"表满没满"的编译期断言，
     * 少了这一条，新事件会被上层静默丢掉（旧代码是 switch 的 default: break）。 */
    FML_KEY_EVENT_COUNT,
} fml_key_event_t;

typedef struct fml_key_dev *fml_key_handle_t;

fml_key_handle_t fml_key_open(void);
int fml_key_handle_init(fml_key_handle_t self);
int fml_key_handle_poll(fml_key_handle_t self,
                        uint32_t now_ms,
                        fml_key_event_t *events,
                        unsigned max);
void fml_key_register_node(void);

#endif /* FML_KEY_H */
