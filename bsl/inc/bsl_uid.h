#ifndef BSL_UID_H
#define BSL_UID_H

#include <stdint.h>

/* STM32F4 的 96 位芯片唯一 ID：系统存储区 0x1FFF7A10 起三个字，出厂固化、
 * 只读，不随固件重刷和复位变化。读它不需要任何外设初始化，上电早期也能用。
 *
 * words[0..2] 按内存顺序返回（低地址在前）。怎么拼成对外的 SN 由上层决定，
 * 本层只负责把三个字原样取出来。 */
void bsl_uid_read(uint32_t words[3]);

#endif