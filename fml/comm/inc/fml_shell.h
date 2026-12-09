#ifndef FML_SHELL_H
#define FML_SHELL_H

/*
 * 功能层 shell：面向 /dev 设备节点的最小命令行。
 *
 * 输入来自 bsl_shell（USART3），输出也直接写回同一个口，不经过日志总开关/
 * 等级过滤。对外只有 fml_shell_init / fml_shell_poll 两个入口；下面其余声明
 * 是同一文件的各段之间的契约，也是单元测试唯一能碰到的面
 * （scripts/test/unit/test_fml_shell_*.c）。
 *
 * 命令：help / pwd / cd / ls / cat·read / echo / write / uname / uptime /
 * clear / logcat，Tab 补全命令名与路径。
 */

#include <stdint.h>

/* 行缓冲 96 B；单次 cat 最多读 80 B；cwd 32 B（够到 /dev/eeprom/selftest）；
 * 单段名字 16 B（现有最长 "selftest"/"baseline"）。 */
#define FML_SHELL_LINE_MAX 96U
#define FML_SHELL_CAT_MAX 80U
#define FML_SHELL_PATH_MAX 32U
#define FML_SHELL_NAME_MAX 16U

/* ---- 入口 ---- */
int fml_shell_init(void);
void fml_shell_poll(void);

/* ---- IO 底座 ---- */
void fml_shell_puts(const char *s);
void fml_shell_crlf(void);
void fml_shell_put_u32(uint32_t value);

int fml_shell_streq(const char *a, const char *b);
char *fml_shell_next_token(char **cursor);

/* 把 arg 归一成绝对路径写进 out；0 成功，-1 表示超出 cap。 */
int fml_shell_path_resolve(const char *arg, char *out, unsigned cap);

/* 当前目录只在 shell 这一层：对外只读，cd 通过 set 改写。 */
const char *fml_shell_cwd(void);
void fml_shell_cwd_set(const char *path);

/* ---- 路径底座 ---- */
/* NUL 结尾字符串长度；s 为 0 返回 0。 */
unsigned fml_shell_path_len(const char *s);

/* dir + "/" + name → out。dir 为根时不重复补 '/'。0 成功，-1 超 cap。 */
int fml_shell_path_join(const char *dir, const char *name, char *out,
                        unsigned cap);

/* 只要存在某个节点路径以 dir + "/" 开头，dir 就是目录；根永远算目录。 */
int fml_shell_path_is_dir(const char *path);

/* node 路径相对 dir 的第一段名字；1 = 在 dir 底下，0 = 不在。 */
int fml_shell_path_child_name(const char *dir, const char *node, char *out,
                              unsigned cap);

/* ---- Tab 补全 ---- */
/*
 * 返回需要追加到行尾的字节数，内容写进 append。0 = 没有候选，
 * 或公共前缀已补完。语义：首词补命令名；其余 token 补路径，
 * 唯一命中目录补到 '/'、节点补全并跟空格，多命中只补公共前缀。
 */
unsigned fml_shell_complete(const char *line, char *append, unsigned cap);

/* ---- logcat ---- */
/* 不带参数 = 补已有缓冲后持续跟随；`-d` 只补一次；`-c` 清空。 */
void fml_shell_cmd_logcat(const char *arg);

/* 1 = 仍在跟随；0 = 已结束（或从未开始）。 */
int fml_shell_logcat_active(void);

/* 跟随模式：每周期续吐新日志；读到任意键结束跟随并清空 RX 残留。
 * 返回 1 表示"用户按了键"，由 REPL 负责收尾。 */
int fml_shell_logcat_poll(void);

/* ---- 命令集 ---- */
void fml_shell_cmd_help(void);
void fml_shell_cmd_pwd(void);
void fml_shell_cmd_cd(const char *arg);
void fml_shell_cmd_ls(int long_format, const char *arg);
void fml_shell_read_node(const char *path);
void fml_shell_cmd_echo(char *args);
void fml_shell_cmd_write_cmd(char *args);
void fml_shell_cmd_uname(void);
void fml_shell_cmd_uptime(void);
void fml_shell_cmd_clear(void);

#endif /* FML_SHELL_H */
