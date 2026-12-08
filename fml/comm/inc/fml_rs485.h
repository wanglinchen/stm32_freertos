/* RS-485 功能层：fml_rs485.h
 * 把 bsl_rs485 的半双工通道摊成 VFS 节点（挂在 /dev/rs485 下）。
 * 本层不做 Modbus / 自定义帧，只回答"这路在不在、波特率多少、方向脚谁在、
 * 一趟发送是否上了线"。
 */

#ifndef FML_RS485_H
#define FML_RS485_H

#include <stdint.h>

typedef struct fml_rs485_dev *fml_rs485_handle_t;

fml_rs485_handle_t fml_rs485_open(void);
void fml_rs485_register_node(void);

/* 启动自检：DE 抬发 "RS485" 再等 TC，1 = 通过。结果同时打一行 [FML][rs485]。 */
int fml_rs485_selftest(void);

#endif /* FML_RS485_H */
