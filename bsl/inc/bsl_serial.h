#ifndef BSL_SERIAL_H
#define BSL_SERIAL_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板级串口传输：只负责“怎么把字节送到板子的 debug UART”，以及 USART1
 * RX 的字节接收。日志级别、模块前缀、十进制格式化、启动 banner 与 panic
 * 环形缓冲都在 fml_log，本层不 include fml 头，也不解释日志语义。
 *
 * 实现从 DTB 的 `brd,usart-ch340` 节点取 reg/baud/tx/rx；当前板为 USART1
 * (PA9/PA10, AF7, 115200 8N1)。init 失败时写接口保持静默，不返回错误码，
 * 因为日志路径本身不能把启动拖死。
 *
 * 运行期日志总开关在这里：`bsl_serial_write` 与 `bsl_serial_write_bytes`
 * 受 `BSL_SERIAL_LOG_DEFAULT` 初值控制，AT 命令通过 set/get 切换；
 * `bsl_serial_write_raw` 只给 AT 应答这类“即使日志关闭也必须回话”的路径。
 */
#ifndef BSL_SERIAL_LOG_DEFAULT
#define BSL_SERIAL_LOG_DEFAULT 1
#endif

bsl_err_t bsl_serial_init(void);

/* DTB 里的原始实例名（如 `USART1_CH340`）与波特率；展示裁剪由 fml_log 决定。 */
const char *bsl_serial_label(void);
uint32_t bsl_serial_baud(void);

/* 运行期改这一口的波特率（AT/日志同一个口，改完对端要同步切）。
 * 成功时同步更新 bsl_serial_baud() 的读数；BSL_ERR_INVAL = 速率表达不出来
 * 或口没开，寄存器与读数都不动。 */
bsl_err_t bsl_serial_set_baud(uint32_t baud);

/* 日志出口：受运行期总开关控制。 */
void bsl_serial_write(const char *s);
int bsl_serial_write_bytes(const char *buf, int len);

/* 原始出口：不受日志开关控制；只给 AT 应答等控制通道使用。 */
void bsl_serial_write_raw(const char *s);
int bsl_serial_write_bytes_raw(const char *buf, int len);

/* 运行期日志开关；0=关闭所有日志出口，1=打开。 */
void bsl_serial_set_log_enabled(int enabled);
int bsl_serial_log_enabled(void);

/*
 * 运行期日志等级：0 CRITICAL < 1 ERROR < 2 WARN < 3 INFO < 4 DEBUG。
 * 阈值本体只有一份，存放在 hal_log；这里只做转发给 FML/APL 的桥。
 */
void bsl_serial_set_log_level(uint8_t level);
uint8_t bsl_serial_log_level(void);

/* 非阻塞读一个 RX 字节：1=读到，0=当前没有数据。 */
int bsl_serial_read_byte(char *out);

/* RX 环形缓冲的累计溢出与帧错误计数；只由中断写，读侧直接取值即可。 */
uint32_t bsl_serial_rx_dropped(void);
uint32_t bsl_serial_rx_errors(void);

/* 发送环的累计丢弃字节数。日志口是多任务写日志的主战场，环满丢掉的
 * 字节在串口上只表现为"少几行"，没有读数就查不出来——所以必须能问。
 * 由 `AT+TX?` 暴露。 */
uint32_t bsl_serial_tx_dropped(void);

#endif
