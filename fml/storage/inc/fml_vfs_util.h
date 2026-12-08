#ifndef FML_VFS_UTIL_H
#define FML_VFS_UTIL_H

#include <stdint.h>

/* 供 fml 内部 VFS 节点回调使用的文本/数值转换工具。
 * 定义在 fml/storage/src/fml_vfs_util.c，只此一份：曾经写成 static inline，
 * 23 个目标文件各留一份副本，镜像里 55 份共 5.7 KB——回调都是冷路径，
 * 不值得为省一次调用把同一段代码复制二十多遍。放在 fml/storage/inc 只是
 * 为了让各功能模块直接 include，不属于公开 API。 */

unsigned fml_vfs_util_len(const char *text);
int fml_vfs_util_text(char *buf, unsigned cap, const char *text);
int fml_vfs_util_append(char *buf, unsigned cap, const char *text);
int fml_vfs_util_u32(char *buf, unsigned cap, uint32_t value);
int fml_vfs_util_parse_u32(const char *text, uint32_t *out);
int fml_vfs_util_eq(const char *a, const char *b);

#endif
