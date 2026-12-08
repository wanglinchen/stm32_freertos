/* RS-485 半双工通道：bsl_rs485.h
 *
 * 板级事实（原理图 Page 7）：U8 = SIT3088EESA。RO(pin1) → 网络 485_R，
 * DI(pin4) ← 网络 485_D，/RE(pin2) 与 DE(pin3) **同接 PB8**（高=发送、
 * 低=接收）；485_D/485_R 经跳帽 J40 选到 USART2（PD5=TX、PD6=RX，AF7）。
 * A/B 侧有 R41 120 Ω 终端与 J15 跳帽。
 *
 * 与 CAN 的取舍：J40 只有一组跳帽，CAN 收发器（U7，TXD/RXD=PB8/PB9）与
 * USART2 二选一；PB8 又同时是 CAN1_RX 与 RS-485 的 RE/DE。DTS 里用
 * status 显式表达谁在场，两个节点不能同时 okay。
 *
 * 收发不是对称的：发送前要把 DE 抬起来、等最后一位真的移出（TC），才允许
 * 放下 DE 回到接收态；否则收发器会在字节中间被关掉，线上被截成半截。
 * 这一条是本文件与 bsl_rs232 的唯一实质差别 —— 其余仍复用 bsl_uart_port /
 * bsl_uart，不抄第二份寄存器动作。
 *
 * 本层不 include fml / osl。
 */

#ifndef BSL_RS485_H
#define BSL_RS485_H

#include <stdint.h>

typedef struct bsl_rs485_dev *bsl_rs485_handle_t;

/* 取第 index 路（本板只有 0）。返回静态句柄，未 init 前不可用。 */
bsl_rs485_handle_t bsl_rs485_open(unsigned index);

/* 校验 DTB 并开 USART2 + 配 DE 脚。失败时句柄保持不可用。 */
int bsl_rs485_handle_init(bsl_rs485_handle_t self);

const char *bsl_rs485_handle_label(bsl_rs485_handle_t self);
uint32_t bsl_rs485_handle_baud(bsl_rs485_handle_t self);

/* 半双工发送：DE 拉高 → 排空 TX 环直写 → 等 TC → DE 拉低。
 * 返回真正写进 DR 的字节数（不是 len 就是失败前缀，调用方据此回滚）。 */
int bsl_rs485_handle_write(bsl_rs485_handle_t self, const char *buf, int len);

int bsl_rs485_handle_read_byte(bsl_rs485_handle_t self, char *out);

/* 当前方向：1 = 正在驱动总线（发送中），0 = 接收。给 /dev/rs485/de 用。 */
uint32_t bsl_rs485_handle_de(bsl_rs485_handle_t self);

/* 自检：DE 抬发 "RS485" → 等 TC → DE 放回接收，全程不依赖 A/B 回环。
 * 证明的是"USART2 时钟/波特率/引脚复用成立 + DE 脚真的能翻转"；
 * 差动侧是否通要看 J40 跳帽，节点文本里如实写明，不假装跑过。 */
int bsl_rs485_handle_self_test(bsl_rs485_handle_t self);

uint32_t bsl_rs485_rx_dropped(bsl_rs485_handle_t self);
uint32_t bsl_rs485_rx_errors(bsl_rs485_handle_t self);
uint32_t bsl_rs485_tx_dropped(bsl_rs485_handle_t self);

#endif /* BSL_RS485_H */
