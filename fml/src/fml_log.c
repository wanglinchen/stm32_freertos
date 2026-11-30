/* fml 日志门面：级别/模块前缀/十进制格式化/启动 banner。
 * 真正的字节传输在 bsl_serial，本层不碰 HAL 或 DTB。 */

#include "fml_log.h"
#include "fml_version.h"
#include "bsl_serial.h"

void fml_log_puts(const char *s)
{
    bsl_serial_write(s);
}

void fml_log_put_dec(int value)
{
    char buf[12];
    char *p = buf + sizeof(buf);
    unsigned magnitude;

    *--p = '\0';
    if (value < 0) {
        magnitude = (unsigned)(-(value + 1)) + 1U;
    } else {
        magnitude = (unsigned)value;
    }
    do {
        *--p = (char)('0' + (magnitude % 10U));
        magnitude /= 10U;
    } while (magnitude != 0U);
    if (value < 0) {
        *--p = '-';
    }
    bsl_serial_write(p);
}

void fml_log_mod_puts(const char *mod, const char *s)
{
    fml_log_puts("[");
    fml_log_puts(mod);
    fml_log_puts("] ");
    fml_log_puts(s);
}

void fml_log_dump_ring(void)
{
    bsl_serial_dump_ring();
}

void fml_log_startup_banner(void)
{
    /* 串口实例/波特率来自 DTB；UART 没起来就什么都不打，也不记账。 */
    if (bsl_serial_init() != BSL_OK) {
        return;
    }
    fml_log_puts("\r\n");
    fml_log_puts(g_fml_version.project);
    fml_log_puts(": ");
    fml_log_puts(bsl_serial_label());
    fml_log_puts(" ");
    fml_log_put_dec((int)bsl_serial_baud());
    fml_log_puts(" debug ready\r\n");
    fml_log_puts("[fw] version ");
    fml_log_puts(fml_version_text());
    fml_log_puts("\r\n");
}
