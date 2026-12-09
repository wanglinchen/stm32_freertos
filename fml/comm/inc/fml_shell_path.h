/* shell 的 VFS 路径底座：fml_shell_path.h
 *
 * ls / cd / 补全都要做同一批"扁平节点表上模拟目录"的判断：拼接、判目录、
 * 取下一段名字、数长度。这些以前是 fml_shell_cmd.c 里的四个 static，补全
 * 拆出去后两个翻译单元都要用，索性给它们一个自己的 .c/.h——同一份实现、
 * 同一份"目录是合成出来的"口径，不在两处各写一遍。
 */

#ifndef FML_SHELL_PATH_H
#define FML_SHELL_PATH_H

#include <stdint.h>

/* NUL 结尾字符串长度；s 为 0 返回 0。 */
unsigned fml_shell_path_len(const char *s);

/* dir + "/" + name → out。dir 为根时不重复补 '/'。0 成功，-1 超 cap。 */
int fml_shell_path_join(const char *dir, const char *name, char *out,
                        unsigned cap);

/*
 * 目录是"合成"出来的：VFS 只有"路径 -> 节点"的扁平表，只要存在某个节点
 * 路径以 dir + "/" 开头，dir 就是目录；根本身永远算目录。返回 1/0。
 */
int fml_shell_path_is_dir(const char *path);

/*
 * node 路径相对 dir 的第一段名字：/dev/led/r 之于 /dev 是 "led"。返回 1 表示
 * node 在 dir 底下，0 表示不在。只取第一段，所以 /dev/uart 这种只有子节点的
 * 目录也能被列出来（同一段名字来自多个节点，去重是调用方的事）。
 */
int fml_shell_path_child_name(const char *dir, const char *node, char *out,
                              unsigned cap);

#endif
