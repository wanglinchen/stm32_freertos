/* 两个 shell 测试共用的串口出口桩：把 bsl_shell_write / write_bytes 收进内存。
 *
 * fml_shell_io 要它看切词与路径归一的输出，fml_shell 的 REPL 要它看回显与提示符。
 * 放在这里而不是各写一份，是为了避免链接期 bsl_shell_write 重定义。
 */
#ifndef UT_HOST_IO_H
#define UT_HOST_IO_H

const char *ut_out_text(void);
void ut_out_reset(void);
unsigned ut_out_len(void);

#endif