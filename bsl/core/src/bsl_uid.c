/* 芯片唯一 ID：bsl_uid.c
 *
 * 96 位 UID 在系统存储区 0x1FFF7A10（见 stm32f429xx.h 的 UID_BASE），只读、
 * 出厂固化。用它当 SN 的来源有两个好处：
 *   - 不需要写 Flash 或 EEPROM，也就没有掉电写坏、擦写寿命、EEPROM 不在位
 *     这些分支；
 *   - 天生满足"唯一"和"重启/重刷都不变"——同一颗芯片永远是同一串。
 *
 * 这里只暴露读三个字，不做任何格式化或校验：拼 SN 的规则属于功能层。
 */

#include "bsl_uid.h"

#include "stm32f4xx_hal.h"

void bsl_uid_read(uint32_t words[3])
{
    volatile const uint32_t *uid;

    if (words == 0) {
        return;
    }
    uid = (volatile const uint32_t *)UID_BASE;
    words[0] = uid[0];
    words[1] = uid[1];
    words[2] = uid[2];
}