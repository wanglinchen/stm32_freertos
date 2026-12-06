#ifndef FML_SHELL_IO_H
#define FML_SHELL_IO_H

/*
 * fml_shell 的内部私接口：REPL 核心（fml_shell.c）与命令实现
 * （fml_shell_cmd.c）共用同一套"往哪写、怎么切词、相对路径怎么归一"。
 *
 * 对外 API 只有 fml_shell.h 里的 fml_shell_init / fml_shell_poll；
 * 这里的东西不进应用层视野，只为让同层的两个翻译单元不必各抄一份。
 * 拆开的理由见 fml_shell.c 文件头：1017 行里 REPL 与命令集是两件事。
 */

#include <stdint.h>

/* 行缓冲 96 B；单次 cat 最多读 80 B；cwd 32 B（够到 /dev/eeprom/selftest）；
 * 单段名字 16 B（现有最长 "selftest"/"baseline"）。 */
#define FML_SHELL_LINE_MAX 96U
#define FML_SHELL_CAT_MAX 80U
#define FML_SHELL_PATH_MAX 32U
#define FML_SHELL_NAME_MAX 16U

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

#endif