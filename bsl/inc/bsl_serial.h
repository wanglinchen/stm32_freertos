#ifndef BSL_SERIAL_H
#define BSL_SERIAL_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板级串口传输：只负责“怎么把字节送到板子的 debug UART”。
 * 日志级别、模块前缀、十进制格式化、启动 banner 与 panic 环形缓冲都在
 * fml_log，本层不 include fml 头，也不解释日志语义。
 *
 * 实现从 DTB 的 debug_serial 节点取 reg/baud/tx/rx；当前板为 USART1
 * (PA9/PA10, AF7, 115200 8N1)。init 失败时两个写接口保持静默，不返回错误码，
 * 因为日志路径本身不能把启动拖死。
 */
bsl_err_t bsl_serial_init(void);

/* DTB 里的原始实例名（如 `USART1_CH340`）与波特率；展示裁剪由 fml_log 决定。 */
const char *bsl_serial_label(void);
uint32_t bsl_serial_baud(void);

void bsl_serial_write(const char *s);
int bsl_serial_write_bytes(const char *buf, int len);

#endif
