/* 板级电容按键（RC 充电时间法）：bsl_tpad.h
 * 目标板：野火 F429 挑战者 V2，电容键在 PA5（J78 跳帽接入，TIM2_CH1 的 AF1）。
 * 本层只做「放电 → 放开 → 测充电到约 1.8 V 的计数值」这一件事：
 * 不解释基线、不算阈值、不判接近 —— 那些安全余量属于 fml_tpad。
 * 本层不 include fml / osl。
 */

#ifndef BSL_TPAD_H
#define BSL_TPAD_H

#include <stdint.h>

#include "bsl_err.h"

/* 不透明句柄：状态在实现文件的文件级单实例里，句柄只用于类型隔离。 */
typedef struct bsl_tpad_dev *bsl_tpad_handle_t;

/* 取板级 tpad 节点句柄；构造期已注册，失败返回 0。 */
bsl_tpad_handle_t bsl_tpad_open(void);

/* 解析 DTB 的 tpad 节点、配 TIM2 + PA5。可重复调用（已就绪直接返回 OK）。 */
bsl_err_t bsl_tpad_handle_init(bsl_tpad_handle_t self);

/*
 * 采样一次：把 PA5 拉低放电 discharge-ms，再放开让 RC 充电，
 * 用 TIM2 计数返回「从 0 充到高电平门限」的 tick 数。
 * 返回值只做相对比较：手指靠近时等效电容变大，充电变慢，数值变大。
 * 超时（焊盘开路/短路/时基没跑）返回 BSL_ERR_TPAD_TIMEOUT，不返回 0。
 */
bsl_err_t bsl_tpad_handle_sample(bsl_tpad_handle_t self, uint32_t *counts);

void bsl_tpad_register_node(void);

#endif /* BSL_TPAD_H */
