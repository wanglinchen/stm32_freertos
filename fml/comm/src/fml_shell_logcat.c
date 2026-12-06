/* shell 的 logcat 命令：fml_shell_logcat.c
 *
 * 从 fml_shell_cmd.c 拆出来（那份原本 597 行，离 600 行的"大文件"阈值只剩 3 行，
 * 再加一条命令就得进例外清单）。logcat 是唯一有"状态"的命令：它有一个跟随标记
 * 和一个游标，生命周期跨多条命令、由 REPL 的 poll 驱动；其它命令都是无状态的
 * 一次调用。按"有没有跨调用的状态"切一刀，比按行数硬切干净。
 *
 * 语义照抄 Android logcat：
 *   - 不带参数：先补已有缓冲，再一直跟随新日志（这就是用户要的"实时看"），
 *     按任意键停止；
 *   - `-d`：只补已有缓冲就返回（dump）；
 *   - `-c`：清空缓冲。
 * 内容就是 UART1 上已经出过的那些字节，另外还可能包含 user 档没打出来、
 * 只进了缓冲的 banner —— 只接 shell 线也能看到完整启动过程。
 *
 * 不走 VFS 的原因：`cat` 是单次 80 B 读且没有 offset，节点式实现只会吐碎片。
 * 分块 64 B 是因为缓冲里可能没有 NUL，不能整体当字符串交给 fml_shell_puts。
 */

#include "fml_shell_logcat.h"
#include "fml_shell_io.h"

#include "bsl_shell.h"
#include "fml_log.h"

#include <stdint.h>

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