/* SD 卡上的 FAT32 只读层：fml_sd_fat.h
 * 目的很窄：在卡根目录里按 8.3 文件名找到固件包（FW.BIN），给出
 * 大小 + 首簇 + 整文件 CRC32，为"SD 卡导入固件"提供判定依据。
 * 不实现写、不实现长文件名（LFN 只跳过）、不实现子目录递归、不实现 exFAT。
 */
#ifndef FML_SD_FAT_H
#define FML_SD_FAT_H

#include <stdint.h>

/* 挂载（读 MBR → 分区 → FAT32 BPB）。返回 0 成功，非 0 = 失败码。 */
int fml_sd_fat_mount(void);

/* 人类可读状态：fat32 8G / none / not-fat32 / no-card / mbr-empty ... */
const char *fml_sd_fat_state(void);

/* 根目录列表（只列 8.3 普通文件与目录），写进 out，返回写入字节数。 */
int fml_sd_fat_ls(char *out, unsigned cap);

/* 根目录 + 每个一级子目录的内容（" [IMAGES]:A.BIN B.BIN"），用于看清卡里有什么。 */
int fml_sd_fat_ls_deep(char *out, unsigned cap);

/* 按 8.3 名找文件（例："FW.BIN"），成功回 0 并填 size / first_cluster。 */
int fml_sd_fat_find(const char *name, uint32_t *size, uint32_t *first_cluster);

/* 整文件 CRC32（zlib 多项式，与 boot 侧算的 imghash 同一套）。 */
int fml_sd_fat_crc32(const char *name, uint32_t *size, uint32_t *crc);

void fml_sd_fat_register_node(void);

#endif /* FML_SD_FAT_H */
