#ifndef FML_CAN_H
#define FML_CAN_H

/*
 * CAN 功能层：把 bsl_can 的控制器能力摊成 /dev/can 下的节点。
 *
 * /dev/can/state      在不在（失败带原因）
 * /dev/can/bitrate    当前位速率（bit/s）
 * /dev/can/loopback   当前是否回环模式（1/0）；运行期不走回环，只有 selftest 会临时进
 * /dev/can/selftest   回环自发自收一帧并逐字段比对，1 = 全链路成立
 *
 * 没有 /dev/can/send：本工程还没有 CAN 报文语义，也没有第二个节点可以对话，
 * 开一个只能自己发给自己看的写入口，等于开一条没有验证覆盖的 API。
 */

typedef struct fml_can_dev *fml_can_handle_t;

fml_can_handle_t fml_can_open(void);
void fml_can_register_node(void);
int fml_can_selftest(void);

#endif /* FML_CAN_H */
