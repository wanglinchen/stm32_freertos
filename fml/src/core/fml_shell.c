/* 功能层设备节点 shell：fml_shell.c
 *
 * 这是一个缩微的 /dev 设备节点控制台，不是完整 POSIX 文件系统：
 *   - 行缓冲 96 B，按空格分词；
 *   - 路径查找与节点枚举交给 fml_vfs，节点由各功能模块自己注册；
 *   - 目录是合成出来的：VFS 只有"路径 -> 节点"的扁平表，目录靠节点路径的
 *     前缀推出来（/dev/uart 自身没有节点，靠 /dev/uart/shell 撑起来），
 *     所以 cd/ls 能看到目录，但建不了目录，mkdir/rm 之类一律没有；
 *   - 相对路径、"." 、".." 在 shell 这一层归一（shell_path_resolve），
 *     当前目录只存在 shell 里，不污染 VFS；
 *   - cat / read 只做设备读取，echo/write 只做设备写入；
 *   - logcat 不走 VFS，直接读 fml_log 的 2 KB 日志缓冲——硬塞成 /dev/logcat
 *     会被 cat 的单次 96 B 读切成碎片；`logcat` 默认就是跟随（tail -f 语义），
 *     靠绝对游标只在有新字节时续吐，`-d` 才是"倒一次就走"。
 *
 * 输出直接走 bsl_shell，不受 AT+LOG / AT+LOGLEVEL 影响。
 */

#include "fml_shell.h"
#include "fml_vfs.h"

#include "bsl_shell.h"
#include "bsl_err.h"
#include "fml_beep.h"
#include "fml_log.h"
#include "fml_sn.h"
#include "fml_version.h"

#include "fml_vfs_util.h"

#include <stdint.h>

#define FML_SHELL_LINE_MAX 96U
#define FML_SHELL_CAT_MAX 80U
/* 当前目录最长 31 字符（够到 /dev/eeprom/selftest 这一层），提示符就是
 * ":" + cwd + "> "，开机落在 / 上，看起来正好是 ":/> "。 */
#define FML_SHELL_PATH_MAX 32U
/* 单段名字上限：现有最长的是 "selftest"/"baseline"，16 留足余量。 */
#define FML_SHELL_NAME_MAX 16U
/* 光标控制：串口字节里没有"光标"这个概念，这两条是 VT100 / xterm 私有序列，
 * 只有解析 ANSI 的终端才照做；不解析的工具会当控制字符跳过（少数会显成
 * "?[25h"）。DECTCEM 负责让光标可见，DECSCUSR n=5 请求闪烁块状光标。 */
#define FML_SHELL_CURSOR_SHOW "\x1b[?25h"
#define FML_SHELL_CURSOR_BLINK "\x1b[5 q"

static char s_fml_shell_line[FML_SHELL_LINE_MAX];
static unsigned s_fml_shell_line_len;
static uint8_t s_fml_shell_overflow;
static uint8_t s_fml_shell_saw_cr;
/* 当前目录。VFS 本身没有目录，这是 shell 这一层的"当前在哪"，
 * 只在提示符、ls、相对路径解析里用到，不进节点表。 */
static char s_fml_shell_cwd[FML_SHELL_PATH_MAX] = "/";

static void shell_puts(const char *s)
{
    bsl_shell_write(s);
}

static void shell_crlf(void)
{
    shell_puts("\r\n");
}

static void shell_put_u32(uint32_t value)
{
    char digits[10];
    unsigned count = 0U;

    if (value == 0U) {
        shell_puts("0");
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

static int shell_streq(const char *a, const char *b)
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

static char *shell_next_token(char **cursor)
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

static unsigned shell_len(const char *s)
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

/* 把 arg 归一成绝对路径写进 out：
 *   - 以 '/' 开头从根算，否则接在当前目录后面；
 *   - "." 原地不动，".." 退一级，已经在 / 上就停在 /（不报错，也没有上层可退）；
 *   - 连续 '//' 折叠，末尾不带 '/'（根除外）。
 * 归一之后剩下的比较全是字符串前缀比较，ls/cd/lookup 都用这一份结果。
 * 返回 0 成功，-1 表示超出 cap（只可能发生在层级太深，不做通配/软链）。 */
static int shell_path_resolve(const char *arg, char *out, unsigned cap)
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

/* dir + "/" + name → out。dir 为根时不重复补 '/'。 */
static int shell_join(const char *dir, const char *name, char *out,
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

/* 目录是"合成"出来的：VFS 里既没有 inode 也没有目录节点，只要存在某个节点
 * 路径以 dir + "/" 开头，dir 就是目录；根本身永远算目录。这跟 /dev/uart
 * 这种"自己没有节点、只有子节点"的中间层是对得上的。 */
static int shell_is_dir(const char *path)
{
    unsigned n = shell_len(path);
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

/* node 路径相对 dir 的第一段名字：/dev/led/r 之于 /dev 是 "led"。返回 1 表示
 * node 在 dir 底下，0 表示不在。只取第一段，所以 /dev/uart 这种只有子节点的
 * 目录也能被列出来（同一段名字来自多个节点，由调用方按首次出现去重）。 */
static int shell_child_name(const char *dir, const char *node, char *out,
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
        unsigned dlen = shell_len(dir);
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
        shell_puts("OK");
    } else {
        shell_puts("ERROR");
        shell_puts(shell_err_name(rc));
    }
    shell_crlf();
}

static void shell_cmd_help(void)
{
    shell_puts("commands:\r\n");
    shell_puts("  help\r\n");
    shell_puts("  pwd                 print working directory\r\n");
    shell_puts("  cd [path]           enter dir, '..' up, no arg = /\r\n");
    shell_puts("  ls [-a] [path]      list one level, -a adds mode\r\n");
    shell_puts("  cat <path>\r\n");
    shell_puts("  read <path>         read a node (same as cat)\r\n");
    shell_puts("  echo <value> > <path>\r\n");
    shell_puts("  write <path> <value>\r\n");
    shell_puts("  uname               firmware version\r\n");
    shell_puts("  uptime              time since boot\r\n");
    shell_puts("  clear               clear screen\r\n");
    shell_puts("  logcat [-d|-c]\r\n");
    shell_puts("paths: /dev/led/state or relative to the prompt dir\r\n");
}

/* 一条 ls 记录。短格式只有名字（目录带 '/'）；长格式前面挂权限列：
 * 目录是 dr-x（可进可读，不可写），设备节点按自己的 mode 展开成 r-- / rw-。
 * VFS 的 mode 只有 "r"/"rw" 两种，这一列如实反映，不强造 w 权限。 */
static void shell_ls_entry(const fml_vfs_node_t *node, const char *name,
                           int is_dir, int long_format)
{
    if (long_format == 0) {
        shell_puts(name);
        if (is_dir != 0) {
            shell_puts("/");
        }
        shell_crlf();
        return;
    }
    if (is_dir != 0) {
        shell_puts("dr-x ");
    } else if (node != 0 && shell_streq(node->mode, "rw") != 0) {
        shell_puts("rw-  ");
    } else {
        shell_puts("r--  ");
    }
    shell_puts(name);
    if (is_dir != 0) {
        shell_puts("/");
    }
    if (node != 0 && node->desc != 0) {
        shell_puts("  ");
        shell_puts(node->desc);
    }
    shell_crlf();
}

/* ls：只列一层。目录是从节点路径前缀合成的（见 shell_is_dir），所以
 *   - 同一段名字可能来自多个节点（/dev/led、/dev/led/r），按首次出现去重；
 *   - /dev/uart 自己没有节点、只有 /dev/uart/shell，照样能被列出来；
 *   - 名字是不是目录，靠 shell_is_dir 重新看一眼，决定要不要挂 '/'。 */
static void shell_cmd_ls(int long_format, const char *arg)
{
    char dir[FML_SHELL_PATH_MAX];
    char name[FML_SHELL_NAME_MAX];
    char child[FML_SHELL_PATH_MAX];
    char first[FML_SHELL_NAME_MAX];
    const fml_vfs_node_t *node;
    unsigned count;
    unsigned i;
    unsigned j;

    if (shell_path_resolve((arg != 0) ? arg : ".", dir, sizeof(dir)) != 0) {
        shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (shell_is_dir(dir) == 0) {
        /* 指到具体设备节点：照 Linux `ls <file>` 只回这一条 */
        node = fml_vfs_lookup(dir);
        if (node == 0) {
            shell_puts("ENOENT\r\n");
            return;
        }
        for (i = shell_len(dir); i > 1U; i--) {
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
        if (shell_child_name(dir, (node != 0) ? node->path : 0, name,
                             sizeof(name)) == 0) {
            continue;
        }
        for (j = 0U; j < i; j++) {
            const fml_vfs_node_t *prev = fml_vfs_at(j);

            if (prev != 0 &&
                shell_child_name(dir, prev->path, first, sizeof(first)) != 0 &&
                shell_streq(first, name) != 0) {
                break;
            }
        }
        if (j < i) {
            continue;
        }
        if (shell_join(dir, name, child, sizeof(child)) != 0) {
            continue;
        }
        shell_ls_entry(fml_vfs_lookup(child), name, shell_is_dir(child),
                       long_format);
    }
}

/* 读节点：cat 和 read 共用这一条读路径。
 * 两个名字都留：cat 是 Linux 习惯（读文件/设备），read 与 write 成对，
 * 记住 write 而想不起 cat 时也能用。错误码同一套：EINVAL（没给路径）、
 * ENAMETOOLONG、EISDIR（指到目录）、ENOENT、EACCES（只写节点）、EIO。 */
static void shell_read_node(const char *path)
{
    const fml_vfs_node_t *node;
    char real[FML_SHELL_PATH_MAX];
    char value[FML_SHELL_CAT_MAX];

    if (path == 0) {
        shell_puts("EINVAL\r\n");
        return;
    }
    if (shell_path_resolve(path, real, sizeof(real)) != 0) {
        shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (shell_is_dir(real) != 0) {
        shell_puts("EISDIR: is a directory\r\n");
        return;
    }
    node = fml_vfs_lookup(real);
    if (node == 0) {
        shell_puts("ENOENT\r\n");
        return;
    }
    if (node->read == 0) {
        shell_puts("EACCES: write-only\r\n");
        return;
    }
    if (fml_vfs_read(node, value, sizeof(value)) != 0) {
        shell_puts("EIO\r\n");
        return;
    }
    shell_puts(value);
    shell_crlf();
}

static void shell_cmd_write(const char *path, const char *value)
{
    const fml_vfs_node_t *node;
    char real[FML_SHELL_PATH_MAX];

    if (path == 0 || value == 0) {
        shell_puts("EINVAL\r\n");
        return;
    }
    if (shell_path_resolve(path, real, sizeof(real)) != 0) {
        shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (shell_is_dir(real) != 0) {
        shell_puts("EISDIR: is a directory\r\n");
        return;
    }
    node = fml_vfs_lookup(real);
    if (node == 0) {
        shell_puts("ENOENT\r\n");
        return;
    }
    if (node->write == 0) {
        shell_puts("EACCES: read-only\r\n");
        return;
    }
    shell_node_status(fml_vfs_write(node, value));
}

static void shell_cmd_pwd(void)
{
    shell_puts(s_fml_shell_cwd);
    shell_crlf();
}

/* cd 成功不出声——提示符自己会变，和 Linux 一致。失败分两种：路径不存在，
 * 以及路径存在但指在设备文件上（`cd /dev/version/state` 这种手滑）。 */
static void shell_cmd_cd(const char *arg)
{
    char path[FML_SHELL_PATH_MAX];
    unsigned i = 0U;

    if (shell_path_resolve((arg != 0) ? arg : "/", path, sizeof(path)) != 0) {
        shell_puts("ENAMETOOLONG\r\n");
        return;
    }
    if (shell_is_dir(path) == 0) {
        if (fml_vfs_lookup(path) != 0) {
            shell_puts("ENOTDIR: not a directory\r\n");
        } else {
            shell_puts("ENOENT: no such directory\r\n");
        }
        return;
    }
    while (path[i] != '\0') {
        s_fml_shell_cwd[i] = path[i];
        i++;
    }
    s_fml_shell_cwd[i] = '\0';
}

static void shell_cmd_uname(void)
{
    shell_puts("stm32f429 freertos ");
    shell_puts(fml_version_text());
    shell_crlf();
}

/* uptime：板上可信的时间只有毫秒（没有 RTC），输出 "up <s>.<mmm> s"，
 * 小数三位便于直接和 logcat 抬头里的 uptime ms 对上。 */
static void shell_cmd_uptime(void)
{
    uint32_t ms = fml_log_uptime_ms();
    uint32_t frac = ms % 1000U;

    shell_puts("up ");
    shell_put_u32(ms / 1000U);
    shell_puts(".");
    if (frac < 100U) {
        shell_puts("0");
    }
    if (frac < 10U) {
        shell_puts("0");
    }
    shell_put_u32(frac);
    shell_puts(" s");
    shell_crlf();
}

static void shell_cmd_clear(void)
{
    /* ED(2J) 清屏 + CUP(H) 回左上角；不解析 ANSI 的终端只是把这些字节丢掉，
     * 不会把屏幕弄坏。 */
    shell_puts("\x1b[2J\x1b[H");
}

static void shell_cmd_echo(char *args)
{
    char *cursor = args;
    char *value;
    char *redirect;
    char *path;
    char *extra;

    value = shell_next_token(&cursor);
    redirect = shell_next_token(&cursor);
    path = shell_next_token(&cursor);
    extra = shell_next_token(&cursor);
    if (value == 0 || redirect == 0 || path == 0 || extra != 0 ||
        shell_streq(redirect, ">") == 0) {
        shell_puts("usage: echo <value> > <path>\r\n");
        return;
    }
    shell_cmd_write(path, value);
}

static void shell_cmd_write_cmd(char *args)
{
    char *cursor = args;
    char *path = shell_next_token(&cursor);
    char *value = shell_next_token(&cursor);
    char *extra = shell_next_token(&cursor);

    if (path == 0 || value == 0 || extra != 0) {
        shell_puts("usage: write <path> <value>\r\n");
        return;
    }
    shell_cmd_write(path, value);
}

/* logcat：把 fml 日志缓冲（2 KB）喂到 shell 口，语义照抄 Android logcat：
 *   - 不带参数：先补已有缓冲，再一直跟随新日志（这就是用户要的"实时看"），
 *     按任意键停止；
 *   - `-d`：只补已有缓冲就返回（dump）；
 *   - `-c`：清空缓冲。
 * 内容就是 UART1 上已经出过的那些字节，另外还可能包含 user 档没打出来、
 * 只进了缓冲的 banner——只接 shell 线也能看到完整启动过程。
 * 不走 VFS 的原因：`cat` 是单次 80 B 读且没有 offset，节点式实现只会吐碎片。
 * 分块 64 B 是因为缓冲里可能没有 NUL，不能整体当字符串交给 shell_puts。 */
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
            shell_puts("[logcat] skipped ");
            shell_put_u32(skipped);
            shell_puts(" B (buffer overwritten)");
            shell_crlf();
        }
        if (n == 0U) {
            break;
        }
        if (last != 0) {
            *last = chunk[n - 1U];
        }
        chunk[n] = '\0';
        shell_puts(chunk);
        dumped += n;
    }
    return dumped;
}

static void shell_cmd_logcat(const char *arg)
{
    unsigned count;
    char last = 0;
    int dump_only = 0;
    int clear = 0;

    if (arg != 0) {
        if (shell_streq(arg, "-d") != 0) {
            dump_only = 1;
        } else if (shell_streq(arg, "-c") != 0) {
            clear = 1;
        } else {
            shell_puts("usage: logcat [-d|-c]\r\n");
            return;
        }
    }
    if (clear != 0) {
        fml_log_buffer_clear();
        shell_puts("logcat: buffer cleared");
        shell_crlf();
        return;
    }
    count = fml_log_buffer_count();
    s_fml_shell_logcat_cursor = fml_log_buffer_seq() - count;
    shell_puts("[logcat] ");
    shell_put_u32(count);
    shell_puts(" B, lost ");
    shell_put_u32(fml_log_buffer_lost());
    shell_puts(" B, uptime ");
    shell_put_u32(fml_log_uptime_ms());
    shell_puts(" ms");
    shell_crlf();
    (void)shell_logcat_drain(&s_fml_shell_logcat_cursor, 0xFFFFFFFFU, &last);
    if (count > 0U && last != '\n') {
        shell_crlf();
    }
    if (dump_only == 0) {
        s_fml_shell_logcat_follow = 1U;
        shell_puts("-- logcat: following, any key to stop --");
        shell_crlf();
    }
}

static void shell_execute(char *line)
{
    char *cursor = line;
    char *cmd = shell_next_token(&cursor);
    char *args = cursor;

    if (cmd == 0) {
        return;
    }
    if (shell_streq(cmd, "help") != 0) {
        shell_cmd_help();
    } else if (shell_streq(cmd, "pwd") != 0) {
        shell_cmd_pwd();
    } else if (shell_streq(cmd, "cd") != 0) {
        shell_cmd_cd(shell_next_token(&args));
    } else if (shell_streq(cmd, "ls") != 0) {
        char *arg = shell_next_token(&args);
        int long_format = 0;

        /* 只认 -a（用户口径：-a 就是把权限列打开），别的开关明确报 usage，
         * 免得 -l / -la 被当成路径去找，报出一个莫名其妙的 ENOENT。 */
        if (arg != 0 && arg[0] == '-') {
            if (shell_streq(arg, "-a") != 0) {
                long_format = 1;
                arg = shell_next_token(&args);
            } else {
                shell_puts("usage: ls [-a] [path]\r\n");
                return;
            }
        }
        shell_cmd_ls(long_format, arg);
    } else if (shell_streq(cmd, "cat") != 0) {
        shell_read_node(shell_next_token(&args));
    } else if (shell_streq(cmd, "read") != 0) {
        shell_read_node(shell_next_token(&args));
    } else if (shell_streq(cmd, "echo") != 0) {
        shell_cmd_echo(args);
    } else if (shell_streq(cmd, "write") != 0) {
        shell_cmd_write_cmd(args);
    } else if (shell_streq(cmd, "uname") != 0) {
        shell_cmd_uname();
    } else if (shell_streq(cmd, "uptime") != 0) {
        shell_cmd_uptime();
    } else if (shell_streq(cmd, "clear") != 0) {
        shell_cmd_clear();
    } else if (shell_streq(cmd, "logcat") != 0) {
        shell_cmd_logcat(shell_next_token(&args));
    } else {
        shell_puts("unknown command; type 'help'\r\n");
    }
}

/* 提示符 = SN + ":" + 当前目录 + "> "：
 *   F429-A1B2C3D4E5F6:/>         开机在根
 *   F429-A1B2C3D4E5F6:/dev/led>  进到 LED 目录
 * SN 贴在 ':' 前面，多块板子同时开着终端也不会串（SN 由芯片 UID 派生，
 * 见 fml_sn.c；提示符里不重复计算，直接取缓存好的字符串）。 */
static void shell_prompt(void)
{
    shell_puts(fml_sn_text());
    shell_puts(":");
    shell_puts(s_fml_shell_cwd);
    shell_puts("> ");
}

static void shell_banner(void)
{
    shell_crlf();
    shell_puts("================ shell mode ================\r\n");
    shell_puts("[sn] ");
    shell_puts(fml_sn_text());
    shell_crlf();
    shell_puts("[shell] ");
    shell_puts(bsl_shell_label());
    shell_puts(" ");
    shell_put_u32(bsl_shell_baud());
    shell_puts(" 8N1 ready\r\n");
    shell_puts("============================================\r\n");
    shell_cmd_help();
    shell_prompt();
    /* 提示符后面挂一个可见光标：串口字节本身不会"闪"，这两条是
     * VT100 / xterm 私有序列，解析 ANSI 的终端才会照做。 */
    shell_puts(FML_SHELL_CURSOR_SHOW);
    shell_puts(FML_SHELL_CURSOR_BLINK);
}

static void shell_line_reset(void)
{
    s_fml_shell_line_len = 0U;
    s_fml_shell_overflow = 0U;
}

static void shell_process_newline(void)
{
    if (s_fml_shell_overflow != 0U) {
        shell_crlf();
        shell_puts("ERROR: line too long");
        shell_crlf();
    } else if (s_fml_shell_line_len > 0U) {
        s_fml_shell_line[s_fml_shell_line_len] = '\0';
        shell_crlf();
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

    /* beep 没有独立 app 任务，仍由 shell 在启动阶段完成一次初始化；
     * LED/key 的初始化权分别归 apl_led / apl_key，shell 不重复初始化。 */
    (void)fml_beep_init();

    shell_line_reset();
    shell_banner();
    return 0;
}

/* 跟随模式：每个 poll 周期续吐新日志，读到任意键就收尾回提示符。
 * 期间的按键不参与命令解析——否则敲退出键会先被行缓冲吃掉，退不出去。 */
static void shell_logcat_follow_poll(void)
{
    char c;
    char last = 0;

    (void)shell_logcat_drain(&s_fml_shell_logcat_cursor, FML_SHELL_LOGCAT_BURST,
                             &last);
    if (bsl_shell_read_byte(&c) == 0) {
        return;
    }
    while (bsl_shell_read_byte(&c) != 0) {
    }
    s_fml_shell_logcat_follow = 0U;
    s_fml_shell_saw_cr = 0U;
    shell_line_reset();
    shell_crlf();
    shell_puts("-- logcat stopped --");
    shell_crlf();
    shell_prompt();
}

void fml_shell_poll(void)
{
    char c;

    if (s_fml_shell_logcat_follow != 0U) {
        shell_logcat_follow_poll();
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
                    shell_puts("\b \b");
                    /* 退回到装得下为止就撤销溢出标记：否则用户把超长行删短了，
                     * 回车仍然只回 "line too long"，整行白打。 */
                    if (s_fml_shell_line_len + 1U < sizeof(s_fml_shell_line)) {
                        s_fml_shell_overflow = 0U;
                    }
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
