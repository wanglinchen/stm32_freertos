/* 功能层设备节点 shell：fml_shell.c
 *
 * 一个文件装完 shell 的全部：写口/切词/路径归一（IO）、扁平节点表上的目录
 * 模拟（路径底座）、Tab 补全、logcat、12 条命令，以及行缓冲与提示符的 REPL。
 * 六段之间只有"往同一个口写字"和"同一个 cwd"两条联系，没有循环依赖，
 * 所以按依赖方向自下而上排：IO → 路径 → 补全 → logcat → 命令 → REPL。
 *
 * 为什么不拆成多个 .c：拆开时每段都要一份头文件、一对 include 和一层
 * "这份实现属于谁"的判定；shell 本身是缩微控制台，总量约 1.4 k 行，
 * 一个人一次就能读完，拆分的收益抵不过边界维护成本（同一份目录语义曾在
 * cmd.c 与 complete.c 里各写一遍）。超过 600 行一条已在 refcheck 例外清单
 * 登记理由，新增命令仍只改"命令集"那一段。
 *
 * 这仍然是缩微的 /dev 控制台，不是 POSIX 文件系统：
 *   - 路径查找与节点枚举交给 fml_vfs，节点由各功能模块自己注册；
 *   - 目录是合成出来的（只有"路径 -> 节点"的扁平表），建不了目录，
 *     mkdir/rm 之类一律没有；
 *   - 相对路径、"."、".." 在 shell 这一层归一，当前目录只存在 shell 里，
 *     不污染 VFS；
 *   - logcat 不走 VFS，直接读 fml_log 的日志缓冲。
 *
 * 输出直接走 bsl_shell，不受 AT+LOG / AT+LOGLEVEL 影响。提示符后不再附加
 * VT100 私有序列：多数串口工具不解析 ANSI，会把 ESC 原样显示成乱码。
 */

#include "fml_shell.h"

#include "bsl_err.h"
#include "bsl_shell.h"
#include "fml_log.h"
#include "fml_sn.h"
#include "fml_cfg.h"
#include "fml_version.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include <stdint.h>

/* ===== IO 底座：写口、切词、cwd、相对路径归一 ===== */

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

/* ===== 路径底座：扁平节点表上模拟目录 ===== */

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

/* ===== Tab 补全：命令名表 + 命令名/路径公共前缀 ===== */

static const char *const s_shell_cmd_names[] = {
    "help", "pwd", "cd", "ls", "cat", "read",
    "echo", "write", "uname", "uptime", "clear", "logcat", "cfg",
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

/* ===== logcat：唯一带跨调用状态的命令 ===== */

#define FML_SHELL_LOGCAT_CHUNK 64U
/* 一个 poll 周期最多吐这么多：bsl_shell_write 是 TXE 忙等，115200 下 96 B 约
 * 8.3 ms，正好卡在 shell 的 10 ms 周期内，跟随期间不至于把任务按死。 */
#define FML_SHELL_LOGCAT_BURST 96U

static uint8_t s_fml_shell_logcat_follow;
static unsigned s_fml_shell_logcat_cursor;

/* 从 *cursor 起最多吐 budget 字节，返回吐出的字节数，*last 记最后一个字节
 * （调用方据此决定要不要补换行）。 */
static unsigned shell_logcat_drain(unsigned *cursor, unsigned budget, char *last)
{
    char chunk[FML_SHELL_LOGCAT_CHUNK + 1U];
    unsigned dumped = 0U;
    unsigned n;
    unsigned skipped;

    while (dumped < budget) {
        n = fml_log_buffer_pump(cursor, chunk, FML_SHELL_LOGCAT_CHUNK,
                                &skipped);
        if (skipped != 0U) {
            fml_shell_puts("[logcat] skipped ");
            fml_shell_put_u32(skipped);
            fml_shell_puts(" B (buffer overwritten)");
            fml_shell_crlf();
        }
        if (n == 0U) {
            break;
        }
        if (last != 0) {
            *last = chunk[n - 1U];
        }
        chunk[n] = '\0';
        fml_shell_puts(chunk);
        dumped += n;
    }
    return dumped;
}

void fml_shell_cmd_logcat(const char *arg)
{
    unsigned count;
    char last = 0;
    int dump_only = 0;
    int clear = 0;

    if (arg != 0) {
        if (fml_shell_streq(arg, "-d") != 0) {
            dump_only = 1;
        } else if (fml_shell_streq(arg, "-c") != 0) {
            clear = 1;
        } else {
            fml_shell_puts("usage: logcat [-d|-c]\r\n");
            return;
        }
    }
    if (clear != 0) {
        fml_log_buffer_clear();
        fml_shell_puts("logcat: buffer cleared");
        fml_shell_crlf();
        return;
    }
    count = fml_log_buffer_count();
    s_fml_shell_logcat_cursor = fml_log_buffer_seq() - count;
    fml_shell_puts("[logcat] ");
    fml_shell_put_u32(count);
    fml_shell_puts(" B, lost ");
    fml_shell_put_u32(fml_log_buffer_lost());
    fml_shell_puts(" B, uptime ");
    fml_shell_put_u32(fml_log_uptime_ms());
    fml_shell_puts(" ms");
    fml_shell_crlf();
    (void)shell_logcat_drain(&s_fml_shell_logcat_cursor, 0xFFFFFFFFU, &last);
    if (count > 0U && last != '\n') {
        fml_shell_crlf();
    }
    if (dump_only == 0) {
        s_fml_shell_logcat_follow = 1U;
        fml_shell_puts("-- logcat: following, any key to stop --");
        fml_shell_crlf();
    }
}

int fml_shell_logcat_active(void)
{
    return (s_fml_shell_logcat_follow != 0U) ? 1 : 0;
}

/* 跟随模式：每个 poll 周期续吐新日志；读到任意键就结束跟随并清掉 RX 里
 * 剩下的字节（否则退出键会被下一次命令解析吃掉）。返回 1 表示"用户按了键"，
 * 收尾文案、行缓冲清理与提示符重画由 fml_shell.c 负责。 */
int fml_shell_logcat_poll(void)
{
    char c;
    char last = 0;

    (void)shell_logcat_drain(&s_fml_shell_logcat_cursor, FML_SHELL_LOGCAT_BURST,
                             &last);
    if (bsl_shell_read_byte(&c) == 0) {
        return 0;
    }
    while (bsl_shell_read_byte(&c) != 0) {
    }
    s_fml_shell_logcat_follow = 0U;
    return 1;
}

/* ===== 命令集：help/pwd/cd/ls/cat/read/echo/write/uname/uptime/clear ===== */

/* 错误码 → 短名。shell 只有一行输出，"ERROR" 之外必须再给出原因，否则
 * 现场只能看到"写失败了"，得回去翻 bsl_err.h 才知道是 INVAL（参数不对）
 * 还是 NOT_READY（节点没 init）——这两种的处置完全不同。 */
static const char *shell_err_name(int rc)
{
    switch (rc) {
    case BSL_ERR_IO:
        return " IO";
    case BSL_ERR_TIMEOUT:
        return " TIMEOUT";
    case BSL_ERR_INVAL:
        return " EINVAL";
    case BSL_ERR_FDT_SHORT:
        return " FDT_SHORT";
    case BSL_ERR_FDT_MAGIC:
        return " FDT_MAGIC";
    case BSL_ERR_FDT_TOTAL:
        return " FDT_TOTAL";
    case BSL_ERR_FDT_VERSION:
        return " FDT_VERSION";
    case BSL_ERR_FDT_STRUCT:
        return " FDT_STRUCT";
    case BSL_ERR_FDT_STRINGS:
        return " FDT_STRINGS";
    case BSL_ERR_FDT_LAYOUT:
        return " FDT_LAYOUT";
    case BSL_ERR_LED_NODE:
        return " LED_NODE";
    case BSL_ERR_LED_GPIO:
        return " LED_GPIO";
    case BSL_ERR_LED_NOT_READY:
        return " LED_NOT_READY";
    case BSL_ERR_LED_PWM:
        return " LED_PWM";
    case BSL_ERR_KEY_NODE:
        return " KEY_NODE";
    case BSL_ERR_KEY_GPIO:
        return " KEY_GPIO";
    case BSL_ERR_KEY_NOT_READY:
        return " KEY_NOT_READY";
    case BSL_ERR_BEEP_NODE:
        return " BEEP_NODE";
    case BSL_ERR_BEEP_GPIO:
        return " BEEP_GPIO";
    case BSL_ERR_BEEP_NOT_READY:
        return " BEEP_NOT_READY";
    default:
        /* 不认识的码保持旧的 "ERROR" 单字，避免脚本按前缀匹配时多出一段。
         * 正数来自 VFS 的 util（如字数），不是错误码，也走这里。 */
        return "";
    }
}

static void shell_node_status(int rc)
{
    if (rc == 0) {
        fml_shell_puts("OK");
    } else {
        fml_shell_puts("ERROR");
        fml_shell_puts(shell_err_name(rc));
    }
    fml_shell_crlf();
}

void fml_shell_cmd_help(void)
{
    fml_shell_puts("commands:\r\n");
    fml_shell_puts("  help\r\n");
    fml_shell_puts("  pwd                 print working directory\r\n");
    fml_shell_puts("  cd [path]           enter dir, '..' up, no arg = /\r\n");
    fml_shell_puts("  ls [-a] [path]      list one level, -a adds mode\r\n");
    fml_shell_puts("  cat <path>\r\n");
    fml_shell_puts("  read <path>         read a node (same as cat)\r\n");
    fml_shell_puts("  echo <value> > <path>\r\n");
    fml_shell_puts("  write <path> <value>\r\n");
    fml_shell_puts("  uname               firmware version\r\n");
    fml_shell_puts("  uptime              time since boot\r\n");
    fml_shell_puts("  clear               clear screen\r\n");
    fml_shell_puts("  logcat [-d|-c]\r\n");
    fml_shell_puts("  cfg get|set <key> [value] / list / state / reset\r\n");
    fml_shell_puts("  <tab>               complete command / path\r\n");
    fml_shell_puts("paths: /dev/led/state or relative to the prompt dir\r\n");
}

/* 一条 ls 记录。短格式只有名字（目录带 '/'）；长格式前面挂权限列：
 * 目录是 dr-x（可进可读，不可写），设备节点按自己的 mode 展开成 r-- / rw-。
 * VFS 的 mode 只有 "r"/"rw" 两种，这一列如实反映，不强造 w 权限。 */
static void shell_ls_entry(const fml_vfs_node_t *node, const char *name,
                           int is_dir, int long_format)
{
    if (long_format == 0) {
        fml_shell_puts(name);
        if (is_dir != 0) {
            fml_shell_puts("/");
        }
        fml_shell_crlf();
        return;
    }
    if (is_dir != 0) {
        fml_shell_puts("dr-x ");
    } else if (node != 0 && fml_shell_streq(node->mode, "rw") != 0) {
        fml_shell_puts("rw-  ");
    } else {
        fml_shell_puts("r--  ");
    }
    fml_shell_puts(name);
    if (is_dir != 0) {
        fml_shell_puts("/");
    }
    if (node != 0 && node->desc != 0) {
        fml_shell_puts("  ");
        fml_shell_puts(node->desc);
    }
    fml_shell_crlf();
}

/* ls：只列一层。目录是从节点路径前缀合成的（见 shell_is_dir），所以
 *   - 同一段名字可能来自多个节点（/dev/led、/dev/led/r），按首次出现去重；
 *   - /dev/uart 自己没有节点、只有 /dev/uart/shell，照样能被列出来；
 *   - 名字是不是目录，靠 shell_is_dir 重新看一眼，决定要不要挂 '/'。 */
void fml_shell_cmd_ls(int long_format, const char *arg)
{
    char dir[FML_SHELL_PATH_MAX];
    char name[FML_SHELL_NAME_MAX];
    char child[FML_SHELL_PATH_MAX];
    char first[FML_SHELL_NAME_MAX];
    const fml_vfs_node_t *node;
    unsigned count;
    unsigned i;
    unsigned j;

    if (fml_shell_path_resolve((arg != 0) ? arg : ".", dir, sizeof(dir)) != 0) {
        fml_shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (fml_shell_path_is_dir(dir) == 0) {
        /* 指到具体设备节点：照 Linux `ls <file>` 只回这一条 */
        node = fml_vfs_lookup(dir);
        if (node == 0) {
            fml_shell_puts("ENOENT\r\n");
            return;
        }
        for (i = fml_shell_path_len(dir); i > 1U; i--) {
            if (dir[i - 1U] == '/') {
                break;
            }
        }
        shell_ls_entry(node, &dir[i], 0, long_format);
        return;
    }
    count = fml_vfs_count();
    for (i = 0U; i < count; i++) {
        node = fml_vfs_at(i);
        if (fml_shell_path_child_name(dir, (node != 0) ? node->path : 0, name,
                             sizeof(name)) == 0) {
            continue;
        }
        for (j = 0U; j < i; j++) {
            const fml_vfs_node_t *prev = fml_vfs_at(j);

            if (prev != 0 &&
                fml_shell_path_child_name(dir, prev->path, first, sizeof(first)) != 0 &&
                fml_shell_streq(first, name) != 0) {
                break;
            }
        }
        if (j < i) {
            continue;
        }
        if (fml_shell_path_join(dir, name, child, sizeof(child)) != 0) {
            continue;
        }
        shell_ls_entry(fml_vfs_lookup(child), name, fml_shell_path_is_dir(child),
                       long_format);
    }
}

/* 读节点：cat 和 read 共用这一条读路径。
 * 两个名字都留：cat 是 Linux 习惯（读文件/设备），read 与 write 成对，
 * 记住 write 而想不起 cat 时也能用。错误码同一套：EINVAL（没给路径）、
 * ENAMETOOLONG、EISDIR（指到目录）、ENOENT、EACCES（只写节点）、EIO。 */
void fml_shell_read_node(const char *path)
{
    const fml_vfs_node_t *node;
    char real[FML_SHELL_PATH_MAX];
    char value[FML_SHELL_CAT_MAX];

    if (path == 0) {
        fml_shell_puts("EINVAL\r\n");
        return;
    }
    if (fml_shell_path_resolve(path, real, sizeof(real)) != 0) {
        fml_shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (fml_shell_path_is_dir(real) != 0) {
        fml_shell_puts("EISDIR: is a directory\r\n");
        return;
    }
    node = fml_vfs_lookup(real);
    if (node == 0) {
        fml_shell_puts("ENOENT\r\n");
        return;
    }
    if (node->read == 0) {
        fml_shell_puts("EACCES: write-only\r\n");
        return;
    }
    if (fml_vfs_read(node, value, sizeof(value)) != 0) {
        fml_shell_puts("EIO\r\n");
        return;
    }
    fml_shell_puts(value);
    fml_shell_crlf();
}

static void shell_write_node(const char *path, const char *value)
{
    const fml_vfs_node_t *node;
    char real[FML_SHELL_PATH_MAX];

    if (path == 0 || value == 0) {
        fml_shell_puts("EINVAL\r\n");
        return;
    }
    if (fml_shell_path_resolve(path, real, sizeof(real)) != 0) {
        fml_shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (fml_shell_path_is_dir(real) != 0) {
        fml_shell_puts("EISDIR: is a directory\r\n");
        return;
    }
    node = fml_vfs_lookup(real);
    if (node == 0) {
        fml_shell_puts("ENOENT\r\n");
        return;
    }
    if (node->write == 0) {
        fml_shell_puts("EACCES: read-only\r\n");
        return;
    }
    shell_node_status(fml_vfs_write(node, value));
}

void fml_shell_cmd_pwd(void)
{
    fml_shell_puts(fml_shell_cwd());
    fml_shell_crlf();
}

/* cd 成功不出声——提示符自己会变，和 Linux 一致。失败分两种：路径不存在，
 * 以及路径存在但指在设备文件上（`cd /dev/version/state` 这种手滑）。 */
void fml_shell_cmd_cd(const char *arg)
{
    char path[FML_SHELL_PATH_MAX];

    if (fml_shell_path_resolve((arg != 0) ? arg : "/", path, sizeof(path)) != 0) {
        fml_shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (fml_shell_path_is_dir(path) == 0) {
        if (fml_vfs_lookup(path) != 0) {
            fml_shell_puts("ENOTDIR: not a directory\r\n");
        } else {
            fml_shell_puts("ENOENT: no such directory\r\n");
        }
        return;
    }
    fml_shell_cwd_set(path);
}

void fml_shell_cmd_uname(void)
{
    fml_shell_puts("stm32f429 freertos ");
    fml_shell_puts(fml_version_text());
    fml_shell_crlf();
}

/* uptime：板上可信的时间只有毫秒（没有 RTC），输出 "up <s>.<mmm> s"，
 * 小数三位便于直接和 logcat 抬头里的 uptime ms 对上。 */
void fml_shell_cmd_uptime(void)
{
    uint32_t ms = fml_log_uptime_ms();
    uint32_t frac = ms % 1000U;

    fml_shell_puts("up ");
    fml_shell_put_u32(ms / 1000U);
    fml_shell_puts(".");
    if (frac < 100U) {
        fml_shell_puts("0");
    }
    if (frac < 10U) {
        fml_shell_puts("0");
    }
    fml_shell_put_u32(frac);
    fml_shell_puts(" s");
    fml_shell_crlf();
}

void fml_shell_cmd_clear(void)
{
    /* 纯换行填屏，不发 ANSI：原来的 ED(2J) + CUP(H) 在不解析 ANSI 的串口工具里
     * 会被原样显示成 "ESC[2J ESC[H"，看着像通信乱码。这里打 32 个空行把历史
     * 内容顶出可视区，任何终端都有效，线上不会出现任何控制字符。 */
    unsigned i;

    for (i = 0U; i < 32U; i++) {
        fml_shell_crlf();
    }
}

void fml_shell_cmd_echo(char *args)
{
    char *cursor = args;
    char *value;
    char *redirect;
    char *path;
    char *extra;

    value = fml_shell_next_token(&cursor);
    redirect = fml_shell_next_token(&cursor);
    path = fml_shell_next_token(&cursor);
    extra = fml_shell_next_token(&cursor);
    if (value == 0 || redirect == 0 || path == 0 || extra != 0 ||
        fml_shell_streq(redirect, ">") == 0) {
        fml_shell_puts("usage: echo <value> > <path>\r\n");
        return;
    }
    shell_write_node(path, value);
}

void fml_shell_cmd_write_cmd(char *args)
{
    char *cursor = args;
    char *path = fml_shell_next_token(&cursor);
    char *value = fml_shell_next_token(&cursor);
    char *extra = fml_shell_next_token(&cursor);

    if (path == 0 || value == 0 || extra != 0) {
        fml_shell_puts("usage: write <path> <value>\r\n");
        return;
    }
    shell_write_node(path, value);
}

/* cfg：参数分区的命令行入口。只做"调 fml_cfg_* 并把结果印出来"，键名与取值
 * 合法性全在 fml_cfg 里判，shell 不重复维护一张键表。 */
static void fml_shell_cmd_cfg(char *args)
{
    char *cursor = args;
    char *sub = fml_shell_next_token(&cursor);
    char buf[FML_SHELL_LINE_MAX];

    if (sub == 0) {
        fml_shell_puts("usage: cfg get|set <key> [value] | list | state | reset\r\n");
        return;
    }
    if (fml_shell_streq(sub, "list") != 0) {
        if (fml_cfg_list_text(buf, sizeof buf) != 0) {
            fml_shell_puts("EIO\r\n");
            return;
        }
    } else if (fml_shell_streq(sub, "state") != 0) {
        if (fml_cfg_state_text(buf, sizeof buf) != 0) {
            fml_shell_puts("EIO\r\n");
            return;
        }
    } else if (fml_shell_streq(sub, "get") != 0) {
        char *key = fml_shell_next_token(&cursor);

        if (key == 0) {
            fml_shell_puts("usage: cfg get <key>\r\n");
            return;
        }
        if (fml_cfg_get_text(key, buf, sizeof buf) != 0) {
            fml_shell_puts("EINVAL: unknown key\r\n");
            return;
        }
    } else if (fml_shell_streq(sub, "set") != 0) {
        char *key = fml_shell_next_token(&cursor);
        char *value = fml_shell_next_token(&cursor);

        if (key == 0 || value == 0) {
            fml_shell_puts("usage: cfg set <key> <value>\r\n");
            return;
        }
        if (fml_cfg_set_text(key, value) != 0) {
            fml_shell_puts("EINVAL: unknown key or value out of range\r\n");
            return;
        }
        fml_shell_puts("ok\r\n");
        return;
    } else if (fml_shell_streq(sub, "reset") != 0) {
        if (fml_cfg_reset() != 0) {
            fml_shell_puts("EIO\r\n");
            return;
        }
        fml_shell_puts("ok\r\n");
        return;
    } else {
        fml_shell_puts("usage: cfg get|set <key> [value] | list | state | reset\r\n");
        return;
    }
    fml_shell_puts(buf);
    fml_shell_crlf();
}

/* ===== REPL：行缓冲、退格/Tab、提示符、分发、/dev/uart/shell 节点 ===== */

/* 提示符后面不再附加 VT100 私有序列（原来的 ESC[?25h 显示光标、ESC[5 q 闪烁块
 * 光标）。解析 ANSI 的终端会照做，但多数串口工具不解析、把这几字节原样显示成
 * "ESC[?25h" 一类的乱码，现场看起来像通信出错。串口字节里本来就没有"光标"，
 * 想要闪烁光标由终端自己开就行，固件不再掺和。 */

static char s_fml_shell_line[FML_SHELL_LINE_MAX];
static unsigned s_fml_shell_line_len;
static uint8_t s_fml_shell_overflow;
static uint8_t s_fml_shell_saw_cr;

static void shell_execute(char *line)
{
    char *cursor = line;
    char *cmd = fml_shell_next_token(&cursor);
    char *args = cursor;

    if (cmd == 0) {
        return;
    }
    if (fml_shell_streq(cmd, "help") != 0) {
        fml_shell_cmd_help();
    } else if (fml_shell_streq(cmd, "pwd") != 0) {
        fml_shell_cmd_pwd();
    } else if (fml_shell_streq(cmd, "cd") != 0) {
        fml_shell_cmd_cd(fml_shell_next_token(&args));
    } else if (fml_shell_streq(cmd, "ls") != 0) {
        char *arg = fml_shell_next_token(&args);
        int long_format = 0;

        /* 只认 -a（用户口径：-a 就是把权限列打开），别的开关明确报 usage，
         * 免得 -l / -la 被当成路径去找，报出一个莫名其妙的 ENOENT。 */
        if (arg != 0 && arg[0] == '-') {
            if (fml_shell_streq(arg, "-a") != 0) {
                long_format = 1;
                arg = fml_shell_next_token(&args);
            } else {
                fml_shell_puts("usage: ls [-a] [path]\r\n");
                return;
            }
        }
        fml_shell_cmd_ls(long_format, arg);
    } else if (fml_shell_streq(cmd, "cat") != 0) {
        fml_shell_read_node(fml_shell_next_token(&args));
    } else if (fml_shell_streq(cmd, "read") != 0) {
        fml_shell_read_node(fml_shell_next_token(&args));
    } else if (fml_shell_streq(cmd, "echo") != 0) {
        fml_shell_cmd_echo(args);
    } else if (fml_shell_streq(cmd, "write") != 0) {
        fml_shell_cmd_write_cmd(args);
    } else if (fml_shell_streq(cmd, "uname") != 0) {
        fml_shell_cmd_uname();
    } else if (fml_shell_streq(cmd, "uptime") != 0) {
        fml_shell_cmd_uptime();
    } else if (fml_shell_streq(cmd, "clear") != 0) {
        fml_shell_cmd_clear();
    } else if (fml_shell_streq(cmd, "logcat") != 0) {
        fml_shell_cmd_logcat(fml_shell_next_token(&args));
    } else if (fml_shell_streq(cmd, "cfg") != 0) {
        fml_shell_cmd_cfg(args);
    } else {
        fml_shell_puts("unknown command; type 'help'\r\n");
    }
}

/* 提示符 = SN + ":" + 当前目录 + "> "：
 *   0048003C31335101:/>         开机在根
 *   0048003C31335101:/dev/led>  进到 LED 目录
 * SN 贴在 ':' 前面，多块板子同时开着终端也不会串（SN 由芯片 UID 派生，
 * 见 fml_sn.c；提示符里不重复计算，直接取缓存好的字符串）。 */
static void shell_prompt(void)
{
    fml_shell_puts(fml_sn_text());
    fml_shell_puts(":");
    fml_shell_puts(fml_shell_cwd());
    fml_shell_puts("> ");
}

static void shell_banner(void)
{
    fml_shell_crlf();
    /* 上下两条横线逐字节相同（都是 44 个 '='）：标题不再嵌在横线中间。
     * 嵌在中间时"16 个 = + ' shell mode ' + 16 个 ="虽然在等宽字体下也
     * 是 44 字符，但串口助手一类工具用比例字体渲染，'=' 比字母窄，
     * 上下两条看起来就不一样长。 */
    fml_shell_puts("============================================\r\n");
    fml_shell_puts("shell mode\r\n");
    fml_shell_puts("[sn] ");
    fml_shell_puts(fml_sn_text());
    fml_shell_crlf();
    fml_shell_puts("[shell] ");
    fml_shell_puts(bsl_shell_label());
    fml_shell_puts(" ");
    fml_shell_put_u32(bsl_shell_baud());
    fml_shell_puts(" 8N1 ready\r\n");
    fml_shell_puts("============================================\r\n");
    fml_shell_cmd_help();
    shell_prompt();
}

static void shell_line_reset(void)
{
    s_fml_shell_line_len = 0U;
    s_fml_shell_overflow = 0U;
}

static void shell_process_newline(void)
{
    if (s_fml_shell_overflow != 0U) {
        fml_shell_crlf();
        fml_shell_puts("ERROR: line too long");
        fml_shell_crlf();
    } else if (s_fml_shell_line_len > 0U) {
        s_fml_shell_line[s_fml_shell_line_len] = '\0';
        fml_shell_crlf();
        shell_execute(s_fml_shell_line);
    }
    shell_line_reset();
    shell_prompt();
}

/* ---- /dev/uart/shell VFS 节点：由 shell 模块自己创建并注册 ---- */

static int shell_vfs_append_stat(char *buf, unsigned cap, const char *name,
                                 uint32_t value)
{
    char digits[12];

    if (fml_vfs_util_append(buf, cap, " ") != 0 ||
        fml_vfs_util_append(buf, cap, name) != 0 ||
        fml_vfs_util_append(buf, cap, "=") != 0 ||
        fml_vfs_util_u32(digits, sizeof(digits), value) != 0) {
        return -1;
    }
    return fml_vfs_util_append(buf, cap, digits);
}

static int shell_vfs_read_uart(void *ctx, int arg, char *buf, unsigned cap)
{
    char baud[11];

    (void)ctx;
    switch (arg) {
    case 0: /* state: <label> <baud> 8N1 */
        if (fml_vfs_util_text(buf, cap, bsl_shell_label()) != 0 ||
            fml_vfs_util_append(buf, cap, " ") != 0 ||
            fml_vfs_util_u32(baud, sizeof(baud), bsl_shell_baud()) != 0 ||
            fml_vfs_util_append(buf, cap, baud) != 0) {
            return -1;
        }
        return fml_vfs_util_append(buf, cap, " 8N1");
    case 1: /* pins: TX/RX */
        return fml_vfs_util_text(buf, cap, bsl_shell_pins());
    case 2: /* stat: 运行期计数 */
        if (shell_vfs_append_stat(
                buf, cap, "rx_drop", bsl_shell_rx_dropped()) != 0 ||
            shell_vfs_append_stat(
                buf, cap, "rx_err", bsl_shell_rx_errors()) != 0) {
            return -1;
        }
        return shell_vfs_append_stat(
            buf, cap, "tx_drop", bsl_shell_tx_dropped());
    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fml_shell_vfs_uart_nodes[] = {
    {"/dev/uart/shell/state", "r", "label baud 8N1",
     shell_vfs_read_uart, 0,
     0, 0, 9},
    {"/dev/uart/shell/pins", "r", "TX/RX pins",
     shell_vfs_read_uart, 0,
     0, 1, 10},
    {"/dev/uart/shell/stat", "r", "rx_drop rx_err tx_drop",
     shell_vfs_read_uart, 0,
     0, 2, 11},
};

static void __attribute__((constructor)) fml_shell_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (sizeof(s_fml_shell_vfs_uart_nodes) /
                     sizeof(s_fml_shell_vfs_uart_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_shell_vfs_uart_nodes[i]);
    }
}

int fml_shell_init(void)
{
    int rc;

    rc = (int)bsl_shell_init();
    if (rc != 0) {
        return rc;
    }

    /* beep 不再由 shell 初始化：它在 fml_beep.c 里登记了 init 钩子，由
     * fml_core_init() 的节点遍历跑。shell 一认 beep，就变成"裁 shell 顺带
     * 裁掉 beep 的初始化"，那正是要消除的耦合。
     * LED/key 的初始化权分别归 apl_led / apl_key，shell 同样不碰。 */

    shell_line_reset();
    shell_banner();
    return 0;
}

void fml_shell_poll(void)
{
    char c;

    if (fml_shell_logcat_active() != 0) {
        if (fml_shell_logcat_poll() != 0) {
            /* 用户按键结束跟随：清掉"刚看过 \r"标记与行缓冲，重画提示符。
             * 这些编辑器状态不外借，命令侧只负责说"结束了"。 */
            s_fml_shell_saw_cr = 0U;
            shell_line_reset();
            fml_shell_crlf();
            fml_shell_puts("-- logcat stopped --");
            fml_shell_crlf();
            shell_prompt();
        }
        return;
    }
    while (bsl_shell_read_byte(&c) != 0) {
        if (c == '\r') {
            s_fml_shell_saw_cr = 1U;
            shell_process_newline();
        } else if (c == '\n') {
            if (s_fml_shell_saw_cr != 0U) {
                s_fml_shell_saw_cr = 0U;
                continue;
            }
            shell_process_newline();
        } else {
            s_fml_shell_saw_cr = 0U;
            if (c == '\b' || c == 0x7F) {
                if (s_fml_shell_line_len > 0U) {
                    s_fml_shell_line_len--;
                    fml_shell_puts("\b \b");
                    /* 退回到装得下为止就撤销溢出标记：否则用户把超长行删短了，
                     * 回车仍然只回 "line too long"，整行白打。 */
                    if (s_fml_shell_line_len + 1U < sizeof(s_fml_shell_line)) {
                        s_fml_shell_overflow = 0U;
                    }
                }
            } else if (c == '\t') {
                /* Tab 补全：只往行尾追加，回显与普通字符同一条路（逐字节写口），
                 * 补出来的字符同样受 96 B 行缓冲约束。 */
                char append[FML_SHELL_NAME_MAX + 4U];
                unsigned n;
                unsigned k;

                if (s_fml_shell_overflow != 0U) {
                    continue;
                }
                s_fml_shell_line[s_fml_shell_line_len] = '\0';
                n = fml_shell_complete(s_fml_shell_line, append,
                                           sizeof(append));
                for (k = 0U; k < n; k++) {
                    if (s_fml_shell_line_len + 1U >= sizeof(s_fml_shell_line)) {
                        s_fml_shell_overflow = 1U;
                        break;
                    }
                    s_fml_shell_line[s_fml_shell_line_len] = append[k];
                    s_fml_shell_line_len++;
                    bsl_shell_write_bytes(&append[k], 1);
                }
            } else if (c >= ' ' && c <= '~') {
                if (s_fml_shell_overflow != 0U) {
                    continue;
                }
                if (s_fml_shell_line_len + 1U < sizeof(s_fml_shell_line)) {
                    s_fml_shell_line[s_fml_shell_line_len] = c;
                    s_fml_shell_line_len++;
                    bsl_shell_write_bytes(&c, 1);
                } else {
                    s_fml_shell_overflow = 1U;
                }
            }
        }
    }
}
