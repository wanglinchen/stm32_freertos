/* fml_shell_cmd 宿主机单元测试：cd / ls / cat / echo / write / uname /
 * uptime / logcat 这些"命令侧"分支。
 *
 * 命令侧最容易出错的地方是错误码分支（EISDIR vs ENOENT vs EACCES）和参数个数
 * 校验——两者都只在敲错的时候才走，上板很难每次都覆盖。这里挂一组内存节点，
 * 把 fml_log 的 2 KB 缓冲换成一段字符串，就能把这些分支全跑一遍。
 *
 * 被测源码零改动；fml_vfs 链真身，串口出口由 ut_host_io.c 提供。
 */
#include "ut.h"
#include "ut_host_io.h"

#include "bsl_shell.h"
#include "fml_log.h"
#include "fml_shell_cmd.h"
#include "fml_shell_io.h"
#include "fml_vfs.h"

#include <string.h>

static char s_rx[64];
static unsigned s_rx_len;
static unsigned s_rx_pos;

static char s_log[128];
static unsigned s_log_len;
static unsigned s_log_lost;
static unsigned s_log_clear_count;

static char s_written[32];
static unsigned s_write_count;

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

const char *fml_version_text(void) { return "v9.9.9-test"; }

int bsl_shell_read_byte(char *out)
{
    if (s_rx_pos >= s_rx_len) {
        return 0;
    }
    *out = s_rx[s_rx_pos++];
    return 1;
}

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

static void nodes_init(void)
{
    unsigned i;

    for (i = 0U; i < (sizeof(s_nodes) / sizeof(s_nodes[0])); i++) {
        (void)fml_vfs_register(&s_nodes[i]);
    }
}

/* next_token 原地写 NUL，参数行必须是可写内存，不能直接传字符串字面量。 */
static char s_line[64];

static char *cmd_line(const char *text)
{
    strncpy(s_line, text, sizeof(s_line) - 1U);
    s_line[sizeof(s_line) - 1U] = '\0';
    return s_line;
}

static void cmd_reset(void)
{
    ut_out_reset();
    fml_shell_cwd_set("/");
    s_rx_len = 0U;
    s_rx_pos = 0U;
    s_log_len = 0U;
    s_log_lost = 0U;
    s_log_clear_count = 0U;
    s_write_count = 0U;
    s_written[0] = '\0';
}

static void log_put(const char *text)
{
    while (*text != '\0' && s_log_len + 1U < sizeof(s_log)) {
        s_log[s_log_len++] = *text++;
    }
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

void test_fml_shell_cmd(void)
{
    nodes_init();

    ut_begin("help 列出全部命令");
    cmd_reset();
    fml_shell_cmd_help();
    UT_EQ(count_str(ut_out_text(), "echo <value> > <path>"), 1);
    UT_EQ(count_str(ut_out_text(), "logcat [-d|-c]"), 1);
    UT_EQ(count_str(ut_out_text(), "read <path>"), 1);

    ut_begin("pwd 打印当前目录");
    cmd_reset();
    fml_shell_cwd_set("/dev/led");
    fml_shell_cmd_pwd();
    UT_STR(ut_out_text(), "/dev/led\r\n");

    ut_begin("cd：无参回根、.. 上退、子目录进");
    cmd_reset();
    fml_shell_cwd_set("/dev/led");
    fml_shell_cmd_cd(0);
    UT_STR(fml_shell_cwd(), "/");
    fml_shell_cmd_cd("dev");
    UT_STR(fml_shell_cwd(), "/dev");
    fml_shell_cmd_cd("led");
    UT_STR(fml_shell_cwd(), "/dev/led");
    fml_shell_cmd_cd("..");
    UT_STR(fml_shell_cwd(), "/dev");

    ut_begin("cd 失败：不存在报 ENOENT，指到设备节点报 ENOTDIR，且不改 cwd");
    cmd_reset();
    fml_shell_cwd_set("/dev");
    fml_shell_cmd_cd("/nope");
    UT_STR(ut_out_text(), "ENOENT: no such directory\r\n");
    UT_STR(fml_shell_cwd(), "/dev");
    ut_out_reset();
    fml_shell_cmd_cd("/dev/led/state");
    UT_STR(ut_out_text(), "ENOTDIR: not a directory\r\n");
    UT_STR(fml_shell_cwd(), "/dev");

    ut_begin("ls 根：目录挂 /，只列一层");
    cmd_reset();
    fml_shell_cmd_ls(0, "/");
    UT_EQ(count_str(ut_out_text(), "dev/\r\n"), 1);
    UT_EQ(count_str(ut_out_text(), "/\r\n"), 1);

    ut_begin("ls -a /dev：长格式带权限列与描述");
    cmd_reset();
    fml_shell_cmd_ls(1, "/dev");
    UT_EQ(count_str(ut_out_text(), "dr-x led/\r\n"), 1);
    UT_EQ(count_str(ut_out_text(), "dr-x version/\r\n"), 1);

    ut_begin("ls 指到具体节点：只回这一条，带 mode 与 desc");
    cmd_reset();
    fml_shell_cmd_ls(1, "/dev/led/state");
    UT_STR(ut_out_text(), "rw-  state  led 0/1\r\n");

    ut_begin("ls 不存在：ENOENT");
    cmd_reset();
    fml_shell_cmd_ls(0, "/dev/none");
    UT_STR(ut_out_text(), "ENOENT\r\n");

    ut_begin("cat：正常读、EINVAL、EISDIR、ENOENT");
    cmd_reset();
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
    cmd_reset();
    fml_shell_read_node("/dev/cmd/inject");
    UT_STR(ut_out_text(), "EACCES: write-only\r\n");
    ut_out_reset();
    fml_shell_read_node("/dev/misc/broken");
    UT_STR(ut_out_text(), "EIO\r\n");

    ut_begin("write：成功回 OK，参数不对回 usage");
    cmd_reset();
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
    cmd_reset();
    fml_shell_cmd_write_cmd(cmd_line("/dev/version/state 1"));
    UT_STR(ut_out_text(), "EACCES: read-only\r\n");
    ut_out_reset();
    fml_shell_cmd_write_cmd(cmd_line("/dev/led 1"));
    UT_STR(ut_out_text(), "EISDIR: is a directory\r\n");
    ut_out_reset();
    fml_shell_cmd_write_cmd(cmd_line("/dev/misc/broken 1"));
    UT_STR(ut_out_text(), "ERROR EINVAL\r\n");

    ut_begin("echo：值 + '>' + 路径才执行，缺项或多一项都回 usage");
    cmd_reset();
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
    cmd_reset();
    fml_shell_cmd_uname();
    UT_STR(ut_out_text(), "stm32f429 freertos v9.9.9-test\r\n");
    ut_out_reset();
    fml_shell_cmd_uptime();
    UT_STR(ut_out_text(), "up 1.234 s\r\n");

    ut_begin("clear 只打空行，线上不出现转义字节");
    cmd_reset();
    fml_shell_cmd_clear();
    UT_EQ(count_str(ut_out_text(), "\r\n"), 32);
    UT_EQ(count_str(ut_out_text(), "\x1b"), 0);

    ut_begin("logcat -d：抬头 + 已有缓冲，不进入跟随");
    cmd_reset();
    log_put("hello\n");
    fml_shell_cmd_logcat("-d");
    UT_EQ(count_str(ut_out_text(), "[logcat] 6 B, lost 0 B, uptime 1234 ms"), 1);
    UT_EQ(count_str(ut_out_text(), "hello"), 1);
    UT_EQ(count_str(ut_out_text(), "following"), 0);
    UT_EQ(fml_shell_logcat_active(), 0);

    ut_begin("logcat：不带参数进入跟随，按键结束后退回");
    cmd_reset();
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
    cmd_reset();
    log_put("abc");
    fml_shell_cmd_logcat("-c");
    UT_STR(ut_out_text(), "logcat: buffer cleared\r\n");
    UT_EQ(s_log_clear_count, 1U);
    UT_EQ(fml_log_buffer_count(), 0U);
    ut_out_reset();
    fml_shell_cmd_logcat("-x");
    UT_STR(ut_out_text(), "usage: logcat [-d|-c]\r\n");
}
