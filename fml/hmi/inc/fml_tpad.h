/* 电容键功能层：fml_tpad.h
 * 在 bsl_tpad 的原始充电 tick 上做基线、阈值与"按下"判定。
 * 只判按/不按，不提供悬停或接近档位（实测贴近 +29 tick 与静止 +6 tick
 * 差不到一个可靠阈值，硬做只会得到一堆误触）。本层不碰寄存器，
 * 也不做业务动作（亮屏/响铃在 apl）。
 */

#ifndef FML_TPAD_H
#define FML_TPAD_H

#include <stdint.h>

typedef struct fml_tpad_dev *fml_tpad_handle_t;

/* 按下/松开阈值：用相对基线增量的绝对 tick 数，不用百分比——
 * baseline 随板面漂移，比例阈值会跟着变，实测余量无法用比例表达。
 * 实测（本板，10 MHz 时基）：静止 +6、贴近 +29、触摸 +693。 */
#define FML_TPAD_PRESS_DELTA 65U
#define FML_TPAD_RELEASE_DELTA 32U

fml_tpad_handle_t fml_tpad_open(void);

/* 取 5 次中值定基线；基线超出合理窗口返回负数（焊盘开路 / 跳帽未盖 / 时基错）。 */
int fml_tpad_handle_init(fml_tpad_handle_t self);

/* 采一次样：更新基线与按下状态，raw 可为 NULL。 */
int fml_tpad_handle_read(fml_tpad_handle_t self, uint32_t *raw, int *pressed);

/* 上电自检：初始化 + 判基线窗口。0 = 正常，负 = bsl 具体错误码。 */
int fml_tpad_selftest(void);

void fml_tpad_register_node(void);

#endif /* FML_TPAD_H */
