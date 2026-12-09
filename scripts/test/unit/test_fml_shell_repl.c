/* fml_shell 的 REPL 单元测试：行编辑器 + 首词分发。
 *
 * 之前这一层只能上板敲：退格撤销溢出、CR/LF 去重、非可打印字符丢弃这些
 * 分支，串口助手上一条条试。现在把 vfs（链真身）、sn / beep / 命令集全部桩化，
 * 就能在 PC 上反复跑。串口出口由 ut_host_io.c 统一提供。
 */
#include "ut.h"
#include "ut_host_io.h"

#include "bsl_err.h"
#include "bsl_shell.h"
#include "fml_beep.h"
#include "fml_shell.h"
#include "fml_shell_cmd.h"
#include "fml_sn.h"

#include <string.h>

static char s_rx[512];
static unsigned s_rx_len;
static unsigned s_rx_pos;

static char s_last_cmd[16];
static unsigned s_cmd_count;
static int s_logcat_active;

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

/* ---- fml 侧依赖桩 ---- */
const char *fml_sn_text(void) { return "SN0"; }
int fml_beep_init(void) { return 0; }

static void record(const char *name)
{
    s_cmd_count++;
    strncpy(s_last_cmd, name, sizeof(s_last_cmd) - 1U);
    s_last_cmd[sizeof(s_last_cmd) - 1U] = '\0';
}

void fml_shell_cmd_help(void) { record("help"); }
void fml_shell_cmd_pwd(void) { record("pwd"); }
void fml_shell_cmd_cd(const char *arg) { (void)arg; record("cd"); }
void fml_shell_cmd_ls(int long_format, const char *arg)
{
    (void)long_format;
    (void)arg;
    record("ls");
}
void fml_shell_read_node(const char *path)
{
    (void)path;
    record("cat");
}
void fml_shell_cmd_echo(char *args)
{
    (void)args;
    record("echo");
}
void fml_shell_cmd_write_cmd(char *args)
{
    (void)args;
    record("write");
}
void fml_shell_cmd_uname(void) { record("uname"); }
void fml_shell_cmd_uptime(void) { record("uptime"); }
void fml_shell_cmd_clear(void) { record("clear"); }
void fml_shell_cmd_logcat(const char *arg)
{
    (void)arg;
    record("logcat");
    s_logcat_active = 1;
}
int fml_shell_logcat_active(void) { return s_logcat_active; }
int fml_shell_logcat_poll(void)
{
    s_logcat_active = 0;
    return 1;
}

/* ---- 辅助 ---- */
static void shell_reset(void)
{
    s_rx_len = 0U;
    s_rx_pos = 0U;
    ut_out_reset();
    s_cmd_count = 0U;
    s_last_cmd[0] = '\0';
    s_logcat_active = 0;
    (void)fml_shell_init(); /* 顺带清行缓冲，板子的开机路径就是这个 */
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

void test_fml_shell_repl(void)
{
    unsigned i;
    unsigned before;

    ut_begin("init 输出 banner 与提示符，末尾不留控制序列");
    shell_reset();          /* 内部已经 init 过一次，清掉它的输出 */
    ut_out_reset();
    UT_EQ(fml_shell_init(), 0);
    UT_EQ(count_str(ut_out_text(), "shell mode"), 1);
    /* 上下两条横线必须逐字节相同：标题改成独立一行，不再嵌在横线中间
     * （嵌中间时比例字体的串口工具会把上下两条渲染成不同长度）。 */
    UT_EQ(count_str(ut_out_text(), "============================================\r\n"), 2);
    UT_EQ(count_str(ut_out_text(), "================ shell mode ================"), 0);
    UT_EQ(count_str(ut_out_text(), "USART3_CH340 115200 8N1 ready"), 1);
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);
    UT_EQ(count_str(ut_out_text(), "\x1b"), 0);   /* 不再补发任何转义字节 */
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);
    UT_EQ(s_cmd_count, 2U);   /* reset 里那次 + 这里那次 */
    UT_STR(s_last_cmd, "help");

    ut_begin("回车分发首词，提示符重画一次");
    shell_reset();
    before = s_cmd_count;
    feed("pwd\r");
    UT_EQ(s_cmd_count, before + 1U);
    UT_STR(s_last_cmd, "pwd");
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);

    ut_begin("CR 后紧跟的 LF 不再算一次回车");
    shell_reset();
    before = s_cmd_count;
    feed("pwd\r\n");
    UT_EQ(s_cmd_count, before + 1U);
    feed("\n");
    UT_EQ(s_cmd_count, before + 1U);

    ut_begin("空行只重画提示符，不执行命令");
    shell_reset();
    before = s_cmd_count;
    feed("\r");
    UT_EQ(s_cmd_count, before);
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);

    ut_begin("可打印字符回显；不可打印字符吞掉且不进缓冲");
    shell_reset();
    before = s_cmd_count;
    feed("p");
    feed("\x01");
    feed("wd\r");
    UT_EQ(s_cmd_count, before + 1U);
    UT_STR(s_last_cmd, "pwd");
    UT_EQ(count_str(ut_out_text(), "pwd"), 1);

    ut_begin("退格：空行上按退格什么都不做");
    shell_reset();
    ut_out_reset();
    feed("\b\b");
    UT_STR(ut_out_text(), "");

    ut_begin("退格：删字符并回显 退格-空格-退格");
    shell_reset();
    ut_out_reset();
    feed("ab");
    feed("\b");
    UT_EQ(count_str(ut_out_text(), "\b \b"), 1);

    ut_begin("超长行：只回一次 ERROR: line too long，且不执行半条命令");
    shell_reset();
    before = s_cmd_count;
    for (i = 0U; i < 200U; i++) {
        feed("x");
    }
    feed("\r");
    UT_EQ(count_str(ut_out_text(), "ERROR: line too long"), 1);
    UT_EQ(s_cmd_count, before);

    ut_begin("超长行：退格删回装得下就撤销溢出，后续命令照常执行");
    shell_reset();
    before = s_cmd_count;
    for (i = 0U; i < 200U; i++) {
        feed("x");
    }
    for (i = 0U; i < 200U; i++) {
        feed("\b");
    }
    feed("help\r");
    UT_EQ(s_cmd_count, before + 1U);
    UT_STR(s_last_cmd, "help");

    ut_begin("logcat 跟随模式：按键结束跟随后重画提示符");
    shell_reset();
    feed("logcat\r");
    UT_STR(s_last_cmd, "logcat");
    ut_out_reset();
    feed("q");
    UT_EQ(count_str(ut_out_text(), "-- logcat stopped --"), 1);
    UT_EQ(count_str(ut_out_text(), "SN0:/> "), 1);
}
