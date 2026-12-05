#ifndef BSL_SHELL_H
#define BSL_SHELL_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * Shell 专用串口：USART3，PC10=TX / PC11=RX，AF7，115200 8N1。
 *
 * 与 bsl_serial 的 USART1 日志/AT 口分开：本口只服务 fml_shell 的设备节点
 * 命令行，输出不受日志总开关和日志等级影响，避免 shell 交互命令与 AT 混在
 * 同一个解析器里。
 *
 * 板级事实仍从 DTB 的 `brd,usart-shell` 节点读取；当前实现要求 USART3_BASE、
 * TX/RX 都在 GPIOC、引脚为 10/11。PC10/PC11 同时是 SD 卡 DATA2/DATA3，使用
 * 本口时 SD 卡只能使用 1 位模式或不用；LCD 的 LTDC 不占用这两个脚。
 */

bsl_err_t bsl_shell_init(void);
const char *bsl_shell_label(void);
uint32_t bsl_shell_baud(void);

/* 运行期改 shell 口波特率。改完这一口立刻按新速率收发，终端必须同步切；
 * 成功时更新 bsl_shell_baud()。BSL_ERR_INVAL = 速率表达不出来或口没开。 */
bsl_err_t bsl_shell_set_baud(uint32_t baud);

/* 引脚展示串（`TX=PC10 RX=PC11`）按 DTB 在 init 时生成；
 * 展示层不要再写第二份板级常量。 */
const char *bsl_shell_pins(void);

/* Shell 出口：不经过日志开关/等级过滤。 */
void bsl_shell_write(const char *s);
int bsl_shell_write_bytes(const char *buf, int len);

/* 非阻塞读一个 RX 字节：1=读到，0=当前没有数据。 */
int bsl_shell_read_byte(char *out);

/* RX 环形缓冲的累计溢出与帧错误计数；只由中断写。 */
uint32_t bsl_shell_rx_dropped(void);
uint32_t bsl_shell_rx_errors(void);

/* TX 环满时被丢掉的字节数（发送走中断，写者从不阻塞）。 */
uint32_t bsl_shell_tx_dropped(void);

#endif
