/* boot 侧 OTA 接收（YMODEM-1K + CRC16）：boot_ota.h
 *
 * 入口判据：上电后 200 ms 内在 shell 口收到一个 'Y'。
 * 收完把镜像烧进 Slot B，边收边算 zlib CRC32，最后落盘
 * slot=1 / imglen / imghash / btry=0 并直接跳到 B。
 */

#ifndef BOOT_OTA_H
#define BOOT_OTA_H

#include <stdint.h>

/* 决定要不要升级：收到 'Y' 就整段接收。返回
 * 1 = 接收成功并已写入 metadata（调用方应跳 Slot B）
 * 0 = 没有升级请求（继续正常启动）
 * -1 = 有请求但失败（已打印原因，调用方按正常启动路径处理） */
int boot_ota_poll(void);

/* 恢复模式入口：没有可用镜像时调用。与 boot_ota_poll 的区别是"一直等 'Y'"，
 * 不是只等 400 ms。返回 1 = 收到并写好了（调用方跳 Slot B）。 */
int boot_ota_poll_recovery(void);

#endif /* BOOT_OTA_H */
