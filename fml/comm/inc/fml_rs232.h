/* RS-232 功能层：fml_rs232.h
 * 把 bsl_rs232 的通道摊成 VFS 节点（挂在 /dev/rs232 下）。
 * 本层不解析 RS-232 帧/协议，只回答"这路在不在、波特率多少、回环通不通"。
 */

#ifndef FML_RS232_H
#define FML_RS232_H

#include <stdint.h>

typedef struct fml_rs232_dev *fml_rs232_handle_t;

fml_rs232_handle_t fml_rs232_open(void);
void fml_rs232_register_node(void);

/* 启动自检：HDSEL 内部回环，1 = 通过。结果同时打一行 [FML][rs232]。 */
int fml_rs232_selftest(void);

#endif /* FML_RS232_H */
