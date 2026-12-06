/* shell 的共用底座：fml_shell_io.c
 *
 * REPL（fml_shell.c）与命令集（fml_shell_cmd.c）都要往 UART 写字、都要切词、
 * 都要把相对路径归一成绝对路径。这三件事原先住在 fml_shell.c 里，靠一个
 * “内部私接口”头声明给另一个翻译单元用 —— 头里声明了函数、却没有同名源，
 * 属于“文件形状”判据里的白名单特例。现在给它们一个自己的 .c：
 *
 *   - 形状回归常规：fml_shell_io.h 有同名 .c，不再是“纯头”；
 *   - 这七个函数不再依赖 fml_vfs / fml_beep / fml_sn / bsl_shell 的实体，
 *     只碰一个静态 cwd 和一个字节出口，因此能在 PC 上直接单元测试
 *     （scripts/test/unit/test_fml_shell_io.c）—— 路径归一里的 ".."、连续
 *     "//"、cap 边界这些分支，以前只能上板敲命令试。
 *
 * 仍然只依赖 bsl_shell 的两个写口，不引入任何新的跨层边。
 */

#include "fml_shell_io.h"

#include "bsl_shell.h"

#include <stdint.h>

/* 当前目录。VFS 本身没有目录，这是 shell 这一层的"当前在哪"，
 * 只在提示符、ls、相对路径解析里用到，不进节点表。 */
static char s_fml_shell_cwd[FML_SHELL_PATH_MAX] = "/";

const char *fml_shell_cwd(void)
{
    return s_fml_shell_cwd;
}

void fml_shell_cwd_set(const char *path)
{
    unsigned i = 0U;

    if (path == 0) {
        return;
    }
    while (path[i] != '\0' && i + 1U < sizeof(s_fml_shell_cwd)) {
        s_fml_shell_cwd[i] = path[i];
        i++;
    }
    s_fml_shell_cwd[i] = '\0';
}

void fml_shell_puts(const char *s)
{
    bsl_shell_write(s);
}

void fml_shell_crlf(void)
{
    fml_shell_puts("\r\n");
}

void fml_shell_put_u32(uint32_t value)
{
    char digits[10];
    unsigned count = 0U;

    if (value == 0U) {
        fml_shell_puts("0");
        return;
    }
    while (value != 0U && count < sizeof(digits)) {
        digits[count] = (char)('0' + (value % 10U));
        value /= 10U;
        count++;
    }
    while (count > 0U) {
        count--;
        bsl_shell_write_bytes(&digits[count], 1);
    }
}

int fml_shell_streq(const char *a, const char *b)
{
    if (a == 0 || b == 0) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

char *fml_shell_next_token(char **cursor)
{
    char *start;

    if (cursor == 0 || *cursor == 0) {
        return 0;
    }
    while (**cursor == ' ') {
        (*cursor)++;
    }
    if (**cursor == '\0') {
        return 0;
    }
    start = *cursor;
    while (**cursor != '\0' && **cursor != ' ') {
        (*cursor)++;
    }
    if (**cursor == ' ') {
        **cursor = '\0';
        (*cursor)++;
    }
    return start;
}

/* 把 arg 归一成绝对路径写进 out：
 *   - 以 '/' 开头从根算，否则接在当前目录后面；
 *   - "." 原地不动，".." 退一级，已经在 / 上就停在 /（不报错，也没有上层可退）；
 *   - 连续 '//' 折叠，末尾不带 '/'（根除外）。
 * 归一之后剩下的比较全是字符串前缀比较，ls/cd/lookup 都用这一份结果。
 * 返回 0 成功，-1 表示超出 cap（只可能发生在层级太深，不做通配/软链）。 */
int fml_shell_path_resolve(const char *arg, char *out, unsigned cap)
{
    const char *p = arg;
    unsigned len = 0U;

    if (arg == 0 || cap < 4U) {
        return -1;
    }
    if (arg[0] != '/') {
        const char *cwd = s_fml_shell_cwd;

        while (*cwd != '\0' && len + 1U < cap) {
            out[len] = *cwd;
            len++;
            cwd++;
        }
        if (*cwd != '\0') {
            return -1;
        }
    }
    out[len] = '\0';

    while (*p != '\0') {
        unsigned n = 0U;
        unsigned i;

        while (*p == '/') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        while (p[n] != '\0' && p[n] != '/') {
            n++;
        }
        if (n == 1U && p[0] == '.') {
            /* "."：什么都不做 */
        } else if (n == 2U && p[0] == '.' && p[1] == '.') {
            while (len > 0U && out[len - 1U] != '/') {
                len--;
            }
            if (len > 0U) {
                len--;
            }
            out[len] = '\0';
        } else {
            /* 根后面不再补 '/'，否则会出现 "//dev" 这种既不好看也要多一份特判 */
            if (len > 1U) {
                if (len + 2U > cap) {
                    return -1;
                }
                out[len] = '/';
                len++;
            } else if (len == 0U) {
                if (n + 2U > cap) {
                    return -1;
                }
                out[len] = '/';
                len++;
            }
            if (len + n + 1U > cap) {
                return -1;
            }
            for (i = 0U; i < n; i++) {
                out[len] = p[i];
                len++;
            }
            out[len] = '\0';
        }
        p += n;
    }
    if (len == 0U) {
        out[0] = '/';
        out[1] = '\0';
    }
    return 0;
}