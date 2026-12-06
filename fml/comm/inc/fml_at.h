#ifndef FML_AT_H
#define FML_AT_H

/*
 * USART1 上的 AT 控制通道。
 *
 * 只处理“控制口”语义，不碰按键/LED 等业务：
 *   AT             -> OK
 *   AT+LOG?        -> +LOG:0/1，随后 OK
 *   AT+LOG=0/1     -> 关闭/打开全部日志出口，随后 OK
 *   AT+LOGLEVEL?   -> +LOGLEVEL:CRITICAL/ERROR/WARN/INFO/DEBUG，随后 OK
 *   AT+LOGLEVEL=x  -> 设置五层统一日志等级，随后 OK；x 见下
 *   AT+HELP        -> 命令列表，随后 OK
 *
 * 等级阈值：0 CRITICAL < 1 ERROR < 2 WARN < 3 INFO < 4 DEBUG；也接受数字 0..4。
 * 等级只过滤日志，不改变 AT 应答；日志总开关仍是 AT+LOG=0/1。
 */
void fml_at_init(void);
void fml_at_poll(void);

#endif
