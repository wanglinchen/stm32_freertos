/* 参数分区的键 id 与 /dev/cfg 注册入口：fml_cfg_node.h
 *
 * 这份头是 fml_cfg.c（格式/CRC/提交）与 fml_cfg_node.c（节点注册/分发）之间
 * 的内部契约，不进对外 API 面（对外只有 fml_cfg.h 的按键名读写）。
 * 键 id 在这里集中一次：bootloader 的 boot/inc/boot_cfg.h 镜像了同一组编号，
 * 改一处就必须同步另一处与 shell 补全表。
 */

#ifndef FML_CFG_NODE_H
#define FML_CFG_NODE_H

#include <stdint.h>

/* 普通参数 */
#define FML_CFG_ID_LOGLEVEL 1U
#define FML_CFG_ID_LED 2U
#define FML_CFG_ID_BOOTCNT 3U
/* OTA 元数据：bootloader 与本固件共用同一份键。写入方是刷机脚本（img*）
 * 与 bootloader（btry），app 只在启动成功后把 btry 清零。 */
#define FML_CFG_ID_SLOT 4U    /* 0=A 0x08010000，1=B 0x08080000 */
#define FML_CFG_ID_IMGLEN 5U  /* 生效槽镜像字节数 */
#define FML_CFG_ID_IMGHASH 6U /* 镜像 CRC32（zlib 多项式，反射） */
#define FML_CFG_ID_BTRY 7U    /* 本次镜像已尝试启动次数，0 = 上次启动已成功 */

/* id -> 键名；未知 id 返回 0。/dev 节点按 arg 取键值时用，避免把 id 常量
 * 和节点表各写一份字符串。 */
const char *fml_cfg_key_name_by_id(unsigned id);

/* 注册 /dev/cfg 全部节点。由本文件同名的构造函数调用，同时是链接根：
 * 归档成员只有被引用进镜像，ctor 才真的会跑（见 generate.py 的 MODULE_LINK_ROOTS）。 */
void fml_cfg_nodes_register(void);

#endif /* FML_CFG_NODE_H */
