/* 串口出口桩的实现：见 ut_host_io.h。
 *
 * 缓冲开大一点：REPL 用例会在一条里推进 200 个字符 + 退格回显。
 */
#include "ut_host_io.h"

#include "bsl_shell.h"

static char s_out[8192];
static unsigned s_out_len;

const char *ut_out_text(void) { return s_out; }
unsigned ut_out_len(void) { return s_out_len; }

void ut_out_reset(void)
{
    s_out_len = 0U;
    s_out[0] = '\0';
}

void bsl_shell_write(const char *s)
{
    while (*s != '\0' && s_out_len + 1U < sizeof(s_out)) {
        s_out[s_out_len++] = *s++;
        s_out[s_out_len] = '\0';
    }
}

int bsl_shell_write_bytes(const char *buf, int len)
{
    int i;

    for (i = 0; i < len; i++) {
        if (s_out_len + 1U >= sizeof(s_out)) {
            break;
        }
        s_out[s_out_len++] = buf[i];
        s_out[s_out_len] = '\0';
    }
    return len;
}