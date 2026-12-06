/* 电容键功能层：fml_tpad.h
 * 在 bsl_tpad 的原始充电 tick 上做基线、阈值与接近判定。
 * 本层不碰寄存器，也不做业务动作（亮屏/响铃在 apl）。
 */

#ifndef FML_TPAD_H
#define FML_TPAD_H

#include <stdint.h>

typedef struct fml_tpad_dev *fml_tpad_handle_t;

/* 接近窗口：超过基线 1/8 视为有手靠近（可被触摸值轻松跨过，
 * 温漂与批次差异则落在窗口内）。 */
#define FML_TPAD_PROX_DIV 8U

fml_tpad_handle_t fml_tpad_open(void);

/* 取 5 次中值定基线；基线超出合理窗口返回负数（焊盘开路 / 跳帽未盖 / 时基错）。 */
int fml_tpad_handle_init(fml_tpad_handle_t self);

/* 采一次样：更新基线与接近状态，raw 可为 NULL。 */
int fml_tpad_handle_read(fml_tpad_handle_t self, uint32_t *raw, int *prox);

/* 上电自检：初始化 + 判基线窗口。0 = 正常，负 = bsl 具体错误码。 */
int fml_tpad_selftest(void);

void fml_tpad_register_node(void);

#endif /* FML_TPAD_H */
