/* Bootloader 与 app 共用的 flash 分区与参数分区常量：boot_cfg.h
 *
 * 为什么 boot 不链设备树：整板 DTB 现在是 82 KB，比 boot 的 64 KB 槽还大，
 * 塞不进去（`.incbin` 会把整份 DTB 落进 boot 镜像）。所以 boot 只固定它真正
 * 需要的三条板级事实：USART1 日志口、I2C1 的 SCL/SDA、EEPROM 从机地址。
 * 这些值必须与 project/dts/fire_board.dtsi 里的 brd 节点一致——改 DTS 的
 * 这三处，必须同步本文件，否则 boot 会"日志没字/EEPROM 读不出"。
 */

#ifndef BOOT_CFG_H
#define BOOT_CFG_H

#include <stdint.h>

/* ---- flash 槽位（与 hal/chip/linker 两份链接脚本互为镜像）---- */
#define BOOT_SLOT_A_BASE 0x08010000UL
#define BOOT_SLOT_A_BYTES (448UL * 1024UL) /* S4 64 KB + S5–S7 3×128 KB */
#define BOOT_SLOT_B_BASE 0x08080000UL
#define BOOT_SLOT_B_BYTES (512UL * 1024UL) /* S8–S11 4×128 KB */

/* 同一镜像连续启动失败几次就换槽。3 次足够覆盖"偶发坏块/供电抖动"，
 * 又不至于让真坏镜像白占三次启动时间。 */
#define BOOT_TRY_MAX 3U

/* ---- 参数分区记录 id（与 fml/storage/src/fml_cfg.c 的键表一致）---- */
#define BOOT_CFG_ID_SLOT 4U    /* 0=A，1=B */
#define BOOT_CFG_ID_IMGLEN 5U  /* 生效槽镜像字节数 */
#define BOOT_CFG_ID_IMGHASH 6U /* 镜像 CRC32（zlib 多项式，反射） */
#define BOOT_CFG_ID_BTRY 7U    /* 本次镜像已尝试启动次数，0 = 上次启动成功 */

/* 读两份副本、选出生效的那份。器件不在或两份都坏时返回 -1（调用方按
 * "无参数可用"处理：只做向量表合法性检查，不算 CRC）。 */
int boot_cfg_load(void);

/* 取键值；键不存在时返回 def。 */
uint32_t boot_cfg_get(uint8_t id, uint32_t def);

/* 改内存里的值（不落盘，配合 boot_cfg_flush 一次提交）。 */
void boot_cfg_set(uint8_t id, uint32_t value);

/* 落盘：写到"旧"的那份副本，写完回读比对。成功 0，失败 -1。 */
int boot_cfg_flush(void);

/* 生效副本序号与下标，给日志用。 */
unsigned boot_cfg_seq(void);
unsigned boot_cfg_active_copy(void);

#endif /* BOOT_CFG_H */
