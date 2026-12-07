#ifndef BSL_SPI_FLASH_H
#define BSL_SPI_FLASH_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板载 SPI NOR Flash：W25Q256JV（compatible = "winbond,w25q256"，SPI5 单线四根：
 * PF6=CS / PF7=SCK / PF8=SO_IO1(MISO) / PF9=SI_IO0(MOSI)，未接 WP/HOLD）。
 *
 * 本层只做"寄存器级事实"：JEDEC ID 对表、状态寄存器读、按字节读、按页写、
 * 按扇区擦。文件系统、坏块管理、磨损均衡全部留上层（本层不认 4 KB 扇区以外的单位）。
 *
 * 写路径是有意"只提供 API、不开 VFS 口子"：`cat` 只能读，误擦一块 NOR 是不可逆的。
 * 要真正写数据，由上层显式调用这里的 page_program / sector_erase，并在调用方
 * 自己承担"地址对齐、先擦后写、写完回读比对"的责任。
 */

#define BSL_SPI_FLASH_MAX_INSTANCES 2U

/* W25Q 系列固定：页 256 B、扇区 4 KB、块 64 KB。 */
#define BSL_SPI_FLASH_PAGE_SIZE 256U
#define BSL_SPI_FLASH_SECTOR_SIZE 4096U

typedef struct bsl_spi_flash_dev *bsl_spi_flash_handle_t;

/* 从 DTB 第 index 个 "winbond,w25q128" 节点解析 bus-index（缺省 0）与 size（字节），
 * 初始化 SPI 总线后读 JEDEC ID 对表。重复调用幂等。 */
bsl_err_t bsl_spi_flash_handle_init(bsl_spi_flash_handle_t self);

/* JEDEC ID 三字节：厂商码 + 存储类型码 + 容量码（W25Q256 是 EF 40 19，即 32 MB）。 */
bsl_err_t bsl_spi_flash_handle_id(bsl_spi_flash_handle_t self, uint8_t *out3);

/* 状态寄存器 1（bit0 是 BUSY，bit1 是 WEL）。 */
bsl_err_t bsl_spi_flash_handle_status(bsl_spi_flash_handle_t self,
                                      uint8_t *status);

/* 容量字节数：优先取 DTB 的 size，缺省按容量码推（0x17→16 MB，0x18→32 MB）。 */
bsl_err_t bsl_spi_flash_handle_size(bsl_spi_flash_handle_t self, uint32_t *size);

/* 0x03 普通读：任意地址、任意长度（跨页也允许，读不跨页限制）。
 * 一次事务内片选保持，逐字节收。 */
bsl_err_t bsl_spi_flash_handle_read(bsl_spi_flash_handle_t self, uint32_t addr,
                                    uint8_t *buf, unsigned len);

/* 0x02 页写：要求 addr 与 len 都不越出同一 256 B 页，且目标扇区已擦过
 * （NOR 只能 1→0）。写完轮询 BUSY 直到清零或超时。 */
bsl_err_t bsl_spi_flash_handle_page_program(bsl_spi_flash_handle_t self,
                                            uint32_t addr, const uint8_t *data,
                                            unsigned len);

/* 0x20 扇区擦（4 KB）：addr 会按扇区对齐后下发。返回前等 BUSY 清零。 */
bsl_err_t bsl_spi_flash_handle_sector_erase(bsl_spi_flash_handle_t self,
                                            uint32_t addr);

bsl_spi_flash_handle_t bsl_spi_flash_open(unsigned index);
void bsl_spi_flash_register_node(void);

#endif /* BSL_SPI_FLASH_H */
