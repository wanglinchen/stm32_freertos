/* SD 卡功能层：fml_sd.h
 * 把 bsl_sd 的认卡结果摊成 VFS 节点（挂在 /dev/sd 下）。
 * 本层不做文件系统：只回答"卡在不在、多大、第 0 块读出来对不对"。
 */

#ifndef FML_SD_H
#define FML_SD_H

#include <stdint.h>

typedef struct fml_sd_dev *fml_sd_handle_t;

fml_sd_handle_t fml_sd_open(void);
void fml_sd_register_node(void);

/* 启动自检：读第 0 块并验 0xAA55 尾签，1 = 通过。 */
int fml_sd_selftest(void);

#endif /* FML_SD_H */
