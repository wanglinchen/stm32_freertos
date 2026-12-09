/* 功能层设备节点 shell 的 REPL：fml_shell.c
 *
 * 这里只做"怎么收一行、怎么回提示符"：行缓冲 96 B、退格/溢出、光标、
 * 按空格分词、首词分发、/dev/uart/shell 三个只读节点。具体每条命令回什么话
 * 在 fml_shell_cmd.c，两边共用的输出、切词与路径归一见 fml_shell_io.h/.c。
 *
 * 拆开的理由：原来 1017 行里 REPL（状态机 + 光标 + 提示符）与命令集
 * （12 条命令的输出格式）是两件事，改一条命令的输出要滚过整个编辑器，
 * 反过来调行缓冲也容易碰到命令侧。拆后两个文件各约 500 行，命令侧
 * 不碰编辑器状态——加命令不必再读行缓冲那段。
 *
 * 这仍然是缩微的 /dev 控制台，不是 POSIX 文件系统：
 *   - 路径查找与节点枚举交给 fml_vfs，节点由各功能模块自己注册；
 *   - 目录是合成出来的（只有"路径 -> 节点"的扁平表），建不了目录，
 *     mkdir/rm 之类一律没有；
 *   - 相对路径、"." 、".." 在 shell 这一层归一（fml_shell_path_resolve），
 *     当前目录只存在 shell 里，不污染 VFS；
 *   - logcat 不走 VFS，直接读 fml_log 的 2 KB 缓冲（见 fml_shell_cmd.c）。
 *
 * 输出直接走 bsl_shell，不受 AT+LOG / AT+LOGLEVEL 影响。
 */

#include "fml_shell.h"
#include "fml_shell_cmd.h"
#include "fml_shell_complete.h"
#include "fml_shell_io.h"

#include "fml_vfs.h"

#include "bsl_shell.h"
#include "fml_sn.h"

#include "fml_vfs_util.h"

#include <stdint.h>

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
