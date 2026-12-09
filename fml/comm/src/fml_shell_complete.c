/* Tab 补全：fml_shell_complete.c
 *
 * 只"往行尾追加字符"：行缓冲是一条单向追加的线，除了退格没有回退手段，
 * 所以补全不做重绘、不做候选列表（列表要重画整行，牺牲按键回显的即时感）。
 *
 * 语义对齐 bash 的默认行为：
 *   · 首词补命令名；唯一命中补全后再跟一个空格，直接接着敲参数；
 *   · 其余 token 按路径补：唯一命中是目录就补到带 '/'，是节点就补全并跟空格；
 *   · 多命中只补公共前缀。
 * 命中为 0 返回 0，REPL 那边什么都不回显（等价于 bash 的一声 bell）。
 *
 * 命令名表就放在这里：它是补全的唯一真相源，命令集在 fml_shell_cmd.c 里
 * 按名字逐个分发；help 文本与这张表的一致性由单测盯着
 * （scripts/test/unit/test_fml_shell_complete.c 逐名比对 help 输出）。
 */

#include "fml_shell_complete.h"

#include "fml_shell_io.h"
#include "fml_shell_path.h"

#include "fml_vfs.h"

#include <stdint.h>

static const char *const s_shell_cmd_names[] = {
    "help", "pwd", "cd", "ls", "cat", "read",
    "echo", "write", "uname", "uptime", "clear", "logcat",
};

#define SHELL_CMD_NAME_COUNT \
    (unsigned)(sizeof(s_shell_cmd_names) / sizeof(s_shell_cmd_names[0]))

/* s 的前 n 个字符是否就是 prefix（prefix 可以更长，只看前 n 个）。 */
static int shell_has_prefix(const char *s, const char *prefix, unsigned n)
{
    unsigned i;

    for (i = 0U; i < n; i++) {
        if (s[i] == '\0' || s[i] != prefix[i]) {
            return 0;
        }
    }
    return 1;
}

/* 把公共前缀截断到 min(best_len, n) 长度并返回新长度。 */
static unsigned shell_lcp(char *best, unsigned best_len, const char *cand,
                          unsigned n)
{
    unsigned i = 0U;

    while (i < best_len && i < n && best[i] == cand[i]) {
        i++;
    }
    best[i] = '\0';
    return i;
}

/* 命令名补全。返回追加字节数。 */
static unsigned shell_complete_cmd(const char *tok, unsigned tok_len,
                                   char *append, unsigned cap)
{
    char best[FML_SHELL_NAME_MAX];
    unsigned hits = 0U;
    unsigned best_len = 0U;
    unsigned i;
    unsigned out = 0U;

    for (i = 0U; i < SHELL_CMD_NAME_COUNT; i++) {
        const char *name = s_shell_cmd_names[i];
        unsigned n = fml_shell_path_len(name);

        if (shell_has_prefix(name, tok, tok_len) == 0) {
            continue;
        }
        hits++;
        if (hits == 1U) {
            unsigned k;

            for (k = 0U; k < n && k + 1U < sizeof(best); k++) {
                best[k] = name[k];
            }
            best[k] = '\0';
            best_len = n;
        } else {
            best_len = shell_lcp(best, best_len, name, n);
        }
    }
    if (hits == 0U) {
        return 0U;
    }
    for (i = tok_len; i < best_len && out + 1U < cap; i++) {
        append[out] = best[i];
        out++;
    }
    if (hits == 1U && out + 1U < cap) {
        append[out] = ' ';
        out++;
    }
    append[out] = '\0';
    return out;
}

/* 路径补全：dir 已归一成绝对路径，base/base_len 是最后一段的已输入前缀。 */
static unsigned shell_complete_path(const char *dir, const char *base,
                                    unsigned base_len, char *append,
                                    unsigned cap)
{
    char best[FML_SHELL_NAME_MAX + 2U];
    char prev[FML_SHELL_NAME_MAX + 2U];
    unsigned prev_len = 0U;
    unsigned hits = 0U;
    unsigned best_len = 0U;
    unsigned is_dir = 0U;
    unsigned count = fml_vfs_count();
    unsigned i;
    unsigned out = 0U;

    for (i = 0U; i < count; i++) {
        const fml_vfs_node_t *node = fml_vfs_at(i);
        char name[FML_SHELL_NAME_MAX];
        char cand[FML_SHELL_NAME_MAX + 2U];
        char child[FML_SHELL_PATH_MAX];
        unsigned clen;

        if (node == 0) {
            continue;
        }
        if (fml_shell_path_child_name(dir, node->path, name, sizeof(name)) == 0) {
            continue;
        }
        if (shell_has_prefix(name, base, base_len) == 0) {
            continue;
        }
        /* 同一段名字会被该目录下多个节点重复报告（/dev/led 有 4 个节点），
         * VFS 按 order 排序、同段相邻，按"和上一个候选相同"去重即可。 */
        clen = fml_shell_path_len(name);
        if (hits > 0U && clen == prev_len) {
            unsigned k;
            int same = 1;

            for (k = 0U; k < clen; k++) {
                if (prev[k] != name[k]) {
                    same = 0;
                    break;
                }
            }
            if (same != 0) {
                continue;
            }
        }
        {
            unsigned k;

            for (k = 0U; k < clen; k++) {
                cand[k] = name[k];
            }
            cand[clen] = '\0';
        }
        is_dir = 0U;
        if (fml_shell_path_join(dir, name, child, sizeof(child)) == 0 &&
            fml_shell_path_is_dir(child) != 0) {
            cand[clen] = '/';
            clen++;
            cand[clen] = '\0';
            is_dir = 1U;
        }
        {
            unsigned k;

            for (k = 0U; k <= clen && k < sizeof(prev); k++) {
                prev[k] = cand[k];
            }
            prev_len = clen;
        }
        hits++;
        if (hits == 1U) {
            unsigned k;

            for (k = 0U; k <= clen && k + 1U < sizeof(best); k++) {
                best[k] = cand[k];
            }
            best_len = clen;
        } else {
            best_len = shell_lcp(best, best_len, cand, clen);
        }
    }
    if (hits == 0U) {
        return 0U;
    }
    for (i = base_len; i < best_len && out + 1U < cap; i++) {
        append[out] = best[i];
        out++;
    }
    /* 唯一命中且落到具体节点时补一个空格；补到目录时末尾已经是 '/'，
     * 再补空格反而要用户先删掉才能继续写下一段。 */
    if (hits == 1U && is_dir == 0U && out + 1U < cap) {
        append[out] = ' ';
        out++;
    }
    append[out] = '\0';
    return out;
}

unsigned fml_shell_complete(const char *line, char *append, unsigned cap)
{
    char dir[FML_SHELL_PATH_MAX];
    unsigned len;
    unsigned start;
    unsigned tok_len;
    unsigned slash = 0U;
    int has_slash = 0;
    unsigned i;

    if (line == 0 || append == 0 || cap == 0U) {
        return 0U;
    }
    append[0] = '\0';
    len = fml_shell_path_len(line);
    start = len;
    while (start > 0U && line[start - 1U] != ' ') {
        start--;
    }
    tok_len = len - start;
    if (tok_len == 0U) {
        /* 行尾是空格：不给候选，避免"按 Tab 补出半截命令"的意外。 */
        return 0U;
    }
    /* 首词 = 行首到第一个 token：补命令名。 */
    if (start == 0U) {
        return shell_complete_cmd(line, tok_len, append, cap);
    }
    {
        const char *tok = line + start;

        for (i = 0U; i < tok_len; i++) {
            if (tok[i] == '/') {
                slash = i;
                has_slash = 1;
            }
        }
        if (has_slash == 0) {
            /* 没有 '/'：整段当路径首段，在 cwd 下找。 */
            const char *cwd = fml_shell_cwd();

            for (i = 0U; cwd[i] != '\0' && i + 1U < sizeof(dir); i++) {
                dir[i] = cwd[i];
            }
            dir[i] = '\0';
            return shell_complete_path(dir, tok, tok_len, append, cap);
        }
        if (slash == 0U) {
            /* "/xxx"：在根下找。 */
            dir[0] = '/';
            dir[1] = '\0';
        } else {
            char part[FML_SHELL_PATH_MAX];
            unsigned k;

            for (k = 0U; k < slash && k + 1U < sizeof(part); k++) {
                part[k] = tok[k];
            }
            part[k] = '\0';
            if (fml_shell_path_resolve(part, dir, sizeof(dir)) != 0) {
                return 0U;
            }
        }
        return shell_complete_path(dir, tok + slash + 1U, tok_len - slash - 1U,
                                   append, cap);
    }
}
