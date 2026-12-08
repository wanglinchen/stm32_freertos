/* 以太网 PHY 功能层：fml_eth.h
 * 把 bsl_eth 的 SMI 读数摊成 VFS 节点（挂在 /dev/eth 下）。
 * 只回答"PHY 在不在、地址多少、链路通不通、跑多少速率"；
 * 帧收发与 IP 栈不在本层，也不在本工程范围。
 */

#ifndef FML_ETH_H
#define FML_ETH_H

#include <stdint.h>

typedef struct fml_eth_dev *fml_eth_handle_t;

fml_eth_handle_t fml_eth_open(void);
void fml_eth_register_node(void);

/* 启动自检：MDIO 读到 LAN8720A 的 ID 记 1，并打一行 [FML][eth]。
 * PHY 不在板上不是本次启动的故障，失败时归零 g_bsl_last_error。 */
int fml_eth_selftest(void);

#endif /* FML_ETH_H */
