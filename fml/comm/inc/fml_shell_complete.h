/* Tab 补全：fml_shell_complete.h
 *
 * 只回答一个问题："当前行尾再按一次 Tab，该往后面追加什么字符"。
 * 不接管回显、不改行缓冲，追加动作仍由 REPL（fml_shell.c）按普通字符
 * 逐字节写口完成。
 */

#ifndef FML_SHELL_COMPLETE_H
#define FML_SHELL_COMPLETE_H

#include <stdint.h>

/*
 * line 是当前行（NUL 结尾），返回需要追加到行尾的字节数，内容写进 append
 * （cap 为 append 容量，建议 >= 24）。0 = 没有候选，或公共前缀已补完。
 *
 * 语义：
 *   · 首词补命令名，唯一命中补全后跟一个空格；
 *   · 其余 token 补 VFS 路径：唯一命中落到目录补到 '/'，落到节点补全并跟空格；
 *   · 多命中只补公共前缀（再按一次 Tab 若无可补则返回 0，等价于无候选）。
 */
unsigned fml_shell_complete(const char *line, char *append, unsigned cap);

#endif
