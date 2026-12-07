#ifndef BSL_CAN_H
#define BSL_CAN_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 片内 bxCAN（CAN1）控制器：compatible = "brd,bxcan"。
 *
 * 这一层只管"控制器怎么收发一个帧"，不管报文语义、报文调度和上层协议：
 * 过滤器一律全通过（32 位掩码全 0），因为本工程目前没有任何 CAN 应用层约定。
 *
 * 位定时从 APB1 实际频率现算：`(APB1 / (BRP+1)) = 位时间 × 总 tq`，
 * 采样点固定 80%（TS1=16 tq / TS2=4 tq）。换主频只换 APB1 读数，不需要改常量。
 *
 * **自检不依赖外部总线**：loopback 模式下发送的帧由控制器自己收回，
 * 因此"发一帧、收一帧、逐字段比对"就能证明位定时、邮箱、过滤器、收发全链路成立，
 * 即使没有接 CAN 分析仪或第二个节点也不会假绿。
 *
 * 引脚：PB8 = CAN1_RX、PB9 = CAN1_TX（AF9）。这两个脚在板上同时是 RS485-RE 与
 * LTDC_B7 / RGB→LVDS，同一时刻只能选一路——本驱动占用期间不要同时用那两路。
 */

#define BSL_CAN_MAX_INSTANCES 2U

/* 标准帧，数据长度 0..8。扩展帧（29 位 ID）暂不支持：本板没有应用层需求，
 * 多写一条路径就多一份没有验证覆盖的代码。 */
typedef struct {
    uint32_t id;      /* 11 位标准 ID */
    uint8_t dlc;      /* 0..8 */
    uint8_t data[8];
} bsl_can_frame_t;

typedef struct bsl_can_dev *bsl_can_handle_t;

bsl_err_t bsl_can_handle_init(bsl_can_handle_t self);

/* 位定时在 bsl_can_handle_init 里按 DTB 的 bitrate 算一次；本工程不做运行期改速率，
 * 所以不开 set_bitrate —— 没有消费者的 API 就是没被测过的代码。 */

/* 1 = loopback（自发自收，不占总线），0 = normal。切换内部会重新进出初始化模式。 */
bsl_err_t bsl_can_handle_set_loopback(bsl_can_handle_t self, int enable);

/* 发一帧。返回时已确认该帧被控制器接受（TSR.TME 位回落），不是"塞进邮箱就走"。 */
bsl_err_t bsl_can_handle_send(bsl_can_handle_t self, const bsl_can_frame_t *frame);

/* 取一帧。队列空返回 BSL_ERR_CAN_EMPTY（0 帧不是错误，是"现在没有"）。 */
bsl_err_t bsl_can_handle_recv(bsl_can_handle_t self, bsl_can_frame_t *frame);

uint32_t bsl_can_handle_bitrate(bsl_can_handle_t self);
int bsl_can_handle_is_loopback(bsl_can_handle_t self);

/* CAN1_RX 引脚当前是否为显性电平（0 = 显性）。退出初始化必须先在 RX 上
 * 收到 11 个连续隐性位；返回 1 就是"这根线被外部拉住、控制器出不了初始化"。 */
int bsl_can_handle_rx_dominant(bsl_can_handle_t self);

bsl_can_handle_t bsl_can_open(unsigned index);
void bsl_can_register_node(void);

#endif /* BSL_CAN_H */
