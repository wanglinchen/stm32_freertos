/* 功能层设备节点 shell 的命令集：fml_shell_cmd.c
 *
 * 本文件只放"一条命令怎么回话"：解析参数用的是行缓冲切好的指针，输出走
 * fml_shell_io.h，读写设备走 fml_vfs。行缓冲、光标、提示符、按键解析都在
 * fml_shell.c——命令侧不碰编辑器状态，加命令不需要动 REPL。
 *
 * 目录是合成出来的：VFS 只有"路径 -> 节点"的扁平表，目录靠节点路径的
 * 前缀推出来（/dev/uart 自身没有节点，靠 /dev/uart/shell 撑起来），
 * 所以 ls/cd 能看到目录，但建不了目录，mkdir/rm 之类一律没有。
 *
 * cat / read 只做设备读取，echo/write 只做设备写入。logcat 不走 VFS，
 * 直接读 fml_log 的 2 KB 日志缓冲——硬塞成 /dev/logcat 会被 cat 的单次
 * 80 B 读切成碎片。
 */

#include "fml_shell_cmd.h"
#include "fml_shell_io.h"

#include "fml_vfs.h"

#include "bsl_err.h"
#include "bsl_shell.h"
#include "fml_log.h"
#include "fml_version.h"

#include "fml_vfs_util.h"

#include <stdint.h>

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
    if (shell_is_dir(dir) == 0) {
        /* 指到具体设备节点：照 Linux `ls <file>` 只回这一条 */
        node = fml_vfs_lookup(dir);
        if (node == 0) {
            fml_shell_puts("ENOENT\r\n");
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
                fml_shell_streq(first, name) != 0) {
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
    if (shell_is_dir(real) != 0) {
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
    if (shell_is_dir(real) != 0) {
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
    if (shell_is_dir(path) == 0) {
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
    /* ED(2J) 清屏 + CUP(H) 回左上角；不解析 ANSI 的终端只是把这些字节丢掉，
     * 不会把屏幕弄坏。 */
    fml_shell_puts("\x1b[2J\x1b[H");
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

/* logcat：把 fml 日志缓冲（2 KB）喂到 shell 口，语义照抄 Android logcat：
 *   - 不带参数：先补已有缓冲，再一直跟随新日志（这就是用户要的"实时看"），
 *     按任意键停止；
 *   - `-d`：只补已有缓冲就返回（dump）；
 *   - `-c`：清空缓冲。
 * 内容就是 UART1 上已经出过的那些字节，另外还可能包含 user 档没打出来、
 * 只进了缓冲的 banner——只接 shell 线也能看到完整启动过程。
 * 不走 VFS 的原因：`cat` 是单次 80 B 读且没有 offset，节点式实现只会吐碎片。
 * 分块 64 B 是因为缓冲里可能没有 NUL，不能整体当字符串交给 fml_shell_puts。 */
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