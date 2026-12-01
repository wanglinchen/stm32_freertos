#ifndef FML_AT_H
#define FML_AT_H

/*
 * USART1 上的 AT 控制通道。
 *
 * 只处理“控制口”语义，不碰按键/LED 等业务：
 *   AT             -> OK
 *   AT+LOG?        -> +LOG:0/1，随后 OK
 *   AT+LOG=0/1     -> 关闭/打开全部日志出口，随后 OK
 *   AT+HELP        -> 命令列表，随后 OK
 *
 * AT 应答走 bsl_serial_write_raw()，不受日志开关影响；AT+LOG=1 打开日志后
 * 会把 fml_log 的 256 B 环形缓冲倒出来，因此 user 档也能看到启动 banner
 * 和 version 行（它们在上电时已写入 ring，只是没有从 UART 发出）。
 */
void fml_at_init(void);
void fml_at_poll(void);

#endif
