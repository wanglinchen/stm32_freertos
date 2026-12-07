#ifndef FML_SDRAM_H
#define FML_SDRAM_H

/* SDRAM 功能层：fml_sdram.h
 * 把 FMC SDRAM 的"在不在、多大、写读对不对"摊成 /dev/sdram 下的节点。
 * 不做内存分配、不做堆管理 —— 谁用这块内存、怎么切，是应用层的事。
 */

#include "bsl_sdram.h"

typedef struct fml_sdram_dev *fml_sdram_handle_t;

fml_sdram_handle_t fml_sdram_open(void);
int fml_sdram_selftest(void);
void fml_sdram_register_node(void);

#endif /* FML_SDRAM_H */
