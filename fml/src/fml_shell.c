/* 功能层设备节点 shell：fml_shell.c
 *
 * 这是一个缩微的 /dev 设备节点控制台，不是完整 POSIX 文件系统：
 *   - 行缓冲 96 B，按空格分词；
 *   - 路径查找与节点枚举交给 fml_vfs，节点由各功能模块自己注册；
 *   - cat 只做设备读取，echo/write 只做设备写入；
 *   - logcat 不走 VFS，直接读 fml_log 的 2 KB 日志缓冲——硬塞成 /dev/logcat
 *     会被 cat 的单次 96 B 读切成碎片；`logcat` 默认就是跟随（tail -f 语义），
 *     靠绝对游标只在有新字节时续吐，`-d` 才是"倒一次就走"。
 *
 * 输出直接走 bsl_shell，不受 AT+LOG / AT+LOGLEVEL 影响。
 */

#include "fml_shell.h"
#include "fml_vfs.h"

#include "bsl_shell.h"
#include "bsl_serial.h"
#include "bsl_err.h"
#include "fml_beep.h"
#include "fml_log.h"

#include "fml_vfs_util.h"

#include <stdint.h>

#define FML_SHELL_LINE_MAX 96U
#define FML_SHELL_CAT_MAX 80U
#define FML_SHELL_PROMPT "shell> "
/* 光标控制：串口字节里没有"光标"这个概念，这两条是 VT100 / xterm 私有序列，
 * 只有解析 ANSI 的终端才照做；不解析的工具会当控制字符跳过（少数会显成
 * "?[25h"）。DECTCEM 负责让光标可见，DECSCUSR n=5 请求闪烁块状光标。 */
#define FML_SHELL_CURSOR_SHOW "\x1b[?25h"
#define FML_SHELL_CURSOR_BLINK "\x1b[5 q"

static char s_fml_shell_line[FML_SHELL_LINE_MAX];
static unsigned s_fml_shell_line_len;
static uint8_t s_fml_shell_overflow;
static uint8_t s_fml_shell_saw_cr;
/* 改完 shell 口自己的波特率后不回提示符：那一行会按新速率发出，终端还停在
 * 旧速率上，回显全是乱码。用户在新速率下敲回车，下一次换行处理再给 shell> 。 */
static uint8_t s_fml_shell_hold_prompt;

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
    shell_puts("  ls /dev\r\n");
    shell_puts("  cat <path>\r\n");
    shell_puts("  echo <value> > <path>\r\n");
    shell_puts("  write <path> <value>\r\n");
    shell_puts("  logcat [-d|-c]\r\n");
    shell_puts("  usart [1|3 <baud>]\r\n");
}

/* 十进制波特率：只认 0-9，最多 8 位。不接 0x/后缀单位——写错一个字符
 * 就换到别的速率上去，这口串口当场失联，宁可回用法。 */
static int shell_parse_u32(const char *s, uint32_t *out)
{
    uint32_t value = 0U;
    unsigned digits = 0U;

    if (s == 0) {
        return 0;
    }
    while (*s != '\0') {
        if (*s < '0' || *s > '9' || digits >= 8U) {
            return 0;
        }
        value = value * 10U + (uint32_t)(unsigned)(*s - '0');
        digits++;
        s++;
    }
    if (digits == 0U) {
        return 0;
    }
    *out = value;
    return 1;
}

/* usart：两条 UART 的波特率看/改。
 *   usart              列当前速率与角色（1 = 日志+AT，3 = shell 自己）；
 *   usart 1 <baud>     改 USART1，改完 CH340 那端（COM6）要同步切；
 *   usart 3 <baud>     改 USART3，也就是正在用的这一口。
 * 改 shell 口时先按旧速率把"已切换、请切终端"打出去再换 BRR：换完再打
 * 这一行，终端还停在旧速率上只能收到乱码。 */
static void shell_cmd_usart(char *args)
{
    char *cursor = args;
    char *port = shell_next_token(&cursor);
    char *baud_text = shell_next_token(&cursor);
    char *extra = shell_next_token(&cursor);
    uint32_t baud = 0U;
    int rc;

    if (port == 0) {
        shell_puts(bsl_serial_label());
        shell_puts(" log+at ");
        shell_put_u32(bsl_serial_baud());
        shell_crlf();
        shell_puts(bsl_shell_label());
        shell_puts(" shell ");
        shell_put_u32(bsl_shell_baud());
        shell_crlf();
        shell_puts("usage: usart <1|3> <baud>");
        shell_crlf();
        return;
    }
    if (baud_text == 0 || extra != 0 ||
        shell_parse_u32(baud_text, &baud) == 0 || baud == 0U) {
        shell_puts("usage: usart <1|3> <baud>");
        shell_crlf();
        return;
    }

    if (shell_streq(port, "3") != 0) {
        if (baud == bsl_shell_baud()) {
            shell_puts(bsl_shell_label());
            shell_puts(" already ");
            shell_put_u32(baud);
            shell_crlf();
            return;
        }
        /* 整行必须按旧速率打完：换完再打，终端还停在旧速率上只收到乱码。
         * 这行会先进 TX 环，bsl_uart_set_baud() 换 BRR 前先把它排空。 */
        shell_puts(bsl_shell_label());
        shell_puts(" 8N1 -> ");
        shell_put_u32(baud);
        shell_puts(" (switch terminal, Enter for prompt)");
        shell_crlf();
        rc = (int)bsl_shell_set_baud(baud);
        if (rc != 0) {
            /* 失败时链路仍停在旧速率，这一行照常读得到；shell_err_name
             * 自带前导空格，这里只写 "ERROR"。 */
            shell_puts("usart: ERROR");
            shell_puts(shell_err_name(rc));
            shell_puts(", keep ");
            shell_put_u32(bsl_shell_baud());
            shell_crlf();
            return;
        }
        /* 换完了：提示符会按新速率发出，终端还没跟上，所以先不回提示符。
         * 终端切到新速率后敲回车就能拿回 shell> 。 */
        s_fml_shell_hold_prompt = 1U;
        return;
    }

    if (shell_streq(port, "1") == 0) {
        shell_puts("EINVAL: port must be 1 or 3");
        shell_crlf();
        return;
    }
    rc = (int)bsl_serial_set_baud(baud);
    /* 打印的是取回来的实际速率：失败时它仍是旧值，配上 ERROR 就知道
     * "没换成功"，不会把请求值当成已生效。 */
    shell_puts(bsl_serial_label());
    shell_puts(" ");
    shell_put_u32(bsl_serial_baud());
    shell_puts(" ");
    shell_node_status(rc);
}

static void shell_cmd_ls(const char *path)
{
    unsigned i;
    unsigned count;

    if (path != 0 && shell_streq(path, "/dev") == 0) {
        shell_puts("ENOENT\r\n");
        return;
    }
    count = fml_vfs_count();
    for (i = 0U; i < count; i++) {
        const fml_vfs_node_t *node = fml_vfs_at(i);

        if (node == 0) {
            continue;
        }
        shell_puts(node->mode);
        shell_puts(" ");
        shell_puts(node->path);
        shell_puts("  ");
        shell_puts(node->desc);
        shell_crlf();
    }
}

static void shell_cmd_cat(const char *path)
{
    const fml_vfs_node_t *node;
    char value[FML_SHELL_CAT_MAX];

    if (path == 0) {
        shell_puts("EINVAL\r\n");
        return;
    }
    node = fml_vfs_lookup(path);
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

    if (path == 0 || value == 0) {
        shell_puts("EINVAL\r\n");
        return;
    }
    node = fml_vfs_lookup(path);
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
    } else if (shell_streq(cmd, "ls") != 0) {
        shell_cmd_ls(shell_next_token(&args));
    } else if (shell_streq(cmd, "cat") != 0) {
        shell_cmd_cat(shell_next_token(&args));
    } else if (shell_streq(cmd, "echo") != 0) {
        shell_cmd_echo(args);
    } else if (shell_streq(cmd, "write") != 0) {
        shell_cmd_write_cmd(args);
    } else if (shell_streq(cmd, "logcat") != 0) {
        shell_cmd_logcat(shell_next_token(&args));
    } else if (shell_streq(cmd, "usart") != 0) {
        shell_cmd_usart(args);
    } else {
        shell_puts("unknown command; type 'help'\r\n");
    }
}

static void shell_prompt(void)
{
    shell_puts(FML_SHELL_PROMPT);
}

static void shell_banner(void)
{
    shell_crlf();
    shell_puts("================ shell mode ================\r\n");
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
    if (s_fml_shell_hold_prompt != 0U) {
        s_fml_shell_hold_prompt = 0U;
        return;
    }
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
    (void)arg;
    if (fml_vfs_util_text(buf, cap, bsl_shell_label()) != 0) {
        return -1;
    }
    if (fml_vfs_util_append(buf, cap, " ") != 0) {
        return -1;
    }
    if (fml_vfs_util_u32(baud, sizeof(baud), bsl_shell_baud()) != 0) {
        return -1;
    }
    if (fml_vfs_util_append(buf, cap, baud) != 0) {
        return -1;
    }
    if (fml_vfs_util_append(buf, cap, " 8N1 ") != 0) {
        return -1;
    }
    if (fml_vfs_util_append(buf, cap, bsl_shell_pins()) != 0) {
        return -1;
    }
    if (shell_vfs_append_stat(
            buf, cap, "rx_drop", bsl_shell_rx_dropped()) != 0) {
        return -1;
    }
    if (shell_vfs_append_stat(
            buf, cap, "rx_err", bsl_shell_rx_errors()) != 0) {
        return -1;
    }
    return shell_vfs_append_stat(
        buf, cap, "tx_drop", bsl_shell_tx_dropped());
}

static const fml_vfs_node_t s_fml_shell_vfs_uart_node = {
    "/dev/uart/shell", "r", "shell UART",
    shell_vfs_read_uart, 0,
    0, 0, 9,
};

static void __attribute__((constructor)) fml_shell_vfs_register_ctor(void)
{
    (void)fml_vfs_register(&s_fml_shell_vfs_uart_node);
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
