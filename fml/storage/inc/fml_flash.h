#ifndef FML_FLASH_H
#define FML_FLASH_H

/*
 * SPI NOR Flash 功能层：把 bsl_spi_flash 的寄存器事实摊成 /dev/flash 下的节点。
 *
 * 只回答四件事：这颗是谁（id，JEDEC 三字节）、状态寄存器是多少（status）、
 * 容量多大（size）、开头读到什么（dump，前 16 字节十六进制）。
 *
 * **不提供写节点**：`cat` 只能读，误擦一块 NOR 不可逆。写路径在 bsl_spi_flash 里
 * 有 page_program / sector_erase 的 API，由需要写的一方显式调用并自己承担
 * "先擦后写、写完回读比对"的责任；文件系统与磨损均衡也都在上层，不在这里。
 */

typedef struct fml_flash_dev *fml_flash_handle_t;

fml_flash_handle_t fml_flash_open(void);
int fml_flash_handle_init(fml_flash_handle_t self);
void fml_flash_register_node(void);
int fml_flash_selftest(void);

#endif /* FML_FLASH_H */
