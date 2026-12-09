/* fml_shell 宿主机单元测试：IO 底座 / 命令集 / REPL / Tab 补全。
 *
 * shell 合并成一个翻译单元后，这里也合成一个用例文件：整份 fml_shell.c
 * （真身）+ fml_vfs 真身，串口出口由 ut_host_io.c 捕获成字符串，日志缓冲、
 * SN、版本号换成内存桩。三类分支各占一段：
 *   - IO：切词、路径归一、十进制输出、cwd 边界；
 *   - 命令：错误码分支（EISDIR / ENOENT / EACCES / EIO）与参数个数校验，
 *     这些只在敲错时才走，上板很难每次覆盖；
 *   - REPL：退格撤销溢出、CR/LF 去重、不可打印字符丢弃、banner、Tab 补全。
 *
 * 命令侧的断言大多按输出文本比，不再用"记录第几个命令"的桩——现在命令集
 * 就在同一份源码里，跑真身能同时验证分发与输出格式。
 */
#include "ut.h"
#include "ut_host_io.h"

#include "bsl_err.h"
#include "bsl_shell.h"
#include "fml_log.h"
#include "fml_shell.h"
#include "fml_vfs.h"

#include <string.h>

static char s_rx[512];
static unsigned s_rx_len;
static unsigned s_rx_pos;

static char s_log[128];
static unsigned s_log_len;
static unsigned s_log_lost;
static unsigned s_log_clear_count;

static char s_written[32];
static unsigned s_write_count;

/* ---- bsl_shell 桩：USART3 换成内存队列（出口见 ut_host_io.c） ---- */
bsl_err_t bsl_shell_init(void) { return BSL_OK; }
const char *bsl_shell_label(void) { return "USART3_CH340"; }
uint32_t bsl_shell_baud(void) { return 115200U; }
const char *bsl_shell_pins(void) { return "PB10/PB11"; }

int bsl_shell_read_byte(char *out)
{
    if (s_rx_pos >= s_rx_len) {
        return 0;
    }
    *out = s_rx[s_rx_pos++];
    return 1;
}

uint32_t bsl_shell_rx_dropped(void) { return 1U; }
uint32_t bsl_shell_rx_errors(void) { return 2U; }
uint32_t bsl_shell_tx_dropped(void) { return 3U; }

/* ---- 内存日志缓冲 ---- */
unsigned fml_log_buffer_count(void) { return s_log_len; }
unsigned fml_log_buffer_lost(void) { return s_log_lost; }
unsigned fml_log_buffer_seq(void) { return s_log_len; }
unsigned fml_log_uptime_ms(void) { return 1234U; }

void fml_log_buffer_clear(void)
{
    s_log_len = 0U;
    s_log_clear_count++;
}

unsigned fml_log_buffer_pump(unsigned *cursor, char *buf, unsigned cap,
                             unsigned *skipped)
{
    unsigned avail;
    unsigned n = 0U;

    *skipped = 0U;
    if (*cursor >= s_log_len) {
        return 0U;
    }
    avail = s_log_len - *cursor;
    while (n < cap && n < avail) {
        buf[n] = s_log[*cursor + n];
        n++;
    }
    *cursor += n;
    return n;
}

/* ---- fml 侧依赖桩 ---- */
const char *fml_sn_text(void) { return "SN0"; }
const char *fml_version_text(void) { return "v9.9.9-test"; }

/* ---- 内存节点 ---- */
static int led_state_read(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    (void)arg;
    if (cap < 2U) {
        return -1;
    }
    buf[0] = '1';
    buf[1] = '\0';
    return 0; /* 项目约定：节点读回调成功返回 0（见 fml_vfs.h） */
}

static int led_state_write(void *ctx, int arg, const char *value)
{
    (void)ctx;
    (void)arg;
    s_write_count++;
    strncpy(s_written, value, sizeof(s_written) - 1U);
    s_written[sizeof(s_written) - 1U] = '\0';
    return 0;
}

static int bad_read(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    (void)arg;
    (void)buf;
    (void)cap;
    return -1;
}

static int bad_write(void *ctx, int arg, const char *value)
{
    (void)ctx;
    (void)arg;
    (void)value;
    return BSL_ERR_INVAL;
}

static const fml_vfs_node_t s_nodes[] = {
    {"/dev/led/state", "rw", "led 0/1", led_state_read, led_state_write, 0, 0, 1},
    {"/dev/led/bright", "rw", "brightness", led_state_read, led_state_write, 0, 0, 2},
    {"/dev/version/state", "r", "fw version", led_state_read, 0, 0, 0, 3},
    {"/dev/cmd/inject", "rw", "write only", 0, led_state_write, 0, 0, 4},
    {"/dev/misc/broken", "rw", "read fails", bad_read, bad_write, 0, 0, 5},
};

/* next_token 原地写 NUL，参数行必须是可写内存，不能直接传字符串字面量。 */
static char s_line[64];

static char *cmd_line(const char *text)
{
    strncpy(s_line, text, sizeof(s_line) - 1U);
    s_line[sizeof(s_line) - 1U] = '\0';
    return s_line;
}

static unsigned count_str(const char *hay, const char *needle)
{
    unsigned n = 0U;
    const char *p = hay;

    while ((p = strstr(p, needle)) != 0) {
        n++;
        p++;
    }
    return n;
}

static void log_put(const char *text)
{
    while (*text != '\0' && s_log_len + 1U < sizeof(s_log)) {
        s_log[s_log_len++] = *text++;
    }
}

/* 每个用例前把输入队列、输出、cwd、日志缓冲一起复位；行缓冲由 init 清。
 * 构造函数已经把构造表里的 5 个节点 + shell 自己的 3 个 /dev/uart/shell
 * 注册进全局表，这里不能重复注册（fml_vfs_register 会拒重复路径）。 */
static void reset_all(void)
{
    s_rx_len = 0U;
    s_rx_pos = 0U;
    ut_out_reset();
    fml_shell_cwd_set("/");
    s_log_len = 0U;
    s_log_lost = 0U;
    s_log_clear_count = 0U;
    s_write_count = 0U;
    s_written[0] = '\0';
    (void)fml_shell_init();
    ut_out_reset();
}

static void feed(const char *s)
{
    while (*s != '\0') {
        if (s_rx_len < sizeof(s_rx)) {
            s_rx[s_rx_len++] = *s;
        }
        s++;
    }
    fml_shell_poll();
}

/* ---- IO 底座 ---- */

static void test_io(void)
{
    char buf[FML_SHELL_PATH_MAX];
    char *cursor;

    ut_begin("streq：全等才成立，NULL 一律不等");
    UT_EQ(fml_shell_streq("ls", "ls"), 1);
    UT_EQ(fml_shell_streq("ls", "l"), 0);
    UT_EQ(fml_shell_streq("ls", 0), 0);
    UT_EQ(fml_shell_streq("", ""), 1);

    ut_begin("next_token：跳过连续空格、原地断词");
    cursor = cmd_line("  ls   -a  /dev ");
    UT_STR(fml_shell_next_token(&cursor), "ls");
    UT_STR(fml_shell_next_token(&cursor), "-a");
    UT_STR(fml_shell_next_token(&cursor), "/dev");
    UT_CHECK(fml_shell_next_token(&cursor) == 0);
    UT_CHECK(fml_shell_next_token(0) == 0);

    ut_begin("path_resolve：'.' 原地、'..' 上退、'//' 折叠、根不动");
    reset_all();
    fml_shell_cwd_set("/");
    UT_EQ(fml_shell_path_resolve("/dev/./led", buf, sizeof(buf)), 0);
    UT_STR(buf, "/dev/led");
    UT_EQ(fml_shell_path_resolve("/dev//led//", buf, sizeof(buf)), 0);
    UT_STR(buf, "/dev/led");
    UT_EQ(fml_shell_path_resolve("..", buf, sizeof(buf)), 0);
    UT_STR(buf, "/");
    fml_shell_cwd_set("/dev/led");
    UT_EQ(fml_shell_path_resolve("..", buf, sizeof(buf)), 0);
    UT_STR(buf, "/dev");
    UT_EQ(fml_shell_path_resolve(".", buf, sizeof(buf)), 0);
    UT_STR(buf, "/dev/led");
    UT_EQ(fml_shell_path_resolve("state", buf, sizeof(buf)), 0);
    UT_STR(buf, "/dev/led/state");

    ut_begin("path_resolve：NULL 与 cap 不够都上报 -1");
    UT_EQ(fml_shell_path_resolve(0, buf, sizeof(buf)), -1);
    fml_shell_cwd_set("/");
    UT_EQ(fml_shell_path_resolve("/dev", buf, 3U), -1);

    ut_begin("cwd：写入截到 PATH_MAX-1，NULL 不动");
    reset_all();
    fml_shell_cwd_set("/abcdefghijklmnopqrstuvwxyz0123456789");
    UT_EQ(strlen(fml_shell_cwd()), FML_SHELL_PATH_MAX - 1U);
    fml_shell_cwd_set(0);
    UT_EQ(strlen(fml_shell_cwd()), FML_SHELL_PATH_MAX - 1U);

    ut_begin("put_u32：0 与 32 位上限都完整输出");
    reset_all();
    fml_shell_put_u32(0U);
    UT_STR(ut_out_text(), "0");
    ut_out_reset();
    fml_shell_put_u32(115200U);
    UT_STR(ut_out_text(), "115200");
    ut_out_reset();
    fml_shell_put_u32(4294967295U);
    UT_STR(ut_out_text(), "4294967295");
}

/* ---- 命令集 ---- */

static void test_cmd(void)
{
    ut_begin("help 列出全部命令");
    reset_all();
    fml_shell_cmd_help();
    UT_EQ(count_str(ut_out_text(), "echo <value> > <path>"), 1);
    UT_EQ(count_str(ut_out_text(), "logcat [-d|-c]"), 1);
    UT_EQ(count_str(ut_out_text(), "read <path>"), 1);
    UT_EQ(count_str(ut_out_text(), "<tab>"), 1);

    ut_begin("pwd 打印当前目录");
    reset_all();
    fml_shell_cwd_set("/dev/led");
    fml_shell_cmd_pwd();
    UT_STR(ut_out_text(), "/dev/led\r\n");

    ut_begin("cd：无参回根、.. 上退、子目录进");
    reset_all();
    fml_shell_cmd_cd(0);
    UT_STR(fml_shell_cwd(), "/");
    fml_shell_cmd_cd("dev");
    UT_STR(fml_shell_cwd(), "/dev");
    fml_shell_cmd_cd("led");
    UT_STR(fml_shell_cwd(), "/dev/led");
    fml_shell_cmd_cd("..");
    UT_STR(fml_shell_cwd(), "/dev");

    ut_begin("cd 失败：不存在报 ENOENT，指到设备节点报 ENOTDIR，且不改 cwd");
    reset_all();
    fml_shell_cwd_set("/dev");
    fml_shell_cmd_cd("/nope");
    UT_STR(ut_out_text(), "ENOENT: no such directory\r\n");
    UT_STR(fml_shell_cwd(), "/dev");
    ut_out_reset();
    fml_shell_cmd_cd("/dev/led/state");
    UT_STR(ut_out_text(), "ENOTDIR: not a directory\r\n");
    UT_STR(fml_shell_cwd(), "/dev");

    ut_begin("ls 根：目录挂 /，只列一层");
    reset_all();
    fml_shell_cmd_ls(0, "/");
    UT_EQ(count_str(ut_out_text(), "dev/\r\n"), 1);

    ut_begin("ls -a /dev：长格式带权限列与描述");
    reset_all();
    fml_shell_cmd_ls(1, "/dev");
    UT_EQ(count_str(ut_out_text(), "dr-x led/\r\n"), 1);
    UT_EQ(count_str(ut_out_text(), "dr-x version/\r\n"), 1);

    ut_begin("ls 指到具体节点：只回这一条，带 mode 与 desc");
    reset_all();
    fml_shell_cmd_ls(1, "/dev/led/state");
    UT_STR(ut_out_text(), "rw-  state  led 0/1\r\n");

    ut_begin("ls 不存在：ENOENT");
    reset_all();
    fml_shell_cmd_ls(0, "/dev/none");
    UT_STR(ut_out_text(), "ENOENT\r\n");

    ut_begin("cat：正常读、EINVAL、EISDIR、ENOENT");
    reset_all();
    fml_shell_read_node("/dev/led/state");
    UT_STR(ut_out_text(), "1\r\n");
    ut_out_reset();
    fml_shell_read_node(0);
    UT_STR(ut_out_text(), "EINVAL\r\n");
    ut_out_reset();
    fml_shell_read_node("/dev/led");
    UT_STR(ut_out_text(), "EISDIR: is a directory\r\n");
    ut_out_reset();
    fml_shell_read_node("/dev/none");
    UT_STR(ut_out_text(), "ENOENT\r\n");

    ut_begin("cat：只写节点报 EACCES，读失败报 EIO");
    reset_all();
    fml_shell_read_node("/dev/cmd/inject");
    UT_STR(ut_out_text(), "EACCES: write-only\r\n");
    ut_out_reset();
    fml_shell_read_node("/dev/misc/broken");
    UT_STR(ut_out_text(), "EIO\r\n");

    ut_begin("write：成功回 OK，参数不对回 usage");
    reset_all();
    fml_shell_cmd_write_cmd(cmd_line("dev/led/state 0"));
    UT_STR(ut_out_text(), "OK\r\n");
    UT_EQ(s_write_count, 1U);
    UT_STR(s_written, "0");
    ut_out_reset();
    fml_shell_cmd_write_cmd(cmd_line("/dev/led/state"));
    UT_STR(ut_out_text(), "usage: write <path> <value>\r\n");
    ut_out_reset();
    fml_shell_cmd_write_cmd(cmd_line("/dev/led/state 1 extra"));
    UT_STR(ut_out_text(), "usage: write <path> <value>\r\n");
    UT_EQ(s_write_count, 1U);

    ut_begin("write：只读节点 EACCES、目录 EISDIR、节点写失败带错误码");
    reset_all();
    fml_shell_cmd_write_cmd(cmd_line("/dev/version/state 1"));
    UT_STR(ut_out_text(), "EACCES: read-only\r\n");
    ut_out_reset();
    fml_shell_cmd_write_cmd(cmd_line("/dev/led 1"));
    UT_STR(ut_out_text(), "EISDIR: is a directory\r\n");
    ut_out_reset();
    fml_shell_cmd_write_cmd(cmd_line("/dev/misc/broken 1"));
    UT_STR(ut_out_text(), "ERROR EINVAL\r\n");

    ut_begin("echo：值 + '>' + 路径才执行，缺项或多一项都回 usage");
    reset_all();
    fml_shell_cmd_echo(cmd_line("1 > /dev/led/state"));
    UT_STR(ut_out_text(), "OK\r\n");
    UT_STR(s_written, "1");
    ut_out_reset();
    fml_shell_cmd_echo(cmd_line("1 /dev/led/state"));
    UT_STR(ut_out_text(), "usage: echo <value> > <path>\r\n");
    ut_out_reset();
    fml_shell_cmd_echo(cmd_line("1 > /dev/led/state extra"));
    UT_STR(ut_out_text(), "usage: echo <value> > <path>\r\n");
    ut_out_reset();
    fml_shell_cmd_echo(cmd_line(""));
    UT_STR(ut_out_text(), "usage: echo <value> > <path>\r\n");

    ut_begin("uname 与 uptime 的格式");
    reset_all();
    fml_shell_cmd_uname();
    UT_STR(ut_out_text(), "stm32f429 freertos v9.9.9-test\r\n");
    ut_out_reset();
    fml_shell_cmd_uptime();
    UT_STR(ut_out_text(), "up 1.234 s\r\n");

    ut_begin("clear 只打空行，线上不出现转义字节");
    reset_all();
    fml_shell_cmd_clear();
    UT_EQ(count_str(ut_out_text(), "\r\n"), 32);
    UT_EQ(count_str(ut_out_text(), "\x1b"), 0);

    ut_begin("logcat -d：抬头 + 已有缓冲，不进入跟随");
    reset_all();
    log_put("hello\n");
    fml_shell_cmd_logcat("-d");
    UT_EQ(count_str(ut_out_text(), "[logcat] 6 B, lost 0 B, uptime 1234 ms"), 1);
    UT_EQ(count_str(ut_out_text(), "hello"), 1);
    UT_EQ(count_str(ut_out_text(), "following"), 0);
    UT_EQ(fml_shell_logcat_active(), 0);

    ut_begin("logcat：不带参数进入跟随，按键结束后退回");
    reset_all();
    log_put("boot\n");
    fml_shell_cmd_logcat(0);
    UT_EQ(count_str(ut_out_text(), "-- logcat: following, any key to stop --"), 1);
    UT_EQ(fml_shell_logcat_active(), 1);
    s_rx[0] = 'q';
    s_rx_len = 1U;
    s_rx_pos = 0U;
    UT_EQ(fml_shell_logcat_poll(), 1);
    UT_EQ(fml_shell_logcat_active(), 0);

    ut_begin("logcat -c 清空缓冲，参数不认识回 usage");
    reset_all();
    log_put("abc");
    fml_shell_cmd_logcat("-c");
    UT_STR(ut_out_text(), "logcat: buffer cleared\r\n");
    UT_EQ(s_log_clear_count, 1U);
    UT_EQ(fml_log_buffer_count(), 0U);
    ut_out_reset();
    fml_shell_cmd_logcat("-x");
    UT_STR(ut_out_text(), "usage: logcat [-d|-c]\r\n");
}

/* ---- REPL ---- */

static void test_repl(void)
{
    unsigned i;

    ut_begin("init 输出 banner 与提示符，末尾不留控制序列");
    reset_all();
    ut_out_reset();
    UT_EQ(fml_shell_init(), 0);
    UT_EQ(count_str(ut_out_text(), "shell mode"), 1);
    /* 上下两条横线必须逐字节相同：标题独立成行，不嵌在横线中间。 */
    UT_EQ(count_str(ut_out_text(), "============================================\r\n"), 2);
    UT_EQ(count_str(ut_out_text(), "================ shell mode ================"), 0);
    UT_EQ(count_str(ut_out_text(), "USART3_CH340 115200 8N1 ready"), 1);
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);
    UT_EQ(count_str(ut_out_text(), "\x1b"), 0);   /* 不再补发任何转义字节 */

    ut_begin("回车分发首词，提示符重画一次");
    reset_all();
    feed("pwd\r");
    UT_EQ(count_str(ut_out_text(), "pwd"), 1);          /* 回显 */
    UT_EQ(count_str(ut_out_text(), "/\r\n"), 1);         /* pwd 的输出 */
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);      /* 重画一次提示符 */

    ut_begin("CR 后紧跟的 LF 不再算一次回车");
    reset_all();
    feed("pwd\r\n");
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);
    feed("\n");
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 2);

    ut_begin("空行只重画提示符，不执行命令");
    reset_all();
    ut_out_reset();
    feed("\r");
    UT_STR(ut_out_text(), "SN0:/> ");

    ut_begin("可打印字符回显；不可打印字符吞掉且不进缓冲");
    reset_all();
    feed("p");
    feed("\x01");
    feed("wd\r");
    UT_EQ(count_str(ut_out_text(), "pwd"), 1);

    ut_begin("未知命令回 unknown，其他命令不受影响");
    reset_all();
    feed("nope\r");
    UT_EQ(count_str(ut_out_text(), "unknown command; type 'help'"), 1);
    UT_STR(fml_shell_cwd(), "/");

    ut_begin("退格：空行上按退格什么都不做");
    reset_all();
    ut_out_reset();
    feed("\b\b");
    UT_STR(ut_out_text(), "");

    ut_begin("退格：删字符并回显 退格-空格-退格");
    reset_all();
    ut_out_reset();
    feed("ab");
    feed("\b");
    UT_EQ(count_str(ut_out_text(), "\b \b"), 1);

    ut_begin("超长行：只回一次 ERROR: line too long，且不执行半条命令");
    reset_all();
    ut_out_reset();
    for (i = 0U; i < 200U; i++) {
        feed("x");
    }
    feed("\r");
    UT_EQ(count_str(ut_out_text(), "ERROR: line too long"), 1);
    UT_EQ(count_str(ut_out_text(), "unknown command"), 0);

    ut_begin("超长行：退格删回装得下就撤销溢出，后续命令照常执行");
    reset_all();
    ut_out_reset();
    for (i = 0U; i < 200U; i++) {
        feed("x");
    }
    for (i = 0U; i < 200U; i++) {
        feed("\b");
    }
    feed("help\r");
    UT_EQ(count_str(ut_out_text(), "ERROR: line too long"), 1);
    UT_EQ(count_str(ut_out_text(), "commands:"), 1);

    ut_begin("Tab：唯一前缀补全命令名并跟空格，回车后直接执行");
    reset_all();
    ut_out_reset();
    feed("unam\t");
    UT_EQ(count_str(ut_out_text(), "uname "), 1);
    feed("\r");
    UT_EQ(count_str(ut_out_text(), "stm32f429 freertos v9.9.9-test\r\n"), 1);

    ut_begin("Tab：路径唯一命中设备节点，补全并跟空格");
    reset_all();
    ut_out_reset();
    feed("cat /dev/led/s\t");
    UT_EQ(count_str(ut_out_text(), "cat /dev/led/state "), 1);
    feed("\r");
    UT_EQ(count_str(ut_out_text(), "1\r\n"), 1);

    ut_begin("Tab：命中目录补到 '/'，不再跟空格");
    reset_all();
    ut_out_reset();
    feed("cat /dev/ve\t");
    UT_EQ(count_str(ut_out_text(), "cat /dev/version/"), 1);
    UT_EQ(count_str(ut_out_text(), "cat /dev/version/ "), 0);

    ut_begin("Tab：没有候选什么都不追加");
    reset_all();
    ut_out_reset();
    feed("cat /dev/zz\t");
    UT_EQ(count_str(ut_out_text(), "cat /dev/zz"), 1);
    feed("\r");
    UT_EQ(count_str(ut_out_text(), "ENOENT\r\n"), 1);

    ut_begin("Tab：多命中共有前缀相同即补不出东西（二次 Tab 静默）");
    reset_all();
    ut_out_reset();
    feed("c\t");   /* cd / cat / clear 都以 c 开头，公共前缀就是 c */
    feed("\t");
    UT_STR(ut_out_text(), "c");

    ut_begin("Tab：行尾是空格时不补，避免补出半截命令");
    reset_all();
    ut_out_reset();
    feed("ls \t");
    UT_EQ(count_str(ut_out_text(), "ls "), 1);
    UT_EQ(count_str(ut_out_text(), "ls  "), 0);
}

void test_fml_shell(void)
{
    test_io();
    test_cmd();
    test_repl();
}
