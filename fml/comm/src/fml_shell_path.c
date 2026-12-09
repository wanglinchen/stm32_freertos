/* shell 的 VFS 路径底座：fml_shell_path.c
 *
 * 四个函数都是"在扁平节点表上模拟目录"的纯逻辑，不碰 UART、不碰行缓冲，
 * 只读 fml_vfs。调用方：ls / cd（fml_shell_cmd.c）与 Tab 补全
 * （fml_shell_complete.c）。
 */

#include "fml_shell_path.h"

#include "fml_vfs.h"

#include <stdint.h>

unsigned fml_shell_path_len(const char *s)
{
    unsigned n = 0U;

    if (s == 0) {
        return 0U;
    }
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

int fml_shell_path_join(const char *dir, const char *name, char *out,
                        unsigned cap)
{
    unsigned len = 0U;
    unsigned i = 0U;

    if (dir[0] == '/' && dir[1] == '\0') {
        if (cap < 3U) {
            return -1;
        }
        out[0] = '/';
        len = 1U;
    } else {
        while (dir[len] != '\0') {
            if (len + 2U > cap) {
                return -1;
            }
            out[len] = dir[len];
            len++;
        }
        out[len] = '/';
        len++;
    }
    while (name[i] != '\0') {
        if (len + 1U >= cap) {
            return -1;
        }
        out[len] = name[i];
        len++;
        i++;
    }
    out[len] = '\0';
    return 0;
}

int fml_shell_path_is_dir(const char *path)
{
    unsigned n = fml_shell_path_len(path);
    unsigned count = fml_vfs_count();
    unsigned i;

    if (n == 1U && path[0] == '/') {
        return (count > 0U) ? 1 : 0;
    }
    for (i = 0U; i < count; i++) {
        const fml_vfs_node_t *node = fml_vfs_at(i);
        const char *p;
        unsigned k = 0U;

        if (node == 0) {
            continue;
        }
        p = node->path;
        while (k < n && p[k] == path[k]) {
            k++;
        }
        if (k == n && p[k] == '/') {
            return 1;
        }
    }
    return 0;
}

int fml_shell_path_child_name(const char *dir, const char *node, char *out,
                              unsigned cap)
{
    const char *p;
    unsigned n = 0U;

    if (node == 0 || node[0] != '/') {
        return 0;
    }
    if (dir[0] == '/' && dir[1] == '\0') {
        p = node + 1;
    } else {
        unsigned dlen = fml_shell_path_len(dir);
        unsigned k = 0U;

        while (k < dlen && node[k] == dir[k]) {
            k++;
        }
        if (k != dlen || node[k] != '/') {
            return 0;
        }
        p = node + k + 1U;
    }
    while (p[n] != '\0' && p[n] != '/' && n + 1U < cap) {
        out[n] = p[n];
        n++;
    }
    out[n] = '\0';
    return (n > 0U) ? 1 : 0;
}
