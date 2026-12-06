#ifndef FML_VFS_H
#define FML_VFS_H

#include <stdint.h>

/* 功能层极简 VFS：只做“路径 -> 节点”的静态注册与读写分发，
 * 不提供目录树、inode、缓存或挂载语义。
 *
 * 每个功能模块在自己的 fml_*.c 里定义节点，并在构造函数里注册；
 * 节点描述符必须具有静态生命周期，注册表只保存指针。
 */

typedef int (*fml_vfs_read_fn)(void *ctx, int arg, char *buf, unsigned cap);
typedef int (*fml_vfs_write_fn)(void *ctx, int arg, const char *value);

typedef struct {
    const char *path;
    const char *mode;
    const char *desc;
    fml_vfs_read_fn read;
    fml_vfs_write_fn write;
    void *ctx;
    int arg;
    unsigned order;   /* 枚举顺序，升序；用于保持既有 ls /dev 排列 */
} fml_vfs_node_t;

/* 注册/查找/枚举。重复路径或注册表满时返回负错误码。 */
int fml_vfs_register(const fml_vfs_node_t *node);
const fml_vfs_node_t *fml_vfs_lookup(const char *path);
unsigned fml_vfs_count(void);
const fml_vfs_node_t *fml_vfs_at(unsigned index);

/*
 * 注册失败次数（表满 / 路径重复）。所有调用点都在构造函数里，失败时那台设备
 * 只是不出现在 /dev，没有返回值可传；这个计数让 fml_core_init() 能把“有设备
 * 没挂上”变成 g_boot_stage=6，而不是静默少一行 ls。
 */
unsigned fml_vfs_register_errors(void);

/* 分发到节点自己的 read/write；成功返回 0，节点或回调为空返回负数。
 *
 * 约定看返回值是否"等于 0"而不是"非负"：各节点的读回调照 fml_vfs_util_text /
 * _append / _u32 的写法都返回 0，调用方（fml_shell_read_node 等）也按 != 0 判错。
 * 字节数不从这里出，buffer 以 NUL 结尾，长度自己数。 */
int fml_vfs_read(const fml_vfs_node_t *node, char *buf, unsigned cap);
int fml_vfs_write(const fml_vfs_node_t *node, const char *value);

#endif
