/* 功能层设备节点 shell：fml_shell.c
 *
 * 这是一个缩微的 /dev 设备节点控制台，不是完整 POSIX 文件系统：
 *   - 行缓冲 96 B，按空格分词；
 *   - 设备表是静态表，路径精确匹配；
 *   - cat 只做设备读取，echo/write 只做设备写入。
 *
 * 输出直接走 bsl_shell_uart，不受 AT+LOG / AT+LOGLEVEL 影响。
 */

#include "fml_shell.h"

#include "bsl_key.h"
#include "bsl_shell_uart.h"
#include "fml_beep.h"
#include "fml_led.h"
#include "fml_version.h"

#include <stdint.h>

#define FML_SHELL_LINE_MAX 96U
#define FML_SHELL_PROMPT "shell> "

typedef int (*fml_shell_read_fn)(void);
typedef int (*fml_shell_write_fn)(const char *value);

typedef struct {
    const char *path;
    const char *mode;
    const char *desc;
    fml_shell_read_fn read;
    fml_shell_write_fn write;
} fml_shell_node_t;

static fml_led_handle_t s_fml_shell_led;
static fml_beep_handle_t s_fml_shell_beep;
static bsl_key_handle_t s_fml_shell_key;
static char s_fml_shell_line[FML_SHELL_LINE_MAX];
static unsigned s_fml_shell_line_len;
static uint8_t s_fml_shell_overflow;
static uint8_t s_fml_shell_saw_cr;

static void shell_puts(const char *s)
{
    bsl_shell_uart_write(s);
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
        bsl_shell_uart_write_bytes(&digits[count], 1);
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

static int shell_parse_u32(const char *text, uint32_t *out)
{
    uint32_t value = 0U;
    unsigned digits = 0U;

    if (text == 0 || out == 0 || text[0] == '\0') {
        return -1;
    }
    while (*text != '\0') {
        uint32_t digit;

        if (*text < '0' || *text > '9') {
            return -1;
        }
        digit = (uint32_t)(*text - '0');
        if (value > (0xFFFFFFFFU - digit) / 10U) {
            return -1;
        }
        value = (value * 10U) + digit;
        digits++;
        text++;
    }
    if (digits == 0U) {
        return -1;
    }
    *out = value;
    return 0;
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

static int shell_led_read_channel(unsigned channel)
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint32_t value;

    if (s_fml_shell_led == 0 ||
        fml_led_handle_get_level(s_fml_shell_led, &red, &green, &blue) != 0) {
        return -1;
    }
    value = (channel == 0U) ? red : ((channel == 1U) ? green : blue);
    shell_put_u32(value);
    shell_crlf();
    return 0;
}

static int shell_led_write_channel(unsigned channel, const char *value)
{
    uint32_t parsed;
    uint8_t red = 0U;
    uint8_t green = 0U;
    uint8_t blue = 0U;

    if (s_fml_shell_led == 0 ||
        shell_parse_u32(value, &parsed) != 0 || parsed > 100U) {
        return -1;
    }
    if (fml_led_handle_get_level(s_fml_shell_led, &red, &green, &blue) != 0) {
        return -1;
    }
    if (channel == 0U) {
        red = (uint8_t)parsed;
    } else if (channel == 1U) {
        green = (uint8_t)parsed;
    } else {
        blue = (uint8_t)parsed;
    }
    return fml_led_handle_set_manual_level(s_fml_shell_led, red, green, blue);
}

static int shell_led_read_mode(void)
{
    if (s_fml_shell_led == 0) {
        return -1;
    }
    shell_puts(fml_led_handle_manual_active(s_fml_shell_led) != 0
                   ? "manual" : "auto");
    shell_crlf();
    return 0;
}

static int shell_led_write_mode(const char *value)
{
    if (s_fml_shell_led == 0 || value == 0) {
        return -1;
    }
    if (shell_streq(value, "auto") != 0) {
        return fml_led_handle_release_manual(s_fml_shell_led);
    }
    return -1;
}

static int shell_read_led_r(void)
{
    return shell_led_read_channel(0U);
}

static int shell_write_led_r(const char *value)
{
    return shell_led_write_channel(0U, value);
}

static int shell_read_led_g(void)
{
    return shell_led_read_channel(1U);
}

static int shell_write_led_g(const char *value)
{
    return shell_led_write_channel(1U, value);
}

static int shell_read_led_b(void)
{
    return shell_led_read_channel(2U);
}

static int shell_write_led_b(const char *value)
{
    return shell_led_write_channel(2U, value);
}

static int shell_read_beep(void)
{
    int on = 0;

    if (s_fml_shell_beep == 0 ||
        fml_beep_handle_get(s_fml_shell_beep, &on) != 0) {
        return -1;
    }
    shell_put_u32((uint32_t)on);
    shell_crlf();
    return 0;
}

static int shell_write_beep(const char *value)
{
    uint32_t parsed;

    if (s_fml_shell_beep == 0 ||
        shell_parse_u32(value, &parsed) != 0 || parsed > 1U) {
        return -1;
    }
    return fml_beep_handle_set(s_fml_shell_beep, (int)parsed);
}

static int shell_read_key(unsigned bit)
{
    unsigned mask = 0U;

    if (s_fml_shell_key == 0 ||
        bsl_key_handle_read(s_fml_shell_key, &mask) != BSL_OK) {
        return -1;
    }
    shell_puts(((mask & (1U << bit)) != 0U) ? "1" : "0");
    shell_crlf();
    return 0;
}

static int shell_read_key1(void)
{
    return shell_read_key(0U);
}

static int shell_read_key2(void)
{
    return shell_read_key(1U);
}

static int shell_read_board(void)
{
    shell_puts("WYF429-Challenger-V2 / STM32F429IGT6");
    shell_crlf();
    return 0;
}

static int shell_read_version(void)
{
    shell_puts(fml_version_text());
    shell_crlf();
    return 0;
}

static int shell_read_uart(void)
{
    shell_puts(bsl_shell_uart_label());
    shell_puts(" ");
    shell_put_u32(bsl_shell_uart_baud());
    shell_puts(" 8N1 TX=PC10 RX=PC11");
    shell_crlf();
    return 0;
}

static const fml_shell_node_t s_fml_shell_nodes[] = {
    {"/dev/led", "rw", "LED mode: auto|manual", shell_led_read_mode,
     shell_led_write_mode},
    {"/dev/led/r", "rw", "LED red 0..100", shell_read_led_r,
     shell_write_led_r},
    {"/dev/led/g", "rw", "LED green 0..100", shell_read_led_g,
     shell_write_led_g},
    {"/dev/led/b", "rw", "LED blue 0..100", shell_read_led_b,
     shell_write_led_b},
    {"/dev/beep", "rw", "beep 0|1", shell_read_beep, shell_write_beep},
    {"/dev/key/key1", "r", "KEY1 0|1", shell_read_key1, 0},
    {"/dev/key/key2", "r", "KEY2 0|1", shell_read_key2, 0},
    {"/dev/board", "r", "board id", shell_read_board, 0},
    {"/dev/version", "r", "firmware version", shell_read_version, 0},
    {"/dev/uart/shell", "r", "shell UART", shell_read_uart, 0},
};

static const fml_shell_node_t *shell_find_node(const char *path)
{
    unsigned i;

    for (i = 0U; i < (sizeof(s_fml_shell_nodes) / sizeof(s_fml_shell_nodes[0]));
         i++) {
        if (shell_streq(s_fml_shell_nodes[i].path, path) != 0) {
            return &s_fml_shell_nodes[i];
        }
    }
    return 0;
}

static void shell_node_status(int rc)
{
    if (rc == 0) {
        shell_puts("OK");
    } else {
        shell_puts("ERROR");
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
}

static void shell_cmd_ls(const char *path)
{
    unsigned i;

    if (path != 0 && shell_streq(path, "/dev") == 0) {
        shell_puts("ENOENT\r\n");
        return;
    }
    for (i = 0U; i < (sizeof(s_fml_shell_nodes) / sizeof(s_fml_shell_nodes[0]));
         i++) {
        shell_puts(s_fml_shell_nodes[i].mode);
        shell_puts(" ");
        shell_puts(s_fml_shell_nodes[i].path);
        shell_puts("  ");
        shell_puts(s_fml_shell_nodes[i].desc);
        shell_crlf();
    }
}

static void shell_cmd_cat(const char *path)
{
    const fml_shell_node_t *node;

    if (path == 0) {
        shell_puts("EINVAL\r\n");
        return;
    }
    node = shell_find_node(path);
    if (node == 0) {
        shell_puts("ENOENT\r\n");
        return;
    }
    if (node->read == 0) {
        shell_puts("EACCES: write-only\r\n");
        return;
    }
    if (node->read() != 0) {
        shell_puts("EIO\r\n");
    }
}

static void shell_cmd_write(const char *path, const char *value)
{
    const fml_shell_node_t *node;

    if (path == 0 || value == 0) {
        shell_puts("EINVAL\r\n");
        return;
    }
    node = shell_find_node(path);
    if (node == 0) {
        shell_puts("ENOENT\r\n");
        return;
    }
    if (node->write == 0) {
        shell_puts("EACCES: read-only\r\n");
        return;
    }
    shell_node_status(node->write(value));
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
    shell_puts("[shell] ");
    shell_puts(bsl_shell_uart_label());
    shell_puts(" ");
    shell_put_u32(bsl_shell_uart_baud());
    shell_puts(" 8N1 ready");
    shell_crlf();
    shell_puts("type 'help' for commands");
    shell_crlf();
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

int fml_shell_init(void)
{
    int rc;

    rc = (int)bsl_shell_uart_init();
    if (rc != 0) {
        return rc;
    }

    s_fml_shell_led = fml_led_open();
    s_fml_shell_beep = fml_beep_open();
    if (s_fml_shell_beep != 0) {
        (void)fml_beep_handle_init(s_fml_shell_beep);
    }
    s_fml_shell_key = bsl_key_open();

    shell_line_reset();
    shell_banner();
    return 0;
}

void fml_shell_poll(void)
{
    char c;

    while (bsl_shell_uart_read_byte(&c) != 0) {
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
                }
            } else if (c >= ' ' && c <= '~') {
                if (s_fml_shell_overflow != 0U) {
                    continue;
                }
                if (s_fml_shell_line_len + 1U < sizeof(s_fml_shell_line)) {
                    s_fml_shell_line[s_fml_shell_line_len] = c;
                    s_fml_shell_line_len++;
                    bsl_shell_uart_write_bytes(&c, 1);
                } else {
                    s_fml_shell_overflow = 1U;
                }
            }
        }
    }
}
